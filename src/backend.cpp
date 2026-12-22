#include "backend.h"

#include <algorithm>

#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>

#include "portalfilepicker.h"

namespace {
QString formatDuration(int milliseconds) {
    const int seconds = milliseconds / 1000;
    return QStringLiteral("%1:%2")
        .arg(seconds / 60)
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
} // namespace

Backend::Backend(QString workerScript, QObject *parent)
    : QObject(parent), m_workerScript(std::move(workerScript)) {
    m_python = QStandardPaths::findExecutable(QStringLiteral("python3"));
    m_ytDlp = QStandardPaths::findExecutable(QStringLiteral("yt-dlp"));
    if (m_ytDlp.isEmpty())
        m_ytDlp = QStringLiteral("yt-dlp");
    m_picker = new PortalFilePicker(this);
    connect(m_picker, &FilePicker::directorySelected, this, &Backend::onDirectorySelected);
    connect(m_picker, &FilePicker::failed, this, &Backend::onPickerFailed);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &Backend::onProcessOutput);
    connect(&m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &Backend::onProcessFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &Backend::onProcessError);
    checkTools();
}

Backend::~Backend() {
    m_process.disconnect();
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    delete m_locker;
    delete m_tmp;
}

void Backend::setYtDlp(const QString &path) {
    m_ytDlp = path;
    checkTools();
}

void Backend::loadDemo() {
    m_playlistTitle = QStringLiteral("Weekend Mix");
    m_playlistSubtitle = QStringLiteral("Made-up playlist");
    m_tracks = {
        QVariantMap{{QStringLiteral("index"), 1}, {QStringLiteral("title"), QStringLiteral("Morning Light")},
                    {QStringLiteral("artist"), QStringLiteral("North Harbor")},
                    {QStringLiteral("duration"), QStringLiteral("3:24")},
                    {QStringLiteral("status"), QStringLiteral("done")},
                    {QStringLiteral("matchTitle"), QStringLiteral("Morning Light")},
                    {QStringLiteral("matchChannel"), QStringLiteral("North Harbor - Topic")}},
        QVariantMap{{QStringLiteral("index"), 2}, {QStringLiteral("title"), QStringLiteral("Paper Planes (feat. Juniper)")},
                    {QStringLiteral("artist"), QStringLiteral("The Long Way")},
                    {QStringLiteral("duration"), QStringLiteral("4:02")},
                    {QStringLiteral("status"), QStringLiteral("done")},
                    {QStringLiteral("matchTitle"), QStringLiteral("Paper Planes")},
                    {QStringLiteral("matchChannel"), QStringLiteral("The Long Way - Topic")}},
        QVariantMap{{QStringLiteral("index"), 3}, {QStringLiteral("title"), QStringLiteral("Slow Motion")},
                    {QStringLiteral("artist"), QStringLiteral("Vera Sol")},
                    {QStringLiteral("duration"), QStringLiteral("2:58")},
                    {QStringLiteral("status"), QStringLiteral("downloading")},
                    {QStringLiteral("matchTitle"), QStringLiteral("Slow Motion")},
                    {QStringLiteral("matchChannel"), QStringLiteral("Vera Sol - Topic")},
                    {QStringLiteral("progress"), 60}},
        QVariantMap{{QStringLiteral("index"), 4}, {QStringLiteral("title"), QStringLiteral("Afterglow")},
                    {QStringLiteral("artist"), QStringLiteral("Kite & Compass")},
                    {QStringLiteral("duration"), QStringLiteral("3:47")},
                    {QStringLiteral("status"), QStringLiteral("pending")}},
    };
    m_downloaded = 2;
    m_progress = 60;
    setStatus(QStringLiteral("downloading"));
    emit playlistChanged();
    emit tracksChanged();
    emit countsChanged();
    emit progressChanged();
}

void Backend::setFilePicker(FilePicker *picker) {
    if (!picker || picker == m_picker)
        return;
    delete m_picker;
    m_picker = picker;
    connect(picker, &FilePicker::directorySelected, this, &Backend::onDirectorySelected);
    connect(picker, &FilePicker::failed, this, &Backend::onPickerFailed);
}

void Backend::checkTools() {
    const QString python = QStandardPaths::findExecutable(QStringLiteral("python3"));
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    // A path injected by tests is taken literally; the default name is looked
    // up on PATH.
    const QString ytdlp = m_ytDlp == QStringLiteral("yt-dlp")
                              ? QStandardPaths::findExecutable(m_ytDlp)
                              : (QFileInfo::exists(m_ytDlp) ? m_ytDlp : QString());
    QStringList missing;
    if (python.isEmpty()) missing << QStringLiteral("python3");
    if (ytdlp.isEmpty()) missing << QStringLiteral("yt-dlp");
    if (ffmpeg.isEmpty()) missing << QStringLiteral("ffmpeg");
    m_ready = missing.isEmpty();
    m_toolError = m_ready ? QString()
                          : tr("Missing %1 — install yt-dlp and ffmpeg to download audio.")
                                .arg(missing.join(QStringLiteral(", ")));
    emit readyChanged();
}

void Backend::setPlaylistUrl(const QString &url) {
    if (m_playlistUrl == url)
        return;
    m_playlistUrl = url.trimmed();
    emit playlistUrlChanged();
}

void Backend::setOutputDir(const QString &dir) {
    QString cleaned = dir.trimmed();
    while (cleaned.size() > 1 && cleaned.endsWith('/'))
        cleaned.chop(1);
    if (m_outputDir == cleaned)
        return;
    m_outputDir = cleaned;
    emit outputDirChanged();
}

void Backend::setFormat(const QString &format) {
    if (format != QStringLiteral("m4a") && format != QStringLiteral("mp3")
        && format != QStringLiteral("opus"))
        return;
    if (m_format == format)
        return;
    m_format = format;
    emit formatChanged();
}

void Backend::setLimit(int limit) {
    limit = std::max(0, limit);
    if (m_limit == limit)
        return;
    m_limit = limit;
    emit limitChanged();
}

void Backend::setStatus(const QString &code, const QString &detail) {
    m_statusCode = code;
    m_statusDetail = detail;
    emit statusChanged();
}

QString Backend::workerPath() {
    if (!m_workerScript.isEmpty())
        return m_workerScript;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!QDir().mkpath(dir)) {
        setStatus(QStringLiteral("error"), tr("Could not create the app data folder."));
        return {};
    }
    const QString path = dir + QStringLiteral("/spool_worker.py");
    QFile source(QStringLiteral(":/spool_worker.py"));
    if (!source.open(QIODevice::ReadOnly)) {
        setStatus(QStringLiteral("error"), tr("The bundled worker script is missing."));
        return {};
    }
    QSaveFile target(path);
    if (!target.open(QIODevice::WriteOnly) || target.write(source.readAll()) < 0 || !target.commit()) {
        setStatus(QStringLiteral("error"), tr("Could not write the worker script to %1.").arg(path));
        return {};
    }
    return path;
}

QString Backend::writeTracksFile() {
    delete m_tmp;
    m_tmp = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/spool-XXXXXX"));
    if (!m_tmp->isValid())
        return {};
    const QString path = m_tmp->path() + QStringLiteral("/tracks.json");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    const QJsonObject payload{{QStringLiteral("tracks"), QJsonArray::fromVariantList(m_tracks)}};
    if (file.write(QJsonDocument(payload).toJson(QJsonDocument::Compact)) < 0 || !file.commit())
        return {};
    return path;
}

void Backend::startWorker(Mode mode, const QStringList &args) {
    if (m_process.state() != QProcess::NotRunning)
        cancel();
    const QString script = workerPath();
    if (script.isEmpty())
        return;
    QStringList command{QStringLiteral("-u"), script};
    command += args;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("SPOOL_YTDLP"), m_ytDlp);
    m_process.setProcessEnvironment(env);

    m_mode = mode;
    m_cancelled = false;
    m_lineBuffer.clear();
    m_busy = true;
    m_progress = 0;
    emit busyChanged();
    emit progressChanged();
    delete m_locker;
    m_locker = new QEventLoopLocker;
    m_process.start(m_python.isEmpty() ? QStringLiteral("python3") : m_python, command);
}

void Backend::fetchPlaylist() {
    if (m_busy || m_playlistUrl.isEmpty())
        return;
    m_downloaded = m_failed = m_skipped = 0;
    m_tracks.clear();
    m_playlistTitle.clear();
    m_playlistSubtitle.clear();
    m_playlistCover.clear();
    emit tracksChanged();
    emit playlistChanged();
    emit countsChanged();
    setStatus(QStringLiteral("fetching"));
    startWorker(Mode::Fetch, {QStringLiteral("fetch"), m_playlistUrl});
}

void Backend::downloadAll() {
    if (m_busy || m_tracks.isEmpty() || !m_ready)
        return;
    const QString tracksFile = writeTracksFile();
    if (tracksFile.isEmpty()) {
        setStatus(QStringLiteral("error"), tr("Could not prepare the track list."));
        return;
    }
    QDir().mkpath(m_outputDir);
    m_downloaded = m_failed = m_skipped = 0;
    emit countsChanged();
    setStatus(QStringLiteral("downloading"));
    QStringList args{QStringLiteral("download"),
                     QStringLiteral("--tracks"), tracksFile,
                     QStringLiteral("--out"), m_outputDir,
                     QStringLiteral("--format"), m_format};
    if (m_limit > 0)
        args += {QStringLiteral("--limit"), QString::number(m_limit)};
    startWorker(Mode::Download, args);
}

void Backend::cancel() {
    if (m_process.state() == QProcess::NotRunning)
        return;
    m_cancelled = true;
    m_process.kill();
    m_process.waitForFinished(1000);
    finishJob();
    setStatus(QStringLiteral("cancelled"), tr("Cancelled."));
}

void Backend::clear() {
    if (m_busy)
        cancel();
    m_playlistUrl.clear();
    m_playlistTitle.clear();
    m_playlistSubtitle.clear();
    m_playlistCover.clear();
    m_tracks.clear();
    m_downloaded = m_failed = m_skipped = 0;
    m_progress = 0;
    emit playlistUrlChanged();
    emit playlistChanged();
    emit tracksChanged();
    emit countsChanged();
    emit progressChanged();
    setStatus(QStringLiteral("idle"));
}

void Backend::finishJob() {
    m_mode = Mode::None;
    m_busy = false;
    emit busyChanged();
    delete m_locker;
    m_locker = nullptr;
    delete m_tmp;
    m_tmp = nullptr;
}

void Backend::onProcessOutput() {
    m_lineBuffer += QString::fromUtf8(m_process.readAllStandardOutput());
    int newline;
    while ((newline = m_lineBuffer.indexOf('\n')) >= 0) {
        const QString line = m_lineBuffer.left(newline).trimmed();
        m_lineBuffer.remove(0, newline + 1);
        if (!line.isEmpty())
            handleLine(line);
    }
}

void Backend::handleLine(const QString &line) {
    const QJsonDocument document = QJsonDocument::fromJson(line.toUtf8());
    if (!document.isObject())
        return;
    const QJsonObject object = document.object();
    if (m_mode == Mode::Fetch)
        handleFetchLine(object);
    else if (m_mode == Mode::Download)
        handleDownloadLine(object);
}

void Backend::handleFetchLine(const QJsonObject &object) {
    if (object.value(QStringLiteral("type")).toString() == QStringLiteral("error")) {
        setStatus(QStringLiteral("error"), object.value(QStringLiteral("error")).toString());
        return;
    }
    const QJsonArray entries = object.value(QStringLiteral("tracks")).toArray();
    m_playlistTitle = object.value(QStringLiteral("title")).toString();
    m_playlistSubtitle = object.value(QStringLiteral("subtitle")).toString();
    m_playlistCover = object.value(QStringLiteral("cover")).toString();
    emit playlistChanged();

    m_tracks.clear();
    for (const QJsonValue &value : entries) {
        const QJsonObject track = value.toObject();
        m_tracks.append(QVariantMap{
            {QStringLiteral("index"), track.value(QStringLiteral("index")).toInt()},
            {QStringLiteral("title"), track.value(QStringLiteral("title")).toString()},
            {QStringLiteral("artist"), track.value(QStringLiteral("artist")).toString()},
            {QStringLiteral("duration"), formatDuration(track.value(QStringLiteral("duration_ms")).toInt())},
            {QStringLiteral("status"), QStringLiteral("pending")},
            {QStringLiteral("matchTitle"), QString()},
            {QStringLiteral("matchChannel"), QString()},
            {QStringLiteral("confidence"), QString()},
            {QStringLiteral("file"), QString()},
            {QStringLiteral("error"), QString()},
            {QStringLiteral("progress"), 0},
        });
    }
    emit tracksChanged();
    m_progress = 100;
    emit progressChanged();
    if (m_tracks.isEmpty())
        setStatus(QStringLiteral("empty"));
    else
        setStatus(QStringLiteral("fetched"), m_playlistTitle);
}

void Backend::updateTrack(const QJsonObject &object) {
    const int index = object.value(QStringLiteral("index")).toInt();
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        if (track.value(QStringLiteral("index")).toInt() != index)
            continue;
        if (object.contains(QStringLiteral("status")))
            track.insert(QStringLiteral("status"), object.value(QStringLiteral("status")).toString());
        if (object.contains(QStringLiteral("file")))
            track.insert(QStringLiteral("file"), object.value(QStringLiteral("file")).toString());
        if (object.contains(QStringLiteral("error")))
            track.insert(QStringLiteral("error"), object.value(QStringLiteral("error")).toString());
        if (object.contains(QStringLiteral("percent")))
            track.insert(QStringLiteral("progress"), object.value(QStringLiteral("percent")).toInt());
        const QJsonObject match = object.value(QStringLiteral("match")).toObject();
        if (!match.isEmpty()) {
            track.insert(QStringLiteral("matchTitle"), match.value(QStringLiteral("title")).toString());
            track.insert(QStringLiteral("matchChannel"), match.value(QStringLiteral("channel")).toString());
            track.insert(QStringLiteral("confidence"), match.value(QStringLiteral("confidence")).toString());
        }
        m_tracks[i] = track;
        emit tracksChanged();
        return;
    }
}

void Backend::handleDownloadLine(const QJsonObject &object) {
    const QString type = object.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("error")) {
        setStatus(QStringLiteral("error"), object.value(QStringLiteral("error")).toString());
        return;
    }
    if (type == QStringLiteral("progress") || type == QStringLiteral("track")) {
        updateTrack(object);
        if (type == QStringLiteral("track")) {
            const QString status = object.value(QStringLiteral("status")).toString();
            if (status == QStringLiteral("done")) ++m_downloaded;
            else if (status == QStringLiteral("skipped")) ++m_skipped;
            else if (status == QStringLiteral("error")) ++m_failed;
            if (status == QStringLiteral("done") || status == QStringLiteral("skipped")
                || status == QStringLiteral("error")) {
                emit countsChanged();
                const int total = std::max(1, static_cast<int>(m_tracks.size()));
                m_progress = std::min(100, static_cast<int>(
                    (m_downloaded + m_skipped + m_failed) * 100.0 / total));
                emit progressChanged();
            }
        }
        return;
    }
    if (type == QStringLiteral("done")) {
        m_downloaded = object.value(QStringLiteral("done")).toInt(m_downloaded);
        m_skipped = object.value(QStringLiteral("skipped")).toInt(m_skipped);
        m_failed = object.value(QStringLiteral("error")).toInt(m_failed);
        emit countsChanged();
        m_progress = 100;
        emit progressChanged();
        setStatus(m_failed > 0 ? QStringLiteral("done_with_errors") : QStringLiteral("done"));
    }
}

void Backend::onProcessFinished(int exitCode, QProcess::ExitStatus status) {
    const bool cancelled = m_cancelled;
    const Mode mode = m_mode;
    finishJob();
    if (cancelled || m_statusCode == QStringLiteral("error")
        || m_statusCode == QStringLiteral("done")
        || m_statusCode == QStringLiteral("done_with_errors")
        || m_statusCode == QStringLiteral("fetched")
        || m_statusCode == QStringLiteral("empty"))
        return;

    const QString stderr = QString::fromUtf8(m_process.readAllStandardError()).trimmed();
    if (exitCode != 0 || status != QProcess::NormalExit) {
        const QString detail = stderr.section('\n', -2).trimmed();
        setStatus(QStringLiteral("error"), detail.isEmpty()
                  ? tr("The helper exited unexpectedly.") : detail);
        return;
    }
    if (mode == Mode::Fetch)
        setStatus(QStringLiteral("error"), tr("No playlist data was returned."));
}

void Backend::onProcessError(QProcess::ProcessError error) {
    if (m_cancelled)
        return;
    finishJob();
    setStatus(QStringLiteral("error"), error == QProcess::FailedToStart
              ? tr("Could not start python3.") : m_process.errorString());
}

void Backend::chooseOutputDir() {
    m_picker->pickDirectory(m_outputDir);
}

void Backend::onDirectorySelected(const QString &path) {
    if (!path.isEmpty())
        setOutputDir(path);
}

void Backend::onPickerFailed(const QString &message) {
    setStatus(QStringLiteral("error"), message);
}

void Backend::openOutputFolder() {
    QDir().mkpath(m_outputDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_outputDir));
}
