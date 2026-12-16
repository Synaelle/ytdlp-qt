// SPDX-License-Identifier: MIT
// Finds yt-dlp, ffmpeg and deno, and downloads the missing ones into the
// app's own folder. The release files hold only the app this way, and the
// tools come straight from their projects instead of going stale inside it.

#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>

class QFile;
class QNetworkReply;

class ToolInstaller : public QObject {
    Q_OBJECT

public:
    explicit ToolInstaller(QObject *parent = nullptr);

    /// The folder downloaded tools live in.
    static QString folder();
    /// The tool's path, an installed one before the downloaded one, or an empty string.
    static QString find(const QString &name);
    /// The tools that are neither installed nor downloaded yet.
    static QStringList missing();

    bool busy() const { return !steps.isEmpty() || running; }
    void install(const QStringList &names);
    /// Brings the downloaded yt-dlp to the latest nightly. An installed one is left to its owner.
    void updateYtDlp();

signals:
    void progress(const QString &name, qint64 received, qint64 total);
    void message(const QString &line);
    void finished(bool ok);

private:
    QNetworkAccessManager network;
    QStringList steps;
    bool running = false;
    QFile *file = nullptr;

    void nextStep();
    void download(const QString &name, const QString &url);
    void unpack(const QString &name, const QString &archive);
    void tryExtract(const QString &name, const QString &archive, const QString &dir,
                    QList<QStringList> commands);
    void place(const QString &name, const QString &dir);
    void fail(const QString &code, const QString &text);
};
