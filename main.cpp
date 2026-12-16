// SPDX-License-Identifier: MIT
// The whole app, a window that queues links and hands them to yt-dlp one at
// a time. Each link keeps the settings it was added with.

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWidget>

#include "tools.h"

#include <algorithm>
#include <functional>

enum class State { Waiting, Running, Done, Failed, Cancelled };

struct Job {
    QString url;
    QString summary;
    // the file name yt-dlp reports, shown instead of the url once known
    QString name;
    QStringList args;
    State state = State::Waiting;
    int percent = 0;
    QString errorCode;
};

class MainWindow : public QWidget {
public:
    MainWindow() {
        setWindowTitle("ytdlp-qt");
        setWindowIcon(QIcon(":/icon.png"));
        resize(720, 640);

        url = new QLineEdit;
        url->setPlaceholderText("https://www.youtube.com/watch?v=…");
        auto *addButton = new QPushButton("Add to queue");
        auto *urlRow = new QHBoxLayout;
        urlRow->addWidget(url);
        urlRow->addWidget(addButton);

        mode = new QComboBox;
        mode->addItems({"Audio only", "Video"});
        audioFormat = new QComboBox;
        audioFormat->addItems({"mp3", "m4a", "opus", "flac", "wav"});
        audioQuality = new QComboBox;
        audioQuality->addItems({"Best", "320k", "256k", "192k", "128k"});
        videoQuality = new QComboBox;
        videoQuality->addItems({"Best", "2160p", "1440p", "1080p", "720p", "480p", "360p"});
        container = new QComboBox;
        container->addItems({"mp4", "mkv", "webm"});

        outDir = new QLineEdit;
        auto *browse = new QPushButton("…");
        auto *dirRow = new QHBoxLayout;
        dirRow->addWidget(outDir);
        dirRow->addWidget(browse);

        playlist = new QCheckBox("Download whole playlist");
        embedMeta = new QCheckBox("Embed metadata and thumbnail");

        auto *form = new QFormLayout;
        form->addRow("URL", urlRow);
        form->addRow("Mode", mode);
        form->addRow("Audio format", audioFormat);
        form->addRow("Audio quality", audioQuality);
        form->addRow("Video quality", videoQuality);
        form->addRow("Container", container);
        form->addRow("Save to", dirRow);
        form->addRow("", playlist);
        form->addRow("", embedMeta);

        queueList = new QListWidget;
        queueList->setSelectionMode(QAbstractItemView::ExtendedSelection);
        auto *removeButton = new QPushButton("Remove selected");
        auto *clearButton = new QPushButton("Clear finished");
        cancelButton = new QPushButton("Cancel current");
        cancelButton->setEnabled(false);
        auto *queueButtons = new QHBoxLayout;
        queueButtons->addWidget(removeButton);
        queueButtons->addWidget(clearButton);
        queueButtons->addStretch();
        queueButtons->addWidget(cancelButton);

        progress = new QProgressBar;
        progress->setRange(0, 100);
        progress->setValue(0);

        auto *queueBox = new QWidget;
        auto *queueLayout = new QVBoxLayout(queueBox);
        queueLayout->setContentsMargins(0, 0, 0, 0);
        queueLayout->addWidget(new QLabel("Queue"));
        queueLayout->addWidget(queueList, 1);
        queueLayout->addLayout(queueButtons);
        queueLayout->addWidget(progress);

        log = new QPlainTextEdit;
        log->setReadOnly(true);
        log->setMaximumBlockCount(2000);

        auto *split = new QSplitter(Qt::Vertical);
        split->addWidget(queueBox);
        split->addWidget(log);
        split->setStretchFactor(0, 2);
        split->setStretchFactor(1, 1);

        auto *root = new QVBoxLayout(this);
        root->addLayout(form);
        root->addWidget(split, 1);

        tools = new ToolInstaller(this);
        connect(tools, &ToolInstaller::message, this, [this](const QString &line) { log->appendPlainText(line); });
        connect(tools, &ToolInstaller::progress, this, [this](const QString &name, qint64 received, qint64 total) {
            progress->setFormat(name + " %p%");
            progress->setValue(total > 0 ? int(received * 100 / total) : 0);
        });
        connect(tools, &ToolInstaller::finished, this, [this] {
            progress->setFormat("%p%");
            progress->setValue(0);
            startNext();
        });

        loadSettings();
        updateEnabledFields();

        connect(mode, &QComboBox::currentIndexChanged, this, [this] { updateEnabledFields(); });
        connect(browse, &QPushButton::clicked, this, [this] {
            QString dir = QFileDialog::getExistingDirectory(this, "Save to", outDir->text());
            if (!dir.isEmpty()) outDir->setText(dir);
        });
        connect(addButton, &QPushButton::clicked, this, [this] { enqueue(); });
        connect(url, &QLineEdit::returnPressed, this, [this] { enqueue(); });
        connect(cancelButton, &QPushButton::clicked, this, [this] {
            if (proc) {
                cancelling = true;
                proc->kill();
            }
        });
        connect(removeButton, &QPushButton::clicked, this, [this] { removeSelected(); });
        connect(clearButton, &QPushButton::clicked, this, [this] { clearFinished(); });

        QStringList need = ToolInstaller::missing();
        if (need.isEmpty()) {
            tools->updateYtDlp();
        } else {
            toolsTried = true;
            tools->install(need);
        }
    }

    ~MainWindow() override {
        saveSettings();
        if (proc) {
            proc->kill();
            proc->waitForFinished(2000);
        }
    }

private:
    QLineEdit *url, *outDir;
    QComboBox *mode, *audioFormat, *audioQuality, *videoQuality, *container;
    QCheckBox *playlist, *embedMeta;
    QPushButton *cancelButton;
    QListWidget *queueList;
    QProgressBar *progress;
    QPlainTextEdit *log;

    // same order as the rows of queueList
    QList<Job> jobs;
    int current = -1;
    QProcess *proc = nullptr;
    bool cancelling = false;
    ToolInstaller *tools;
    // one download attempt per added link, so a failed one does not loop
    bool toolsTried = false;

    bool isAudio() const { return mode->currentIndex() == 0; }

    void updateEnabledFields() {
        audioFormat->setEnabled(isAudio());
        audioQuality->setEnabled(isAudio());
        videoQuality->setEnabled(!isAudio());
        container->setEnabled(!isAudio());
    }

    QStringList ytDlpArgs(const QString &link, QString &summary) const {
        QStringList args{"--newline"};
        if (!playlist->isChecked()) args << "--no-playlist";

        if (isAudio()) {
            bool best = audioQuality->currentIndex() == 0;
            args << "-x" << "--audio-format" << audioFormat->currentText()
                 << "--audio-quality" << (best ? "0" : audioQuality->currentText());
            summary = audioFormat->currentText() + " · " + (best ? "best" : audioQuality->currentText());
        } else {
            QString height = videoQuality->currentText();
            if (height == "Best") {
                args << "-f" << "bv*+ba/b";
            } else {
                QString h = height.chopped(1);
                args << "-f" << QString("bv*[height<=%1]+ba/b[height<=%1]").arg(h);
            }
            args << "--merge-output-format" << container->currentText();
            summary = container->currentText() + " · " + height.toLower();
        }
        if (playlist->isChecked()) summary += " · playlist";

        if (embedMeta->isChecked()) args << "--embed-metadata" << "--embed-thumbnail";

        QString name = playlist->isChecked() ? "%(playlist_index)s - %(title)s.%(ext)s"
                                             : "%(title)s.%(ext)s";
        args << "-P" << outDir->text() << "-o" << name << link;
        return args;
    }

    void enqueue() {
        QString link = url->text().trimmed();
        if (link.isEmpty()) return;
        QDir().mkpath(outDir->text());
        saveSettings();

        Job job;
        job.url = link;
        job.args = ytDlpArgs(link, job.summary);
        jobs.append(job);
        queueList->addItem(QString());
        refreshRow(jobs.size() - 1);

        url->clear();
        url->setFocus();
        // a whole playlist is a one-off, the next link is a single video again
        playlist->setChecked(false);
        toolsTried = false;
        startNext();
        updateTitle();
    }

    void refreshRow(int row) {
        const Job &job = jobs[row];
        QString state;
        switch (job.state) {
        case State::Waiting: state = "Waiting"; break;
        case State::Running: state = QString("%1%").arg(job.percent); break;
        case State::Done: state = "Done"; break;
        case State::Failed: state = "Failed " + job.errorCode; break;
        case State::Cancelled: state = "Cancelled"; break;
        }
        QString label = job.name.isEmpty() ? job.url : job.name;
        queueList->item(row)->setText(QString("[%1]  %2   (%3)").arg(state, label, job.summary));
    }

    void removeSelected() {
        QList<int> rows;
        for (auto *item : queueList->selectedItems()) rows << queueList->row(item);
        // bottom up, so the rows still to remove keep their index
        std::sort(rows.begin(), rows.end(), std::greater<int>());
        for (int row : rows) removeRow(row);
    }

    void clearFinished() {
        for (int row = jobs.size() - 1; row >= 0; --row) {
            State s = jobs[row].state;
            if (s == State::Done || s == State::Failed || s == State::Cancelled) removeRow(row);
        }
    }

    void removeRow(int row) {
        if (row == current) return;
        delete queueList->takeItem(row);
        jobs.removeAt(row);
        if (current > row) --current;
    }

    void fail(int row, const QString &code, const QString &message) {
        jobs[row].state = State::Failed;
        jobs[row].errorCode = code;
        log->appendPlainText(QString("%1 (%2)\n").arg(message, code));
        refreshRow(row);
    }

    void startNext() {
        if (proc || tools->busy()) return;
        int next = -1;
        for (int i = 0; i < jobs.size(); ++i) {
            if (jobs[i].state == State::Waiting) {
                next = i;
                break;
            }
        }
        if (next < 0) return;

        QStringList need = ToolInstaller::missing();
        if (!need.isEmpty() && !toolsTried) {
            toolsTried = true;
            tools->install(need);
            return;
        }

        QString exe = ToolInstaller::find("yt-dlp");
        if (exe.isEmpty()) {
            fail(next, "YTDLP-MISSING", "yt-dlp is not installed and could not be downloaded.");
            startNext();
            return;
        }

        current = next;
        cancelling = false;
        jobs[current].state = State::Running;
        refreshRow(current);
        progress->setValue(0);
        cancelButton->setEnabled(true);

        proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        // yt-dlp looks up ffmpeg and deno in PATH, and downloaded ones are only in the app's folder
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("PATH", QDir::toNativeSeparators(ToolInstaller::folder()) +
                               QDir::listSeparator() + env.value("PATH"));
        proc->setProcessEnvironment(env);
        connect(proc, &QProcess::readyReadStandardOutput, this, [this] { readOutput(); });
        connect(proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            // finished never comes after a failed start, so the queue moves on from here
            if (error == QProcess::FailedToStart) finishCurrent(-1, false);
        });
        connect(proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            finishCurrent(code, status == QProcess::NormalExit);
        });

        log->appendPlainText("$ yt-dlp " + jobs[current].args.join(' '));
        proc->start(exe, jobs[current].args);
    }

    void finishCurrent(int exitCode, bool normalExit) {
        Job &job = jobs[current];
        if (cancelling) {
            job.state = State::Cancelled;
            log->appendPlainText("Cancelled\n");
        } else if (exitCode == -1) {
            fail(current, "YTDLP-START", "yt-dlp could not be started.");
        } else if (normalExit && exitCode == 0) {
            job.state = State::Done;
            job.percent = 100;
            log->appendPlainText("Done\n");
        } else {
            fail(current, "DOWNLOAD-FAILED",
                 QString("yt-dlp stopped with exit code %1.").arg(exitCode));
        }
        refreshRow(current);
        progress->setValue(job.state == State::Done ? 100 : 0);
        cancelButton->setEnabled(false);
        proc->deleteLater();
        proc = nullptr;
        current = -1;
        startNext();
        updateTitle();
    }

    void readOutput() {
        static const QRegularExpression percentLine(R"(\[download\]\s+([\d.]+)%)");
        static const QRegularExpression destinationLine(R"(Destination:\s+(.+)$)");
        while (proc && proc->canReadLine()) {
            QString line = QString::fromUtf8(proc->readLine()).trimmed();
            if (auto m = percentLine.match(line); m.hasMatch()) {
                int percent = int(m.captured(1).toDouble());
                progress->setValue(percent);
                if (percent != jobs[current].percent) {
                    jobs[current].percent = percent;
                    refreshRow(current);
                }
                // hundreds of these per file would bury everything else in the log
                continue;
            }
            if (auto m = destinationLine.match(line); m.hasMatch()) {
                jobs[current].name = QFileInfo(m.captured(1)).completeBaseName();
                refreshRow(current);
            }
            if (!line.isEmpty()) log->appendPlainText(line);
        }
    }

    void updateTitle() {
        int waiting = 0;
        for (const Job &job : jobs)
            if (job.state == State::Waiting) ++waiting;
        if (!proc)
            setWindowTitle("ytdlp-qt");
        else if (waiting)
            setWindowTitle(QString("ytdlp-qt (%1 waiting)").arg(waiting));
        else
            setWindowTitle("ytdlp-qt (downloading)");
    }

    void loadSettings() {
        QSettings s("ytdlp-qt", "ytdlp-qt");
        mode->setCurrentIndex(s.value("mode", 0).toInt());
        audioFormat->setCurrentIndex(s.value("audioFormat", 0).toInt());
        audioQuality->setCurrentIndex(s.value("audioQuality", 0).toInt());
        videoQuality->setCurrentIndex(s.value("videoQuality", 0).toInt());
        container->setCurrentIndex(s.value("container", 0).toInt());
        embedMeta->setChecked(s.value("embedMeta", true).toBool());
        outDir->setText(s.value("outDir",
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).toString());
    }

    void saveSettings() const {
        QSettings s("ytdlp-qt", "ytdlp-qt");
        s.setValue("mode", mode->currentIndex());
        s.setValue("audioFormat", audioFormat->currentIndex());
        s.setValue("audioQuality", audioQuality->currentIndex());
        s.setValue("videoQuality", videoQuality->currentIndex());
        s.setValue("container", container->currentIndex());
        s.setValue("embedMeta", embedMeta->isChecked());
        s.setValue("outDir", outDir->text());
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    // names the folder the downloaded tools go in
    QApplication::setApplicationName("ytdlp-qt");
    // Wayland compositors match the window to the .desktop file, and its icon, by this name
    QApplication::setDesktopFileName("ytdlp-qt");
    MainWindow window;
    window.show();
    return app.exec();
}
