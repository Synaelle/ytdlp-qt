// SPDX-License-Identifier: MIT
// Downloads and unpacks yt-dlp, ffmpeg and deno one after another, or copies
// them from the bundled release files when those carry them. Archives
// are unpacked by a program the system already has, so the app ships no
// archive code of its own.

#include "tools.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>

namespace {

QString executable(const QString &name) {
#ifdef Q_OS_WIN
    return name + ".exe";
#else
    return name;
#endif
}

QString sourceUrl(const QString &name) {
#ifdef Q_OS_WIN
    if (name == "yt-dlp") return "https://github.com/yt-dlp/yt-dlp-nightly-builds/releases/latest/download/yt-dlp.exe";
    if (name == "ffmpeg") return "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip";
    return "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip";
#else
    // the standalone build, since the zipapp one needs a recent Python on the system
    if (name == "yt-dlp") return "https://github.com/yt-dlp/yt-dlp-nightly-builds/releases/latest/download/yt-dlp_linux";
    if (name == "ffmpeg") return "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-linux64-gpl.tar.xz";
    return "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-unknown-linux-gnu.zip";
#endif
}

// where the bundled release files carry the tools
QString bundledFolder() {
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + "/tools";
#else
    return QCoreApplication::applicationDirPath() + "/../share/ytdlp-qt/tools";
#endif
}

void makeExecutable(const QString &path) {
    QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner | QFile::ExeGroup |
                                    QFile::ExeOther);
}

}

ToolInstaller::ToolInstaller(QObject *parent) : QObject(parent) {}

QString ToolInstaller::folder() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/tools";
}

QString ToolInstaller::find(const QString &name) {
    QString path = QStandardPaths::findExecutable(name);
    if (path.isEmpty())
        path = QStandardPaths::findExecutable(name, {QDir::homePath() + "/.local/bin"});
    if (path.isEmpty()) path = QStandardPaths::findExecutable(name, {folder()});
    // a bundled yt-dlp is only copied out, since inside the read-only AppImage it could never update
    if (path.isEmpty() && name != "yt-dlp")
        path = QStandardPaths::findExecutable(name, {bundledFolder()});
    return path;
}

QStringList ToolInstaller::missing() {
    QStringList names;
    for (const char *name : {"yt-dlp", "ffmpeg", "deno"})
        if (find(name).isEmpty()) names << name;
    return names;
}

void ToolInstaller::install(const QStringList &names) {
    if (busy() || names.isEmpty()) return;
    QDir().mkpath(folder());
    steps = names;
    nextStep();
}

void ToolInstaller::updateYtDlp() {
    QString path = find("yt-dlp");
    if (busy() || path.isEmpty() || QFileInfo(path).absolutePath() != QFileInfo(folder()).absoluteFilePath())
        return;

    running = true;
    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc] {
        while (proc->canReadLine()) {
            QString line = QString::fromUtf8(proc->readLine()).trimmed();
            if (!line.isEmpty()) emit message(line);
        }
    });
    connect(proc, &QProcess::finished, this, [this, proc](int code) {
        proc->deleteLater();
        running = false;
        if (code != 0)
            emit message(QString("yt-dlp could not update itself, the current version stays (YTDLP-UPDATE %1)").arg(code));
        emit finished(code == 0);
    });
    proc->start(path, {"--update-to", "nightly"});
}

void ToolInstaller::nextStep() {
    if (steps.isEmpty()) {
        running = false;
        emit finished(true);
        return;
    }
    running = true;
    QString name = steps.takeFirst();

    QString bundled = QStandardPaths::findExecutable(name, {bundledFolder()});
    if (!bundled.isEmpty()) {
        QString final = folder() + "/" + executable(name);
        QFile::remove(final);
        if (!QFile::copy(bundled, final)) {
            fail("TOOLS-WRITE", QString("%1 could not be copied to %2.").arg(name, folder()));
            return;
        }
        makeExecutable(final);
        emit message(name + " ready");
        nextStep();
        return;
    }

    emit message("Getting " + name);
    download(name, sourceUrl(name));
}

void ToolInstaller::download(const QString &name, const QString &url) {
    QString target = folder() + "/" + QUrl(url).fileName() + ".part";
    file = new QFile(target, this);
    if (!file->open(QIODevice::WriteOnly)) {
        fail("TOOLS-WRITE", QString("%1 could not be saved in %2.").arg(name, folder()));
        return;
    }

    QNetworkRequest request{QUrl(url)};
    // a stalled mirror fails after half a minute of silence instead of waiting forever
    request.setTransferTimeout(30000);
    QNetworkReply *reply = network.get(request);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] { file->write(reply->readAll()); });
    connect(reply, &QNetworkReply::downloadProgress, this,
            [this, name](qint64 received, qint64 total) { emit progress(name, received, total); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, name] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            fail("TOOLS-DOWNLOAD", QString("%1 could not be downloaded. %2").arg(name, reply->errorString()));
            return;
        }
        file->write(reply->readAll());
        file->close();
        QString archive = file->fileName();
        file->deleteLater();
        file = nullptr;

        if (name == "yt-dlp") {
            QString final = folder() + "/" + executable("yt-dlp");
            QFile::remove(final);
            QFile::rename(archive, final);
            makeExecutable(final);
            emit message("yt-dlp ready");
            nextStep();
        } else {
            unpack(name, archive);
        }
    });
}

void ToolInstaller::unpack(const QString &name, const QString &archive) {
    QString dir = folder() + "/unpack-" + name;
    QDir(dir).removeRecursively();
    QDir().mkpath(dir);

    QList<QStringList> commands;
#ifdef Q_OS_WIN
    // tar.exe ships with Windows 10 and later and reads zip files
    commands << QStringList{"tar", "-xf", archive, "-C", dir};
#else
    if (archive.contains(".tar."))
        commands << QStringList{"tar", "-xf", archive, "-C", dir};
    else
        // GNU tar cannot read zip files, and no single unzip program is on every distribution
        commands << QStringList{"bsdtar", "-xf", archive, "-C", dir}
                 << QStringList{"unzip", "-oq", archive, "-d", dir}
                 << QStringList{"python3", "-m", "zipfile", "-e", archive, dir};
#endif
    tryExtract(name, archive, dir, commands);
}

void ToolInstaller::tryExtract(const QString &name, const QString &archive, const QString &dir,
                               QList<QStringList> commands) {
    if (commands.isEmpty()) {
        fail("TOOLS-UNPACK", QString("No program to unpack %1 was found. Install unzip and restart the app.").arg(name));
        return;
    }
    QStringList command = commands.takeFirst();
    auto *proc = new QProcess(this);
    connect(proc, &QProcess::errorOccurred, this, [this, proc, name, archive, dir, commands](QProcess::ProcessError error) {
        // a missing program never reaches finished, so the next one is tried from here
        if (error != QProcess::FailedToStart) return;
        proc->deleteLater();
        tryExtract(name, archive, dir, commands);
    });
    connect(proc, &QProcess::finished, this, [this, proc, name, archive, dir, command](int code) {
        proc->deleteLater();
        if (code != 0) {
            fail("TOOLS-UNPACK", QString("%1 could not be unpacked, %2 stopped with exit code %3.")
                                     .arg(name, command.first())
                                     .arg(code));
            return;
        }
        QFile::remove(archive);
        place(name, dir);
    });
    proc->start(command.first(), command.mid(1));
}

void ToolInstaller::place(const QString &name, const QString &dir) {
    QStringList wanted = name == "ffmpeg" ? QStringList{"ffmpeg", "ffprobe"} : QStringList{name};
    for (const QString &tool : wanted) {
        QString found;
        QDirIterator it(dir, {executable(tool)}, QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext()) found = it.next();
        if (found.isEmpty()) {
            fail("TOOLS-UNPACK", QString("%1 was not in the downloaded archive.").arg(executable(tool)));
            return;
        }
        QString final = folder() + "/" + executable(tool);
        QFile::remove(final);
        QFile::rename(found, final);
        makeExecutable(final);
    }
    QDir(dir).removeRecursively();
    emit message(name + " ready");
    nextStep();
}

void ToolInstaller::fail(const QString &code, const QString &text) {
    steps.clear();
    running = false;
    if (file) {
        file->close();
        file->remove();
        file->deleteLater();
        file = nullptr;
    }
    emit message(QString("%1 (%2)").arg(text, code));
    emit finished(false);
}
