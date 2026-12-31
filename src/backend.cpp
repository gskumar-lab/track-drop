#include "backend.h"
#include "filepicker.h"

#include <algorithm>
#include <cmath>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include "portalfilepicker.h"
#endif
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#endif
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
#include <QVersionNumber>

namespace {
QString detectLinkType(const QString &url) {
    const QString trimmed = url.trimmed();
    static const QRegularExpression spotifyPattern(
        QStringLiteral("(?:https?://open\\.spotify\\.com/(?:embed/)?(?:intl-[a-z-]+/)?|spotify:)(playlist|album|track|artist)[:/][A-Za-z0-9]+"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = spotifyPattern.match(trimmed);
    if (match.hasMatch())
        return match.captured(1).toLower();

    static const QRegularExpression ytPattern(
        QStringLiteral("^https?://(?:(?:www|m|music)\\.)?(?:youtube\\.com|youtu\\.be)/"),
        QRegularExpression::CaseInsensitiveOption);
    if (ytPattern.match(trimmed).hasMatch()) {
        if (trimmed.contains(QStringLiteral("/playlist"), Qt::CaseInsensitive)
            && trimmed.contains(QStringLiteral("list="), Qt::CaseInsensitive))
            return QStringLiteral("playlist");
        return QStringLiteral("track");
    }

    static const QRegularExpression scPattern(
        QStringLiteral("^https?://(?:(?:www|m|on)\\.)?soundcloud\\.com/\\S+"),
        QRegularExpression::CaseInsensitiveOption);
    if (scPattern.match(trimmed).hasMatch()) {
        if (trimmed.contains(QStringLiteral("/sets/"), Qt::CaseInsensitive))
            return QStringLiteral("playlist");
        return QStringLiteral("track");
    }

    static const QRegularExpression bcPattern(
        QStringLiteral("^https?://[A-Za-z0-9-]+\\.bandcamp\\.com/(album|track)/\\S+"),
        QRegularExpression::CaseInsensitiveOption);
    const auto bcMatch = bcPattern.match(trimmed);
    if (bcMatch.hasMatch())
        return bcMatch.captured(1).toLower();

    static const QRegularExpression amPattern(
        QStringLiteral("^https?://music\\.apple\\.com/(?:[a-z]{2}/)?(album|playlist|song)/\\S+"),
        QRegularExpression::CaseInsensitiveOption);
    const auto amMatch = amPattern.match(trimmed);
    if (amMatch.hasMatch()) {
        const QString kind = amMatch.captured(1).toLower();
        if (kind == QStringLiteral("song")
            || trimmed.contains(QStringLiteral("?i="), Qt::CaseInsensitive)
            || trimmed.contains(QStringLiteral("&i="), Qt::CaseInsensitive))
            return QStringLiteral("track");
        return kind;
    }

    static const QRegularExpression podcastPattern(
        QStringLiteral("(?:https?://open\\.spotify\\.com/(?:embed/)?(?:intl-[a-z-]+/)?|spotify:)(episode|show)[:/][A-Za-z0-9]+"),
        QRegularExpression::CaseInsensitiveOption);
    if (podcastPattern.match(trimmed).hasMatch())
        return QStringLiteral("podcast");

    static const QRegularExpression applePodcastPattern(
        QStringLiteral("^https?://podcasts\\.apple\\.com/(?:[a-z]{2}/)?podcast/(?:[^/]+/)?id\\d+"),
        QRegularExpression::CaseInsensitiveOption);
    if (applePodcastPattern.match(trimmed).hasMatch())
        return QStringLiteral("podcast");

    static const QRegularExpression rssPattern(
        QStringLiteral("^https?://[^\\s]+(?:\\.rss|\\.xml|/rss|/feed)(?:[/?#].*)?$"),
        QRegularExpression::CaseInsensitiveOption);
    if (rssPattern.match(trimmed).hasMatch())
        return QStringLiteral("podcast");

    static const QRegularExpression jsPattern(
        QStringLiteral("^https?://(?:www\\.)?jiosaavn\\.com/(song|album|featured|s/playlist)/\\S+"),
        QRegularExpression::CaseInsensitiveOption);
    const auto jsMatch = jsPattern.match(trimmed);
    if (jsMatch.hasMatch()) {
        const QString kind = jsMatch.captured(1).toLower();
        if (kind == QStringLiteral("song"))
            return QStringLiteral("track");
        if (kind == QStringLiteral("album"))
            return QStringLiteral("album");
        return QStringLiteral("playlist");
    }

    static const QRegularExpression dzPattern(
        QStringLiteral("^https?://(?:www\\.)?deezer\\.com/(?:[a-z]{2}/)?(track|album|playlist|artist)/\\d+"),
        QRegularExpression::CaseInsensitiveOption);
    const auto dzMatch = dzPattern.match(trimmed);
    if (dzMatch.hasMatch())
        return dzMatch.captured(1).toLower();

    if (trimmed.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)
        || trimmed.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)
        || trimmed.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive)
        || trimmed.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        return QStringLiteral("playlist");
    }
    if (!trimmed.isEmpty()
        && !trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        && !trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)
        && !trimmed.startsWith(QStringLiteral("spotify:"), Qt::CaseInsensitive)) {
        return QStringLiteral("search");
    }
    return {};
}

QString formatDuration(int milliseconds) {
    const int seconds = milliseconds / 1000;
    return QStringLiteral("%1:%2")
        .arg(seconds / 60)
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
} // namespace

#ifdef Q_OS_WIN
class WinFilePicker final : public FilePicker {
public:
    explicit WinFilePicker(QObject *parent = nullptr) : FilePicker(parent) {}

    void pickDirectory(const QString &currentPath) override {
        const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        IFileOpenDialog *dialog = nullptr;
        const HRESULT hrCreate = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog));
        if (FAILED(hrCreate) || !dialog) {
            if (SUCCEEDED(hrInit))
                CoUninitialize();
            emit failed(QStringLiteral("Could not open Windows folder dialog."));
            return;
        }
        DWORD opts = 0;
        dialog->GetOptions(&opts);
        dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        if (!currentPath.isEmpty()) {
            IShellItem *folder = nullptr;
            const std::wstring wpath = QDir::toNativeSeparators(currentPath).toStdWString();
            if (SUCCEEDED(SHCreateItemFromParsingName(wpath.c_str(), nullptr, IID_PPV_ARGS(&folder))) && folder) {
                dialog->SetFolder(folder);
                folder->Release();
            }
        }
        QString selected;
        if (SUCCEEDED(dialog->Show(nullptr))) {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    selected = QDir::fromNativeSeparators(QString::fromWCharArray(path));
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dialog->Release();
        if (SUCCEEDED(hrInit))
            CoUninitialize();
        if (!selected.isEmpty())
            emit directorySelected(selected);
    }
};
#elif !defined(Q_OS_LINUX)
class NullFilePicker final : public FilePicker {
public:
    explicit NullFilePicker(QObject *parent = nullptr) : FilePicker(parent) {}
    void pickDirectory(const QString &) override {}
};
#endif

Backend::Backend(QString workerScript, QObject *parent)
    : QObject(parent), m_workerScript(std::move(workerScript)) {
    m_python = findPythonExecutable();
    m_ytDlp = QStandardPaths::findExecutable(QStringLiteral("yt-dlp"));
    if (m_ytDlp.isEmpty())
        m_ytDlp = QStringLiteral("yt-dlp");
#ifdef Q_OS_LINUX
    m_picker = new PortalFilePicker(this);
#elif defined(Q_OS_WIN)
    m_picker = new WinFilePicker(this);
#else
    m_picker = new NullFilePicker(this);
#endif
    connect(m_picker, &FilePicker::directorySelected, this, &Backend::onDirectorySelected);
    connect(m_picker, &FilePicker::failed, this, &Backend::onPickerFailed);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &Backend::onProcessOutput);
    connect(&m_process, &QProcess::readyReadStandardError, this, [this]() {
        const QByteArray err = m_process.readAllStandardError();
        if (err.isEmpty())
            return;
        m_processStderr += QString::fromUtf8(err);
        if (QCoreApplication::applicationName() == QStringLiteral("trackdrop")) {
            appendLog(QString::fromUtf8(err).trimmed());
            fwrite(err.constData(), 1, static_cast<size_t>(err.size()), stderr);
            fflush(stderr);
        }
    });
    connect(&m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &Backend::onProcessFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &Backend::onProcessError);
    connect(&m_previewProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int, QProcess::ExitStatus) {
        if (!m_previewingUri.isEmpty()) {
            m_previewingUri.clear();
            emit previewChanged();
        }
    });
    connect(&m_candidateProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        m_candidateMatches.clear();
        if (status == QProcess::NormalExit && exitCode == 0) {
            const auto doc = QJsonDocument::fromJson(m_candidateProcess.readAllStandardOutput());
            const auto arr = doc.object().value(QStringLiteral("candidates")).toArray();
            for (const auto &val : arr) {
                QVariantMap m = val.toObject().toVariantMap();
                const int secs = m.value(QStringLiteral("duration")).toInt();
                m.insert(QStringLiteral("durationText"), secs > 0 ? formatDuration(secs * 1000) : QString{});
                m_candidateMatches.append(m);
            }
        }
        if (QCoreApplication::applicationName() == QStringLiteral("trackdrop")) {
            const QByteArray cerr = m_candidateProcess.readAllStandardError();
            if (!cerr.isEmpty())
                fwrite(cerr.constData(), 1, static_cast<size_t>(cerr.size()), stderr);
            fprintf(stderr, "[trackdrop] candidates -> %d found (exit=%d)\n",
                    static_cast<int>(m_candidateMatches.size()), exitCode);
            fflush(stderr);
        }
        m_loadingCandidates = false;
        emit candidatesChanged();
    });
    m_fetchTimer.setSingleShot(true);
    connect(&m_fetchTimer, &QTimer::timeout, this, [this] {
        if (m_mode != Mode::Fetch || m_process.state() == QProcess::NotRunning)
            return;
        m_cancelled = true;
        m_process.terminate();
        if (!m_process.waitForFinished(500)) {
            m_process.kill();
            m_process.waitForFinished(1000);
        }
        finishJob();
        setStatus(QStringLiteral("error"),
                  tr("Timed out reading the playlist. Check your network connection."));
    });
    loadSettings();
    checkTools();
    loadPendingResume();
    if (QCoreApplication::applicationName() == QStringLiteral("trackdrop")) {
        startImportServer(38472);
        if (m_autoCheckUpdates)
            QTimer::singleShot(2500, this, [this]() { checkForUpdates(true); });
    }
}

Backend::~Backend() {
    const bool wasDownload = (m_mode == Mode::Download);
    m_candidateProcess.disconnect();
    if (m_candidateProcess.state() != QProcess::NotRunning) {
        m_candidateProcess.terminate();
        if (!m_candidateProcess.waitForFinished(300)) {
            m_candidateProcess.kill();
            m_candidateProcess.waitForFinished(500);
        }
    }
    m_previewProcess.disconnect();
    if (m_previewProcess.state() != QProcess::NotRunning) {
        m_previewProcess.terminate();
        if (!m_previewProcess.waitForFinished(300)) {
            m_previewProcess.kill();
            m_previewProcess.waitForFinished(500);
        }
    }
    m_process.disconnect();
    if (m_process.state() != QProcess::NotRunning) {
        m_process.terminate();
        if (!m_process.waitForFinished(500)) {
            m_process.kill();
            m_process.waitForFinished(1000);
        }
    }
    if (m_installProcess) {
        m_installProcess->disconnect();
        if (m_installProcess->state() != QProcess::NotRunning) {
            m_installProcess->kill();
            m_installProcess->waitForFinished(1000);
        }
    }
    if (m_updateProcess) {
        m_updateProcess->disconnect();
        if (m_updateProcess->state() != QProcess::NotRunning) {
            m_updateProcess->kill();
            m_updateProcess->waitForFinished(1000);
        }
    }
    if (wasDownload)
        cleanupPartialFiles();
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
                    {QStringLiteral("duration_ms"), 204000},
                    {QStringLiteral("status"), QStringLiteral("done")},
                    {QStringLiteral("matchTitle"), QStringLiteral("Morning Light")},
                    {QStringLiteral("matchChannel"), QStringLiteral("North Harbor - Topic")},
                    {QStringLiteral("matchSource"), QStringLiteral("YouTube Music")}},
        QVariantMap{{QStringLiteral("index"), 2}, {QStringLiteral("title"), QStringLiteral("Paper Planes (feat. Juniper)")},
                    {QStringLiteral("artist"), QStringLiteral("The Long Way")},
                    {QStringLiteral("duration"), QStringLiteral("4:02")},
                    {QStringLiteral("duration_ms"), 242000},
                    {QStringLiteral("status"), QStringLiteral("done")},
                    {QStringLiteral("matchTitle"), QStringLiteral("Paper Planes")},
                    {QStringLiteral("matchChannel"), QStringLiteral("The Long Way - Topic")},
                    {QStringLiteral("matchSource"), QStringLiteral("JioSaavn")},
                    {QStringLiteral("match320"), true}},
        QVariantMap{{QStringLiteral("index"), 3}, {QStringLiteral("title"), QStringLiteral("Slow Motion")},
                    {QStringLiteral("artist"), QStringLiteral("Vera Sol")},
                    {QStringLiteral("duration"), QStringLiteral("2:58")},
                    {QStringLiteral("duration_ms"), 178000},
                    {QStringLiteral("status"), QStringLiteral("downloading")},
                    {QStringLiteral("matchTitle"), QStringLiteral("Slow Motion")},
                    {QStringLiteral("matchChannel"), QStringLiteral("Vera Sol - Topic")},
                    {QStringLiteral("matchSource"), QStringLiteral("YouTube Music")},
                    {QStringLiteral("progress"), 60}},
        QVariantMap{{QStringLiteral("index"), 4}, {QStringLiteral("title"), QStringLiteral("Afterglow")},
                    {QStringLiteral("artist"), QStringLiteral("Kite & Compass")},
                    {QStringLiteral("duration"), QStringLiteral("3:47")},
                    {QStringLiteral("duration_ms"), 227000},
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

#ifdef Q_OS_WIN
static QString windowsToolsRoot() {
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty())
        return QDir::cleanPath(localAppData + QStringLiteral("/trackdrop/tools"));
    return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                           + QStringLiteral("/tools"));
}

static void ensureWindowsToolsOnPath() {
    const QString root = windowsToolsRoot();
    if (root.isEmpty())
        return;
    const QString binDir = QDir::toNativeSeparators(root + QStringLiteral("/bin"));
    const QString pyDir = QDir::toNativeSeparators(root + QStringLiteral("/python"));
    const QString currentPath = qEnvironmentVariable("PATH");
    QStringList parts = currentPath.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    bool changed = false;
    for (const QString &dir : {pyDir, binDir}) {
        if (QDir(dir).exists() && !parts.contains(dir, Qt::CaseInsensitive)) {
            parts.prepend(dir);
            changed = true;
        }
    }
    if (changed)
        qputenv("PATH", parts.join(QLatin1Char(';')).toLocal8Bit());
}
#endif

QString Backend::findPythonExecutable() {
#ifdef Q_OS_WIN
    ensureWindowsToolsOnPath();
    for (const QString &name : {QStringLiteral("python"), QStringLiteral("python3"), QStringLiteral("py")}) {
        const QString exe = QStandardPaths::findExecutable(name);
        if (!exe.isEmpty() && !exe.contains(QStringLiteral("WindowsApps"), Qt::CaseInsensitive))
            return exe;
    }
    return {};
#else
    QString exe = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (exe.isEmpty())
        exe = QStandardPaths::findExecutable(QStringLiteral("python"));
    return exe;
#endif
}

void Backend::checkTools() {
#ifdef Q_OS_WIN
    ensureWindowsToolsOnPath();
#endif
    const QString python = findPythonExecutable();
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    // A path injected by tests is taken literally; the default name is looked
    // up on PATH.
    const QString ytdlp = m_ytDlp == QStringLiteral("yt-dlp")
                              ? QStandardPaths::findExecutable(m_ytDlp)
                              : (QFileInfo::exists(m_ytDlp) ? m_ytDlp : QString());
    QString jsRuntime = QStandardPaths::findExecutable(QStringLiteral("deno"));
    if (jsRuntime.isEmpty())
        jsRuntime = QStandardPaths::findExecutable(QStringLiteral("node"));
    if (jsRuntime.isEmpty())
        jsRuntime = QStandardPaths::findExecutable(QStringLiteral("bun"));
    m_dependencies = {
        QVariantMap{{QStringLiteral("name"), QStringLiteral("python3")},
                    {QStringLiteral("installed"), !python.isEmpty()},
                    {QStringLiteral("path"), python},
                    {QStringLiteral("optional"), false}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("yt-dlp")},
                    {QStringLiteral("installed"), !ytdlp.isEmpty()},
                    {QStringLiteral("path"), ytdlp},
                    {QStringLiteral("optional"), false}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("ffmpeg")},
                    {QStringLiteral("installed"), !ffmpeg.isEmpty()},
                    {QStringLiteral("path"), ffmpeg},
                    {QStringLiteral("optional"), false}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("js-runtime (deno/node)")},
                    {QStringLiteral("installed"), !jsRuntime.isEmpty()},
                    {QStringLiteral("path"), jsRuntime},
                    {QStringLiteral("optional"), true}},
    };
    QStringList missing;
    if (python.isEmpty()) missing << QStringLiteral("python3");
    if (ytdlp.isEmpty()) missing << QStringLiteral("yt-dlp");
    if (ffmpeg.isEmpty()) missing << QStringLiteral("ffmpeg");
    m_python = python;
    m_ready = missing.isEmpty();
    m_toolError = m_ready ? QString()
                          : tr("Missing %1 — install yt-dlp and ffmpeg to download audio.")
                                .arg(missing.join(QStringLiteral(", ")));
    if (!m_installingDeps) {
        if (m_ready && !m_installStatus.isEmpty()) {
            m_installStatus = tr("All dependencies are installed.");
            emit installingDepsChanged();
        } else if (!m_ready && m_installStatus == tr("All dependencies are installed.")) {
            m_installStatus.clear();
            emit installingDepsChanged();
        }
    }
    emit readyChanged();
}

void Backend::installDependencies() {
    if (m_installingDeps)
        return;
    checkTools();
    if (m_ready) {
        m_installStatus = tr("All dependencies are installed.");
        emit installingDepsChanged();
        return;
    }

    QStringList missingPkgs;
    for (const QVariant &entry : m_dependencies) {
        const QVariantMap map = entry.toMap();
        if (!map.value(QStringLiteral("installed")).toBool() && !map.value(QStringLiteral("optional")).toBool())
            missingPkgs << map.value(QStringLiteral("name")).toString();
    }

    QString program;
    QStringList args;
#ifdef Q_OS_WIN
    QString winget = QStandardPaths::findExecutable(QStringLiteral("winget"));
    if (winget.isEmpty()) {
        const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
        if (!localAppData.isEmpty()) {
            const QString candidate = localAppData + QStringLiteral("/Microsoft/WindowsApps/winget.exe");
            if (QFileInfo::exists(candidate))
                winget = candidate;
        }
    }
    const QString choco = QStandardPaths::findExecutable(QStringLiteral("choco"));
    const QString scoop = QStandardPaths::findExecutable(QStringLiteral("scoop"));
    const QString pip = QStandardPaths::findExecutable(QStringLiteral("pip"));
    if (!winget.isEmpty()) {
        QStringList ids;
        for (const QString &name : missingPkgs) {
            if (name == QStringLiteral("python3"))
                ids << QStringLiteral("Python.Python.3.12");
            else if (name == QStringLiteral("yt-dlp"))
                ids << QStringLiteral("yt-dlp.yt-dlp");
            else if (name == QStringLiteral("ffmpeg"))
                ids << QStringLiteral("Gyan.FFmpeg");
        }
        QString quotedWinget = winget;
        quotedWinget.replace(QLatin1Char('\''), QStringLiteral("''"));
        QStringList cmds;
        for (const QString &id : ids) {
            cmds << QStringLiteral("& '%1' install --id %2 -e --accept-package-agreements --accept-source-agreements")
                        .arg(quotedWinget, id);
        }
        program = QStringLiteral("powershell");
        args = {QStringLiteral("-NoProfile"), QStringLiteral("-Command"), cmds.join(QStringLiteral("; "))};
    } else if (!choco.isEmpty()) {
        QStringList chocoPkgs;
        for (const QString &name : missingPkgs)
            chocoPkgs << (name == QStringLiteral("python3") ? QStringLiteral("python") : name);
        program = choco;
        args = QStringList{QStringLiteral("install"), QStringLiteral("-y")} + chocoPkgs;
    } else if (!scoop.isEmpty()) {
        QStringList scoopPkgs;
        for (const QString &name : missingPkgs)
            scoopPkgs << (name == QStringLiteral("python3") ? QStringLiteral("python") : name);
        program = scoop;
        args = QStringList{QStringLiteral("install")} + scoopPkgs;
    } else if (!pip.isEmpty() && missingPkgs == QStringList{QStringLiteral("yt-dlp")}) {
        program = pip;
        args = {QStringLiteral("install"), QStringLiteral("--user"), QStringLiteral("yt-dlp")};
    } else {
        startWindowsDirectInstall(missingPkgs);
        return;
    }
#else
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    const QString pacman = QStandardPaths::findExecutable(QStringLiteral("pacman"));
    const QString aptGet = QStandardPaths::findExecutable(QStringLiteral("apt-get"));
    const QString dnf = QStandardPaths::findExecutable(QStringLiteral("dnf"));
    const QString zypper = QStandardPaths::findExecutable(QStringLiteral("zypper"));
    const QString pip3 = QStandardPaths::findExecutable(QStringLiteral("pip3"));

    if (!pkexec.isEmpty() && !pacman.isEmpty()) {
        QStringList archPkgs;
        for (const QString &name : missingPkgs)
            archPkgs << (name == QStringLiteral("python3") ? QStringLiteral("python") : name);
        program = pkexec;
        args = QStringList{pacman, QStringLiteral("-S"), QStringLiteral("--noconfirm"), QStringLiteral("--needed")} + archPkgs;
    } else if (!pkexec.isEmpty() && !aptGet.isEmpty()) {
        program = pkexec;
        args = QStringList{aptGet, QStringLiteral("install"), QStringLiteral("-y")} + missingPkgs;
    } else if (!pkexec.isEmpty() && !dnf.isEmpty()) {
        program = pkexec;
        args = QStringList{dnf, QStringLiteral("install"), QStringLiteral("-y")} + missingPkgs;
    } else if (!pkexec.isEmpty() && !zypper.isEmpty()) {
        program = pkexec;
        args = QStringList{zypper, QStringLiteral("--non-interactive"), QStringLiteral("install")} + missingPkgs;
    } else if (!pip3.isEmpty() && missingPkgs == QStringList{QStringLiteral("yt-dlp")}) {
        program = pip3;
        args = {QStringLiteral("install"), QStringLiteral("--user"), QStringLiteral("yt-dlp")};
    } else {
        m_installStatus = tr("No supported package installer found (tried pacman, apt-get, dnf, zypper, pip3).");
        emit installingDepsChanged();
        return;
    }
#endif

    m_installingDeps = true;
    m_installCancelled = false;
    m_installProgress = -1;
    m_installStatus = tr("Installing…");
    emit installingDepsChanged();

    delete m_installProcess;
    m_installProcess = new QProcess(this);
    m_installProcess->setProcessChannelMode(QProcess::MergedChannels);
    auto installLog = std::make_shared<QString>();
    connect(m_installProcess, &QProcess::readyReadStandardOutput, this, [this, installLog]() {
        const QString chunk = QString::fromUtf8(m_installProcess->readAllStandardOutput());
        if (chunk.isEmpty())
            return;
        *installLog += chunk;
        const QStringList lines = chunk.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts);
        for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
            const QString line = it->trimmed();
            if (!line.isEmpty()) {
                m_installStatus = line;
                emit installingDepsChanged();
                break;
            }
        }
    });
    connect(m_installProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, installLog](int exitCode, QProcess::ExitStatus status) {
        *installLog += QString::fromUtf8(m_installProcess->readAllStandardOutput());
        m_installingDeps = false;
#ifdef Q_OS_WIN
        auto readRegPath = [](const QString &key) {
            QSettings reg(key, QSettings::NativeFormat);
            const QString raw = reg.value(QStringLiteral("Path")).toString();
            if (raw.isEmpty())
                return QString{};
            const std::wstring wraw = raw.toStdWString();
            const DWORD needed = ExpandEnvironmentStringsW(wraw.c_str(), nullptr, 0);
            if (needed == 0)
                return raw;
            std::wstring buf(needed, L'\0');
            ExpandEnvironmentStringsW(wraw.c_str(), buf.data(), needed);
            return QString::fromWCharArray(buf.c_str());
        };
        const QString sysPath = readRegPath(QStringLiteral("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"));
        const QString usrPath = readRegPath(QStringLiteral("HKEY_CURRENT_USER\\Environment"));
        const QString combined = QStringList{usrPath, sysPath, qEnvironmentVariable("PATH")}.join(QLatin1Char(';'));
        if (!combined.isEmpty())
            qputenv("PATH", combined.toLocal8Bit());
#endif
        checkTools();
        m_installProgress = (exitCode == 0 && status == QProcess::NormalExit && m_ready) ? 100 : -1;
        if (m_installCancelled) {
            m_installStatus = tr("Installation cancelled.");
        } else if (exitCode == 0 && status == QProcess::NormalExit && m_ready) {
            m_installStatus = tr("All dependencies are installed.");
        } else {
            const QStringList lines = installLog->split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts);
            const QString lastLine = lines.isEmpty() ? QString() : lines.last().trimmed();
            m_installStatus = lastLine.isEmpty()
                                  ? tr("Installation failed (exit code %1).").arg(exitCode)
                                  : lastLine;
        }
        emit installingDepsChanged();
    });
    connect(m_installProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        m_installingDeps = false;
        m_installProgress = -1;
        if (!m_installCancelled)
            m_installStatus = m_installProcess->errorString();
        emit installingDepsChanged();
    });
    m_installProcess->start(program, args);
}

void Backend::cancelInstallDependencies() {
    if (!m_installingDeps)
        return;
    m_installCancelled = true;
    if (m_installReply)
        m_installReply->abort();
    if (m_installProcess && m_installProcess->state() != QProcess::NotRunning)
        m_installProcess->kill();
    m_installingDeps = false;
    m_installProgress = -1;
    m_installStatus = tr("Installation cancelled.");
    emit installingDepsChanged();
}

#ifdef Q_OS_WIN
void Backend::startWindowsDirectInstall(const QStringList &missingPkgs) {
    struct DepTask {
        QString label;
        QStringList urls;
        QString destPath;
        QString extractDir;
        bool extractFfmpegOnly = false;
    };

    const QString root = windowsToolsRoot();
    const QString pyDir = QDir::toNativeSeparators(root + QStringLiteral("/python"));
    const QString binDir = QDir::toNativeSeparators(root + QStringLiteral("/bin"));
    const QString tmpDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QDir().mkpath(binDir);

    auto tasks = std::make_shared<QList<DepTask>>();
    if (missingPkgs.contains(QStringLiteral("python3"))) {
        QDir().mkpath(pyDir);
        tasks->append({
            QStringLiteral("Python 3.12"),
            {QStringLiteral("https://www.python.org/ftp/python/3.12.8/python-3.12.8-embed-amd64.zip")},
            QDir::toNativeSeparators(tmpDir + QStringLiteral("/trackdrop-python.zip")),
            pyDir,
            false
        });
    }
    if (missingPkgs.contains(QStringLiteral("yt-dlp"))) {
        tasks->append({
            QStringLiteral("yt-dlp"),
            {QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe")},
            QDir::toNativeSeparators(binDir + QStringLiteral("/yt-dlp.exe")),
            QString(),
            false
        });
    }
    if (missingPkgs.contains(QStringLiteral("ffmpeg"))) {
        tasks->append({
            QStringLiteral("ffmpeg"),
            {
                QStringLiteral("https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip"),
                QStringLiteral("https://github.com/yt-dlp/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip")
            },
            QDir::toNativeSeparators(tmpDir + QStringLiteral("/trackdrop-ffmpeg.zip")),
            binDir,
            true
        });
    }

    if (tasks->isEmpty()) {
        checkTools();
        m_installProgress = m_ready ? 100 : -1;
        m_installStatus = m_ready ? tr("All dependencies are installed.") : m_toolError;
        emit installingDepsChanged();
        return;
    }

    m_installingDeps = true;
    m_installCancelled = false;
    m_installProgress = 0;
    m_installStatus = tr("Preparing download…");
    emit installingDepsChanged();

    auto *nam = new QNetworkAccessManager(this);
    auto runStep = std::make_shared<std::function<void(int, int)>>();

    auto finishInstall = [this, nam](bool ok, const QString &errorMsg) {
        m_installReply = nullptr;
        nam->deleteLater();
        m_installingDeps = false;
        if (m_installCancelled) {
            m_installProgress = -1;
            m_installStatus = tr("Installation cancelled.");
            emit installingDepsChanged();
            return;
        }
        checkTools();
        if (ok && m_ready) {
            m_installProgress = 100;
            m_installStatus = tr("All dependencies are installed.");
        } else {
            m_installProgress = -1;
            m_installStatus = errorMsg.isEmpty() ? m_toolError : errorMsg;
        }
        emit installingDepsChanged();
    };

    *runStep = [this, nam, tasks, runStep, finishInstall](int taskIdx, int urlIdx) {
        if (m_installCancelled) {
            finishInstall(false, QString());
            return;
        }
        if (taskIdx >= tasks->size()) {
            finishInstall(true, QString());
            return;
        }
        const DepTask task = tasks->at(taskIdx);
        if (urlIdx >= task.urls.size()) {
            finishInstall(false, tr("Failed to download %1.").arg(task.label));
            return;
        }

        m_installProgress = 0;
        m_installStatus = urlIdx == 0
                              ? tr("Downloading %1…").arg(task.label)
                              : tr("Retrying %1 from backup mirror…").arg(task.label);
        emit installingDepsChanged();

        auto file = std::make_shared<QSaveFile>(task.destPath);
        if (!file->open(QIODevice::WriteOnly)) {
            finishInstall(false, tr("Cannot write %1: %2").arg(task.destPath, file->errorString()));
            return;
        }

        QNetworkRequest req(QUrl(task.urls.at(urlIdx)));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("TrackDrop/%1").arg(appVersion()));
        QNetworkReply *reply = nam->get(req);
        m_installReply = reply;

        auto speedTimer = std::make_shared<QElapsedTimer>();
        speedTimer->start();
        auto emitTimer = std::make_shared<QElapsedTimer>();
        emitTimer->start();
        auto stalled = std::make_shared<bool>(false);
        auto *stallTimer = new QTimer(reply);
        stallTimer->setInterval(20000);
        stallTimer->setSingleShot(true);
        connect(stallTimer, &QTimer::timeout, reply, [reply, stalled]() {
            *stalled = true;
            reply->abort();
        });
        stallTimer->start();

        connect(reply, &QNetworkReply::readyRead, reply, [reply, file, stallTimer]() {
            stallTimer->start();
            file->write(reply->readAll());
        });

        connect(reply, &QNetworkReply::downloadProgress, this,
                [this, task, speedTimer, emitTimer](qint64 received, qint64 total) {
            if (m_installCancelled || received <= 0)
                return;
            if (emitTimer->elapsed() < 150 && received < total)
                return;
            emitTimer->restart();

            const double secs = std::max(0.1, speedTimer->elapsed() / 1000.0);
            const double bytesPerSec = received / secs;
            const QString speedStr = bytesPerSec >= 1024.0 * 1024.0
                                         ? QStringLiteral("%1 MB/s").arg(bytesPerSec / (1024.0 * 1024.0), 0, 'f', 1)
                                         : QStringLiteral("%1 KB/s").arg(bytesPerSec / 1024.0, 0, 'f', 0);
            const double recMb = received / (1024.0 * 1024.0);
            if (total > 0) {
                const int pct = qBound(0, static_cast<int>((received * 100) / total), 100);
                const double totMb = total / (1024.0 * 1024.0);
                m_installProgress = pct;
                m_installStatus = tr("Downloading %1… %2 / %3 MB (%4% · %5)")
                                      .arg(task.label)
                                      .arg(recMb, 0, 'f', 1)
                                      .arg(totMb, 0, 'f', 1)
                                      .arg(pct)
                                      .arg(speedStr);
            } else {
                m_installProgress = -1;
                m_installStatus = tr("Downloading %1… %2 MB (%3)")
                                      .arg(task.label)
                                      .arg(recMb, 0, 'f', 1)
                                      .arg(speedStr);
            }
            emit installingDepsChanged();
        });

        connect(reply, &QNetworkReply::finished, this,
                [this, reply, file, stallTimer, stalled, task, taskIdx, urlIdx, runStep, finishInstall]() {
            stallTimer->stop();
            if (m_installReply == reply)
                m_installReply = nullptr;
            const QNetworkReply::NetworkError err = reply->error();
            const QString errStr = reply->errorString();
            if (err == QNetworkReply::NoError && !m_installCancelled)
                file->write(reply->readAll());
            reply->deleteLater();

            if (m_installCancelled) {
                file->cancelWriting();
                finishInstall(false, QString());
                return;
            }
            if (err != QNetworkReply::NoError) {
                file->cancelWriting();
                if (urlIdx + 1 < task.urls.size()) {
                    (*runStep)(taskIdx, urlIdx + 1);
                } else {
                    finishInstall(false, *stalled
                                             ? tr("Download stalled for %1.").arg(task.label)
                                             : errStr);
                }
                return;
            }
            if (!file->commit()) {
                finishInstall(false, tr("Failed to save %1: %2").arg(task.label, file->errorString()));
                return;
            }

            if (task.extractDir.isEmpty()) {
                (*runStep)(taskIdx + 1, 0);
                return;
            }

            m_installProgress = -1;
            m_installStatus = tr("Extracting %1…").arg(task.label);
            emit installingDepsChanged();

            auto psQuote = [](QString value) {
                return QLatin1Char('\'') + value.replace(QLatin1Char('\''), QStringLiteral("''")) + QLatin1Char('\'');
            };
            QString psCmd;
            if (task.extractFfmpegOnly) {
                psCmd = QStringLiteral(
                    "$ErrorActionPreference = 'Stop'; "
                    "Add-Type -AssemblyName System.IO.Compression.FileSystem; "
                    "$zip = [System.IO.Compression.ZipFile]::OpenRead(%1); "
                    "try { "
                    "foreach ($entry in $zip.Entries) { "
                    "if ($entry.Name -eq 'ffmpeg.exe' -or $entry.Name -eq 'ffprobe.exe') { "
                    "[System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path %2 $entry.Name), $true) "
                    "} "
                    "} "
                    "} finally { $zip.Dispose() }")
                    .arg(psQuote(task.destPath), psQuote(task.extractDir));
            } else {
                psCmd = QStringLiteral(
                    "$ErrorActionPreference = 'Stop'; "
                    "Expand-Archive -Path %1 -DestinationPath %2 -Force")
                    .arg(psQuote(task.destPath), psQuote(task.extractDir));
            }

            delete m_installProcess;
            m_installProcess = new QProcess(this);
            m_installProcess->setProcessChannelMode(QProcess::MergedChannels);
            connect(m_installProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                    this, [this, task, taskIdx, runStep, finishInstall](int exitCode, QProcess::ExitStatus status) {
                QFile::remove(task.destPath);
                if (m_installCancelled) {
                    finishInstall(false, QString());
                    return;
                }
                if (exitCode == 0 && status == QProcess::NormalExit) {
                    (*runStep)(taskIdx + 1, 0);
                } else {
                    const QString out = QString::fromUtf8(m_installProcess->readAllStandardOutput()).trimmed();
                    finishInstall(false, out.isEmpty()
                                             ? tr("Failed to extract %1 (exit code %2).").arg(task.label).arg(exitCode)
                                             : out.section(QLatin1Char('\n'), -1).trimmed());
                }
            });
            m_installProcess->start(QStringLiteral("powershell"),
                                    {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
                                     QStringLiteral("Bypass"), QStringLiteral("-Command"), psCmd});
        });
    };

    (*runStep)(0, 0);
}
#endif

void Backend::setPlaylistUrl(const QString &url) {
    const QString trimmed = url.trimmed();
    const QString detected = detectLinkType(trimmed);
    const bool urlChanged = m_playlistUrl != trimmed;
    const bool typeChanged = m_linkType != detected;
    if (!urlChanged && !typeChanged)
        return;
    m_playlistUrl = trimmed;
    m_linkType = detected;
    if (urlChanged)
        emit playlistUrlChanged();
    if (typeChanged)
        emit linkTypeChanged();
}

void Backend::setOutputDir(const QString &dir) {
    QString cleaned = dir.trimmed();
    while (cleaned.size() > 1 && cleaned.endsWith('/'))
        cleaned.chop(1);
    if (m_outputDir == cleaned)
        return;
    m_outputDir = cleaned;
    saveSettings();
    emit outputDirChanged();
}

void Backend::setFormat(const QString &format) {
    if (format != QStringLiteral("m4a") && format != QStringLiteral("mp3")
        && format != QStringLiteral("opus"))
        return;
    if (m_format == format)
        return;
    m_format = format;
    saveSettings();
    emit formatChanged();
}

void Backend::setConvertAudio(bool enabled) {
    if (m_convertAudio == enabled)
        return;
    m_convertAudio = enabled;
    saveSettings();
    emit convertAudioChanged();
}

void Backend::setQuality(const QString &quality) {
    const QString normalized = quality == QStringLiteral("0") ? quality : quality.toUpper();
    if (normalized != QStringLiteral("0") && normalized != QStringLiteral("320K")
        && normalized != QStringLiteral("192K") && normalized != QStringLiteral("128K"))
        return;
    if (m_quality == normalized)
        return;
    m_quality = normalized;
    saveSettings();
    emit qualityChanged();
}

void Backend::setFilenameTemplate(const QString &tmpl) {
    const QString cleaned = tmpl.trimmed();
    if (cleaned.isEmpty() || m_filenameTemplate == cleaned)
        return;
    m_filenameTemplate = cleaned;
    saveSettings();
    emit filenameTemplateChanged();
}

void Backend::setRateLimit(const QString &rate) {
    const QString cleaned = rate.trimmed().toUpper();
    if (!cleaned.isEmpty() && cleaned != QStringLiteral("5M")
        && cleaned != QStringLiteral("2M") && cleaned != QStringLiteral("1M")
        && cleaned != QStringLiteral("500K"))
        return;
    if (m_rateLimit == cleaned)
        return;
    m_rateLimit = cleaned;
    saveSettings();
    emit rateLimitChanged();
}

void Backend::setCookiesSource(const QString &source) {
    const QString cleaned = source.trimmed();
    if (m_cookiesSource == cleaned)
        return;
    m_cookiesSource = cleaned;
    saveSettings();
    emit cookiesSourceChanged();
}

void Backend::setProxyUrl(const QString &url) {
    const QString cleaned = url.trimmed();
    if (m_proxyUrl == cleaned)
        return;
    m_proxyUrl = cleaned;
    saveSettings();
    emit proxyUrlChanged();
}

void Backend::setPipedUrl(const QString &url) {
    QString cleaned = url.trimmed();
    while (cleaned.endsWith(QLatin1Char('/')))
        cleaned.chop(1);
    if (m_pipedUrl == cleaned)
        return;
    m_pipedUrl = cleaned;
    saveSettings();
    emit pipedUrlChanged();
}

void Backend::setExportPlaylist(bool enabled) {
    if (m_exportPlaylist == enabled)
        return;
    m_exportPlaylist = enabled;
    saveSettings();
    emit exportPlaylistChanged();
}

void Backend::setSaveLyrics(bool enabled) {
    if (m_saveLyrics == enabled)
        return;
    m_saveLyrics = enabled;
    saveSettings();
    emit saveLyricsChanged();
}

void Backend::setEmbedLyrics(bool enabled) {
    if (m_embedLyrics == enabled)
        return;
    m_embedLyrics = enabled;
    saveSettings();
    emit embedLyricsChanged();
}

void Backend::setSponsorBlock(bool enabled) {
    if (m_sponsorBlock == enabled)
        return;
    m_sponsorBlock = enabled;
    saveSettings();
    emit sponsorBlockChanged();
}

void Backend::setSaveCoverFile(bool enabled) {
    if (m_saveCoverFile == enabled)
        return;
    m_saveCoverFile = enabled;
    saveSettings();
    emit saveCoverFileChanged();
}

void Backend::setTrimSilence(bool enabled) {
    if (m_trimSilence == enabled)
        return;
    m_trimSilence = enabled;
    saveSettings();
    emit trimSilenceChanged();
}

void Backend::setNormalizeAudio(bool enabled) {
    if (m_normalizeAudio == enabled)
        return;
    m_normalizeAudio = enabled;
    saveSettings();
    emit normalizeAudioChanged();
}

void Backend::setOpenWhenDone(bool enabled) {
    if (m_openWhenDone == enabled)
        return;
    m_openWhenDone = enabled;
    saveSettings();
    emit openWhenDoneChanged();
}

void Backend::setPreferJioSaavn(bool enabled) {
    if (m_preferJioSaavn == enabled)
        return;
    m_preferJioSaavn = enabled;
    saveSettings();
    emit preferJioSaavnChanged();
}

void Backend::setCoverSize(int size) {
    if (size != 0 && size != 640 && size != 300)
        size = 0;
    if (m_coverSize == size)
        return;
    m_coverSize = size;
    saveSettings();
    emit coverSizeChanged();
}

void Backend::setEnrichMetadata(bool enabled) {
    if (m_enrichMetadata == enabled)
        return;
    m_enrichMetadata = enabled;
    saveSettings();
    emit enrichMetadataChanged();
}

void Backend::setZoomFactor(double factor) {
    factor = std::clamp(std::round(factor * 10.0) / 10.0, 0.75, 1.75);
    if (qFuzzyCompare(m_zoomFactor, factor))
        return;
    m_zoomFactor = factor;
    saveSettings();
    emit zoomFactorChanged();
}

void Backend::setSpotifyClientId(const QString &id) {
    const QString cleaned = id.trimmed();
    if (m_spotifyClientId == cleaned)
        return;
    m_spotifyClientId = cleaned;
    saveSettings();
    emit spotifyCredentialsChanged();
}

void Backend::setSpotifyClientSecret(const QString &secret) {
    const QString cleaned = secret.trimmed();
    if (m_spotifyClientSecret == cleaned)
        return;
    m_spotifyClientSecret = cleaned;
    saveSettings();
    emit spotifyCredentialsChanged();
}

void Backend::setDeezerArl(const QString &arl) {
    const QString cleaned = arl.trimmed();
    if (m_deezerArl == cleaned)
        return;
    m_deezerArl = cleaned;
    saveSettings();
    emit deezerArlChanged();
}

void Backend::setMatchJobs(int jobs) {
    jobs = std::clamp(jobs, 1, 16);
    if (m_matchJobs == jobs)
        return;
    m_matchJobs = jobs;
    saveSettings();
    emit matchJobsChanged();
}

void Backend::setDownloadJobs(int jobs) {
    jobs = std::clamp(jobs, 1, 16);
    if (m_downloadJobs == jobs)
        return;
    m_downloadJobs = jobs;
    saveSettings();
    emit downloadJobsChanged();
}

void Backend::setEmbedArt(bool enabled) {
    if (m_embedArt == enabled)
        return;
    m_embedArt = enabled;
    saveSettings();
    emit embedArtChanged();
}

void Backend::setUseSpotifyCover(bool enabled) {
    if (m_useSpotifyCover == enabled)
        return;
    m_useSpotifyCover = enabled;
    saveSettings();
    emit useSpotifyCoverChanged();
}

void Backend::setForceOverwrite(bool enabled) {
    if (m_forceOverwrite == enabled)
        return;
    m_forceOverwrite = enabled;
    saveSettings();
    emit forceOverwriteChanged();
}

void Backend::loadSettings() {
    if (QCoreApplication::applicationName() != QStringLiteral("trackdrop"))
        return;
    QSettings settings(QStringLiteral("trackdrop"), QStringLiteral("trackdrop"));
    const QString out = settings.value(QStringLiteral("outputDir")).toString().trimmed();
    if (!out.isEmpty())
        m_outputDir = out;
    const QString fmt = settings.value(QStringLiteral("format")).toString();
    if (fmt == QStringLiteral("m4a") || fmt == QStringLiteral("mp3")
        || fmt == QStringLiteral("opus"))
        m_format = fmt;
    m_convertAudio = settings.value(QStringLiteral("convertAudio"), m_convertAudio).toBool();
    const QString qual = settings.value(QStringLiteral("quality")).toString();
    if (qual == QStringLiteral("0") || qual == QStringLiteral("320K")
        || qual == QStringLiteral("192K") || qual == QStringLiteral("128K"))
        m_quality = qual;
    const QString tmpl = settings.value(QStringLiteral("filenameTemplate")).toString().trimmed();
    if (!tmpl.isEmpty())
        m_filenameTemplate = tmpl;
    const QString rate = settings.value(QStringLiteral("rateLimit")).toString().trimmed().toUpper();
    if (rate == QStringLiteral("5M") || rate == QStringLiteral("2M")
        || rate == QStringLiteral("1M") || rate == QStringLiteral("500K"))
        m_rateLimit = rate;
    m_cookiesSource = settings.value(QStringLiteral("cookiesSource"), m_cookiesSource).toString().trimmed();
    m_proxyUrl = settings.value(QStringLiteral("proxyUrl"), m_proxyUrl).toString().trimmed();
    m_pipedUrl = settings.value(QStringLiteral("pipedUrl"), m_pipedUrl).toString().trimmed();
    m_matchJobs = std::clamp(settings.value(QStringLiteral("matchJobs"), m_matchJobs).toInt(), 1, 16);
    m_downloadJobs = std::clamp(settings.value(QStringLiteral("downloadJobs"), m_downloadJobs).toInt(), 1, 16);
    m_embedArt = settings.value(QStringLiteral("embedArt"), m_embedArt).toBool();
    m_useSpotifyCover = settings.value(QStringLiteral("useSpotifyCover"), m_useSpotifyCover).toBool();
    m_forceOverwrite = settings.value(QStringLiteral("forceOverwrite"), m_forceOverwrite).toBool();
    m_exportPlaylist = settings.value(QStringLiteral("exportPlaylist"), m_exportPlaylist).toBool();
    m_saveLyrics = settings.value(QStringLiteral("saveLyrics"), m_saveLyrics).toBool();
    m_embedLyrics = settings.value(QStringLiteral("embedLyrics"), m_embedLyrics).toBool();
    m_sponsorBlock = settings.value(QStringLiteral("sponsorBlock"), m_sponsorBlock).toBool();
    m_saveCoverFile = settings.value(QStringLiteral("saveCoverFile"), m_saveCoverFile).toBool();
    m_trimSilence = settings.value(QStringLiteral("trimSilence"), m_trimSilence).toBool();
    m_normalizeAudio = settings.value(QStringLiteral("normalizeAudio"), m_normalizeAudio).toBool();
    m_openWhenDone = settings.value(QStringLiteral("openWhenDone"), m_openWhenDone).toBool();
    const QString prefSrc = settings.value(QStringLiteral("preferredSource"), QStringLiteral("jiosaavn")).toString().trimmed().toLower();
    m_preferJioSaavn = (prefSrc != QStringLiteral("youtube"));
    m_coverSize = settings.value(QStringLiteral("coverSize"), m_coverSize).toInt();
    if (m_coverSize != 0 && m_coverSize != 640 && m_coverSize != 300)
        m_coverSize = 0;
    m_enrichMetadata = settings.value(QStringLiteral("enrichMetadata"), m_enrichMetadata).toBool();
    m_zoomFactor = std::clamp(settings.value(QStringLiteral("zoomFactor"), m_zoomFactor).toDouble(), 0.75, 1.75);
    m_spotifyClientId = settings.value(QStringLiteral("spotifyClientId")).toString().trimmed();
    m_spotifyClientSecret = settings.value(QStringLiteral("spotifyClientSecret")).toString().trimmed();
    m_deezerArl = settings.value(QStringLiteral("deezerArl")).toString().trimmed();
    m_autoCheckUpdates = settings.value(QStringLiteral("autoCheckUpdates"), m_autoCheckUpdates).toBool();
    m_lastUpdateCheck = settings.value(QStringLiteral("lastUpdateCheck"), 0).toLongLong();
    const QByteArray histJson = settings.value(QStringLiteral("recentHistory")).toByteArray();
    if (!histJson.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(histJson);
        if (doc.isArray())
            m_recentHistory = doc.array().toVariantList();
    }
}

void Backend::saveSettings() const {
    if (QCoreApplication::applicationName() != QStringLiteral("trackdrop"))
        return;
    QSettings settings(QStringLiteral("trackdrop"), QStringLiteral("trackdrop"));
    settings.setValue(QStringLiteral("outputDir"), m_outputDir);
    settings.setValue(QStringLiteral("format"), m_format);
    settings.setValue(QStringLiteral("convertAudio"), m_convertAudio);
    settings.setValue(QStringLiteral("quality"), m_quality);
    settings.setValue(QStringLiteral("filenameTemplate"), m_filenameTemplate);
    settings.setValue(QStringLiteral("rateLimit"), m_rateLimit);
    settings.setValue(QStringLiteral("cookiesSource"), m_cookiesSource);
    settings.setValue(QStringLiteral("proxyUrl"), m_proxyUrl);
    settings.setValue(QStringLiteral("pipedUrl"), m_pipedUrl);
    settings.setValue(QStringLiteral("matchJobs"), m_matchJobs);
    settings.setValue(QStringLiteral("downloadJobs"), m_downloadJobs);
    settings.setValue(QStringLiteral("embedArt"), m_embedArt);
    settings.setValue(QStringLiteral("useSpotifyCover"), m_useSpotifyCover);
    settings.setValue(QStringLiteral("forceOverwrite"), m_forceOverwrite);
    settings.setValue(QStringLiteral("exportPlaylist"), m_exportPlaylist);
    settings.setValue(QStringLiteral("saveLyrics"), m_saveLyrics);
    settings.setValue(QStringLiteral("embedLyrics"), m_embedLyrics);
    settings.setValue(QStringLiteral("sponsorBlock"), m_sponsorBlock);
    settings.setValue(QStringLiteral("saveCoverFile"), m_saveCoverFile);
    settings.setValue(QStringLiteral("trimSilence"), m_trimSilence);
    settings.setValue(QStringLiteral("normalizeAudio"), m_normalizeAudio);
    settings.setValue(QStringLiteral("openWhenDone"), m_openWhenDone);
    settings.setValue(QStringLiteral("preferredSource"), m_preferJioSaavn ? QStringLiteral("jiosaavn") : QStringLiteral("youtube"));
    settings.setValue(QStringLiteral("coverSize"), m_coverSize);
    settings.setValue(QStringLiteral("enrichMetadata"), m_enrichMetadata);
    settings.setValue(QStringLiteral("zoomFactor"), m_zoomFactor);
    settings.setValue(QStringLiteral("spotifyClientId"), m_spotifyClientId);
    settings.setValue(QStringLiteral("spotifyClientSecret"), m_spotifyClientSecret);
    settings.setValue(QStringLiteral("deezerArl"), m_deezerArl);
    settings.setValue(QStringLiteral("autoCheckUpdates"), m_autoCheckUpdates);
    settings.setValue(QStringLiteral("lastUpdateCheck"), m_lastUpdateCheck);
    settings.setValue(QStringLiteral("recentHistory"), QJsonDocument(QJsonArray::fromVariantList(m_recentHistory)).toJson(QJsonDocument::Compact));
}

void Backend::setFinishInBackground(bool enabled) {
    if (m_finishInBackground == enabled)
        return;
    m_finishInBackground = enabled;
    QGuiApplication::setQuitOnLastWindowClosed(!enabled);
    emit finishInBackgroundChanged();
}

void Backend::cleanupPartialFiles() const {
    if (m_outputDir.trimmed().isEmpty())
        return;
    const QString targetDir = (!m_playlistTitle.isEmpty() && m_linkType != QStringLiteral("track"))
                                  ? m_outputDir + QLatin1Char('/') + m_playlistTitle
                                  : m_outputDir;
    QStringList patterns{
        QStringLiteral("*.ytdl"),
        QStringLiteral("*.temp"),
        QStringLiteral("*.norm.*"),
        QStringLiteral("*.trimmed.*"),
        QStringLiteral("*.jiosaavn.mp4"),
        QStringLiteral(".*.piped.*"),
    };
    if (m_linkType != QStringLiteral("podcast"))
        patterns << QStringLiteral("*.part");
    for (const QString &dirPath : {m_outputDir, targetDir}) {
        QDir dir(dirPath);
        if (!dir.exists())
            continue;
        const QStringList leftovers = dir.entryList(patterns, QDir::Files);
        for (const QString &name : leftovers)
            dir.remove(name);
    }
}

void Backend::savePendingResume(bool active) const {
    if (QCoreApplication::applicationName() != QStringLiteral("trackdrop"))
        return;
    QSettings settings(QStringLiteral("trackdrop"), QStringLiteral("trackdrop"));
    if (!active || m_tracks.isEmpty()) {
        settings.remove(QStringLiteral("pendingResume"));
        return;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("url"), m_playlistUrl);
    obj.insert(QStringLiteral("title"), m_playlistTitle);
    obj.insert(QStringLiteral("subtitle"), m_playlistSubtitle);
    obj.insert(QStringLiteral("cover"), m_playlistCover);
    obj.insert(QStringLiteral("linkType"), m_linkType);
    obj.insert(QStringLiteral("downloaded"), m_downloaded);
    obj.insert(QStringLiteral("skipped"), m_skipped);
    obj.insert(QStringLiteral("failed"), m_failed);
    obj.insert(QStringLiteral("tracks"), QJsonArray::fromVariantList(m_tracks));
    settings.setValue(QStringLiteral("pendingResume"), QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

void Backend::loadPendingResume() {
    if (QCoreApplication::applicationName() != QStringLiteral("trackdrop"))
        return;
    QSettings settings(QStringLiteral("trackdrop"), QStringLiteral("trackdrop"));
    const QByteArray raw = settings.value(QStringLiteral("pendingResume")).toByteArray();
    if (raw.isEmpty())
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
        return;
    const QJsonObject obj = doc.object();
    const QJsonArray arr = obj.value(QStringLiteral("tracks")).toArray();
    if (arr.isEmpty())
        return;
    m_playlistUrl = obj.value(QStringLiteral("url")).toString();
    m_playlistTitle = obj.value(QStringLiteral("title")).toString();
    m_playlistSubtitle = obj.value(QStringLiteral("subtitle")).toString();
    m_playlistCover = obj.value(QStringLiteral("cover")).toString();
    m_linkType = obj.value(QStringLiteral("linkType")).toString();
    m_downloaded = obj.value(QStringLiteral("downloaded")).toInt();
    m_skipped = obj.value(QStringLiteral("skipped")).toInt();
    m_failed = obj.value(QStringLiteral("failed")).toInt();
    m_tracks = arr.toVariantList();
    m_paused = true;
    m_statusCode = QStringLiteral("paused");
}

void Backend::addRecentHistory(const QVariantMap &entry) {
    const QString url = entry.value(QStringLiteral("url")).toString().trimmed();
    if (url.isEmpty())
        return;
    for (int i = m_recentHistory.size() - 1; i >= 0; --i) {
        if (m_recentHistory.at(i).toMap().value(QStringLiteral("url")).toString() == url)
            m_recentHistory.removeAt(i);
    }
    m_recentHistory.prepend(entry);
    while (m_recentHistory.size() > 15)
        m_recentHistory.removeLast();
    saveSettings();
    emit recentHistoryChanged();
}

void Backend::clearHistory() {
    if (m_recentHistory.isEmpty())
        return;
    m_recentHistory.clear();
    saveSettings();
    emit recentHistoryChanged();
}

void Backend::removeHistoryItem(const QString &url) {
    bool removed = false;
    for (int i = m_recentHistory.size() - 1; i >= 0; --i) {
        if (m_recentHistory.at(i).toMap().value(QStringLiteral("url")).toString() == url) {
            m_recentHistory.removeAt(i);
            removed = true;
        }
    }
    if (removed) {
        saveSettings();
        emit recentHistoryChanged();
    }
}

void Backend::notifyFinished() const {
    if (QCoreApplication::applicationName() != QStringLiteral("trackdrop"))
        return;
    const QString body = m_matchOnlyJob
                             ? tr("Matched: %1 found, %2 failed").arg(m_downloaded).arg(m_failed)
                             : tr("Finished: %1 downloaded, %2 already present, %3 failed")
                                   .arg(m_downloaded)
                                   .arg(m_skipped)
                                   .arg(m_failed);
#ifdef Q_OS_LINUX
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("Notify"));
    msg << QStringLiteral("TrackDrop") << uint(0) << QStringLiteral("trackdrop")
        << QStringLiteral("TrackDrop") << body << QStringList{} << QVariantMap{} << int(5000);
    QDBusConnection::sessionBus().send(msg);
#elif defined(Q_OS_WIN)
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"TrackDropNotify", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (!hwnd)
        return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_INFO | NIF_TIP;
    nid.hIcon = LoadIconW(GetModuleHandleW(nullptr), L"IDI_ICON1");
    if (!nid.hIcon)
        nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    nid.dwInfoFlags = NIIF_INFO;
    wcsncpy_s(nid.szTip, L"TrackDrop", _TRUNCATE);
    wcsncpy_s(nid.szInfoTitle, L"TrackDrop", _TRUNCATE);
    const std::wstring wbody = body.toStdWString();
    wcsncpy_s(nid.szInfo, wbody.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &nid);
    QTimer::singleShot(6000, qApp, [hwnd]() {
        NOTIFYICONDATAW del{};
        del.cbSize = sizeof(del);
        del.hWnd = hwnd;
        del.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &del);
        DestroyWindow(hwnd);
    });
#endif
}

void Backend::setStatus(const QString &code, const QString &detail) {
    m_statusCode = code;
    m_statusDetail = detail;
    emit statusChanged();
}

QString Backend::extractWorkerScript(QString *error) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = tr("Could not create the app data folder.");
        return {};
    }
    const QString path = dir + QStringLiteral("/trackdrop_worker.py");
    QFile source(QStringLiteral(":/trackdrop_worker.py"));
    if (!source.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("The bundled worker script is missing.");
        return {};
    }
    QSaveFile target(path);
    if (!target.open(QIODevice::WriteOnly) || target.write(source.readAll()) < 0 || !target.commit()) {
        if (error)
            *error = tr("Could not write the worker script to %1.").arg(path);
        return {};
    }
    return path;
}

QString Backend::workerPath() {
    if (!m_workerScript.isEmpty())
        return m_workerScript;
    QString error;
    const QString path = extractWorkerScript(&error);
    if (path.isEmpty())
        setStatus(QStringLiteral("error"), error);
    return path;
}

QString Backend::writeTracksFile(const QVariantList &tracks) {
    delete m_tmp;
    m_tmp = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/trackdrop-XXXXXX"));
    if (!m_tmp->isValid())
        return {};
    const QString path = m_tmp->path() + QStringLiteral("/tracks.json");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    QJsonObject payload{{QStringLiteral("tracks"), QJsonArray::fromVariantList(tracks)}};
    if (!m_playlistTitle.isEmpty())
        payload.insert(QStringLiteral("title"), m_playlistTitle);
    if (!m_playlistType.isEmpty())
        payload.insert(QStringLiteral("type"), m_playlistType);
    if (!m_playlistCover.isEmpty())
        payload.insert(QStringLiteral("cover"), m_playlistCover);
    payload.insert(QStringLiteral("use_spotify_cover"), m_useSpotifyCover);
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
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("TRACKDROP_YTDLP"), m_ytDlp);
    if (!m_spotifyClientId.isEmpty() && !m_spotifyClientSecret.isEmpty()) {
        env.insert(QStringLiteral("SPOTIFY_CLIENT_ID"), m_spotifyClientId);
        env.insert(QStringLiteral("SPOTIFY_CLIENT_SECRET"), m_spotifyClientSecret);
    }
    if (!m_cookiesSource.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_COOKIES"), m_cookiesSource);
    if (!m_proxyUrl.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_PROXY"), m_proxyUrl);
    if (!m_pipedUrl.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_PIPED_URL"), m_pipedUrl);
    if (!m_deezerArl.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_DEEZER_ARL"), m_deezerArl);
    m_process.setProcessEnvironment(env);

    m_mode = mode;
    m_cancelled = false;
    m_lineBuffer.clear();
    m_processStderr.clear();
    m_busy = true;
    if (mode == Mode::Download && !m_matchOnlyJob)
        startSleepInhibit();
    if (QCoreApplication::applicationName() == QStringLiteral("trackdrop")) {
        const QString msg = QStringLiteral("[trackdrop] start: ") + args.join(QLatin1Char(' '));
        appendLog(msg);
        fprintf(stderr, "%s\n", qPrintable(msg));
        fflush(stderr);
    }
    m_progress = 0;
    emit busyChanged();
    emit progressChanged();
    delete m_locker;
    m_locker = new QEventLoopLocker;
    if (mode == Mode::Fetch && m_fetchTimeoutMs > 0)
        m_fetchTimer.start(m_fetchTimeoutMs);
    else
        m_fetchTimer.stop();
    m_process.start(m_python.isEmpty() ? QStringLiteral("python3") : m_python, command);
}

void Backend::fetchPlaylist() {
    if (m_busy || m_playlistUrl.isEmpty())
        return;
    if (m_linkType == QStringLiteral("search")) {
        m_searchResults.clear();
        emit searchResultsChanged();
        setStatus(QStringLiteral("searching"));
        startWorker(Mode::Search, {QStringLiteral("search"), m_playlistUrl});
        return;
    }
    m_downloaded = m_failed = m_skipped = 0;
    if (m_paused) {
        m_paused = false;
        emit pausedChanged();
    }
    m_tracks.clear();
    m_playlistTitle.clear();
    m_playlistSubtitle.clear();
    m_playlistCover.clear();
    m_playlistType.clear();
    m_playlistWarning.clear();
    emit tracksChanged();
    emit playlistChanged();
    emit countsChanged();
    setStatus(QStringLiteral("fetching"));
    startWorker(Mode::Fetch, {QStringLiteral("fetch"), m_playlistUrl});
}

void Backend::setTrackSelected(int index, bool selected) {
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        if (track.value(QStringLiteral("index")).toInt() == index) {
            track.insert(QStringLiteral("selected"), selected);
            m_tracks[i] = track;
            emit tracksChanged();
            return;
        }
    }
}

void Backend::selectAllTracks(bool selected) {
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        track.insert(QStringLiteral("selected"), selected);
        m_tracks[i] = track;
    }
    emit tracksChanged();
}

void Backend::selectRemainingTracks() {
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        const QString status = track.value(QStringLiteral("status")).toString();
        track.insert(QStringLiteral("selected"),
                     status != QStringLiteral("done") && status != QStringLiteral("skipped"));
        m_tracks[i] = track;
    }
    emit tracksChanged();
}

void Backend::selectFailedTracks() {
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        track.insert(QStringLiteral("selected"),
                     track.value(QStringLiteral("status")).toString() == QStringLiteral("error"));
        m_tracks[i] = track;
    }
    emit tracksChanged();
}

void Backend::setTrackCustomUrl(int index, const QString &url) {
    const QString cleaned = url.trimmed();
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        if (track.value(QStringLiteral("index")).toInt() == index) {
            track.insert(QStringLiteral("customUrl"), cleaned);
            track.remove(QStringLiteral("preMatched"));
            m_tracks[i] = track;
            emit tracksChanged();
            return;
        }
    }
}

void Backend::downloadAll() {
    if (m_busy || m_tracks.isEmpty() || !m_ready || m_outputDir.trimmed().isEmpty())
        return;
    if (m_paused) {
        m_paused = false;
        emit pausedChanged();
    }
    QVariantList selectedTracks;
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        const bool isSelected = track.value(QStringLiteral("selected"), true).toBool();
        const bool hasPreMatched = !track.value(QStringLiteral("preMatched")).toMap().isEmpty()
                                   && track.value(QStringLiteral("customUrl")).toString().isEmpty();
        track.insert(QStringLiteral("status"), isSelected ? QStringLiteral("pending") : QStringLiteral("skipped"));
        if (!hasPreMatched) {
            track.insert(QStringLiteral("matchTitle"), QString());
            track.insert(QStringLiteral("matchChannel"), QString());
            track.insert(QStringLiteral("matchSource"), QString());
            track.insert(QStringLiteral("match320"), false);
            track.insert(QStringLiteral("confidence"), QString());
        }
        track.insert(QStringLiteral("file"), QString());
        track.insert(QStringLiteral("error"), QString());
        track.insert(QStringLiteral("progress"), 0);
        m_tracks[i] = track;
        if (isSelected)
            selectedTracks.append(track);
    }
    emit tracksChanged();
    if (selectedTracks.isEmpty())
        return;
    startDownloadBatch(selectedTracks, true);
}

void Backend::startDownloadBatch(const QVariantList &batchTracks, bool resetCounts) {
    const QString tracksFile = writeTracksFile(batchTracks);
    if (tracksFile.isEmpty()) {
        setStatus(QStringLiteral("error"), tr("Could not prepare the track list."));
        return;
    }
    QDir().mkpath(m_outputDir);
    if (resetCounts) {
        m_downloaded = m_failed = m_skipped = 0;
        m_jobTotal = static_cast<int>(batchTracks.size());
    }
    m_matchOnlyJob = false;
    emit countsChanged();
    setStatus(QStringLiteral("downloading"));
    QStringList args{QStringLiteral("download"),
                     QStringLiteral("--tracks"), tracksFile,
                     QStringLiteral("--out"), m_outputDir,
                     QStringLiteral("--format"), m_convertAudio ? m_format : QStringLiteral("original"),
                     QStringLiteral("--quality"), m_convertAudio ? m_quality : QStringLiteral("0"),
                     QStringLiteral("--template"), m_filenameTemplate,
                     QStringLiteral("--match-jobs"), QString::number(m_matchJobs),
                     QStringLiteral("--jobs"), QString::number(m_downloadJobs)};
    if (!m_embedArt)
        args += QStringLiteral("--no-art");
    if (!m_useSpotifyCover)
        args += QStringLiteral("--no-spotify-cover");
    if (m_forceOverwrite)
        args += QStringLiteral("--force");
    if (m_exportPlaylist)
        args += QStringLiteral("--m3u8");
    if (m_saveLyrics)
        args += QStringLiteral("--lyrics");
    if (m_embedLyrics)
        args += QStringLiteral("--embed-lyrics");
    if (m_preferJioSaavn)
        args += QStringLiteral("--prefer-jiosaavn");
    else
        args += QStringLiteral("--no-prefer-jiosaavn");
    if (m_sponsorBlock)
        args += QStringLiteral("--sponsorblock");
    if (m_coverSize > 0)
        args += {QStringLiteral("--cover-size"), QString::number(m_coverSize)};
    if (m_enrichMetadata)
        args += QStringLiteral("--musicbrainz");
    if (m_saveCoverFile)
        args += QStringLiteral("--save-cover");
    if (m_trimSilence)
        args += QStringLiteral("--trim-silence");
    if (m_normalizeAudio)
        args += QStringLiteral("--normalize");
    if (!m_rateLimit.isEmpty())
        args += {QStringLiteral("--limit-rate"), m_rateLimit};
    startWorker(Mode::Download, args);
}

void Backend::pauseDownload() {
    if (!m_busy || m_mode != Mode::Download || m_matchOnlyJob || m_process.state() == QProcess::NotRunning)
        return;
    m_paused = true;
    emit pausedChanged();
    m_cancelled = true;
    m_process.terminate();
    if (!m_process.waitForFinished(500)) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    finishJob();
    cleanupPartialFiles();
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        const QString st = track.value(QStringLiteral("status")).toString();
        if (st == QStringLiteral("downloading") || st == QStringLiteral("searching") || st == QStringLiteral("matched")) {
            track.insert(QStringLiteral("status"), QStringLiteral("pending"));
            track.insert(QStringLiteral("progress"), 0);
            m_tracks[i] = track;
        }
    }
    emit tracksChanged();
    savePendingResume(true);
    setStatus(QStringLiteral("paused"));
}

void Backend::resumeDownload() {
    if (m_busy || !m_paused || m_tracks.isEmpty() || !m_ready || m_outputDir.trimmed().isEmpty())
        return;
    m_paused = false;
    emit pausedChanged();
    QVariantList remainingTracks;
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        const QVariantMap track = m_tracks[i].toMap();
        const QString st = track.value(QStringLiteral("status")).toString();
        if (track.value(QStringLiteral("selected"), true).toBool()
            && st != QStringLiteral("done")
            && st != QStringLiteral("skipped")) {
            remainingTracks.append(track);
        }
    }
    if (remainingTracks.isEmpty()) {
        setStatus(QStringLiteral("done"));
        return;
    }
    startDownloadBatch(remainingTracks, false);
}

void Backend::matchOnly() {
    if (m_busy || m_tracks.isEmpty() || !m_ready)
        return;
    QVariantList selectedTracks;
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        const bool isSelected = track.value(QStringLiteral("selected"), true).toBool();
        track.insert(QStringLiteral("status"), QStringLiteral("pending"));
        track.remove(QStringLiteral("preMatched"));
        track.insert(QStringLiteral("matchTitle"), QString());
        track.insert(QStringLiteral("matchChannel"), QString());
        track.insert(QStringLiteral("matchSource"), QString());
        track.insert(QStringLiteral("match320"), false);
        track.insert(QStringLiteral("confidence"), QString());
        track.insert(QStringLiteral("file"), QString());
        track.insert(QStringLiteral("error"), QString());
        track.insert(QStringLiteral("progress"), 0);
        m_tracks[i] = track;
        if (isSelected)
            selectedTracks.append(track);
    }
    emit tracksChanged();
    if (selectedTracks.isEmpty())
        return;

    const QString tracksFile = writeTracksFile(selectedTracks);
    if (tracksFile.isEmpty()) {
        setStatus(QStringLiteral("error"), tr("Could not prepare the track list."));
        return;
    }
    m_downloaded = m_failed = m_skipped = 0;
    m_jobTotal = static_cast<int>(selectedTracks.size());
    m_matchOnlyJob = true;
    emit countsChanged();
    setStatus(QStringLiteral("matching"));
    QStringList args{QStringLiteral("download"),
                     QStringLiteral("--tracks"), tracksFile,
                     QStringLiteral("--out"), m_outputDir,
                     QStringLiteral("--match-jobs"), QString::number(m_matchJobs),
                     QStringLiteral("--match-only")};
    if (m_preferJioSaavn)
        args += QStringLiteral("--prefer-jiosaavn");
    else
        args += QStringLiteral("--no-prefer-jiosaavn");
    startWorker(Mode::Download, args);
}

void Backend::retryFailed() {
    if (m_busy || m_tracks.isEmpty() || !m_ready || m_outputDir.trimmed().isEmpty())
        return;
    QVariantList failedTracks;
    for (qsizetype i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        if (track.value(QStringLiteral("status")).toString() != QStringLiteral("error"))
            continue;
        track.insert(QStringLiteral("status"), QStringLiteral("pending"));
        track.insert(QStringLiteral("error"), QString());
        track.insert(QStringLiteral("progress"), 0);
        m_tracks[i] = track;
        failedTracks.append(track);
    }
    if (failedTracks.isEmpty())
        return;
    emit tracksChanged();

    const QString tracksFile = writeTracksFile(failedTracks);
    if (tracksFile.isEmpty()) {
        setStatus(QStringLiteral("error"), tr("Could not prepare the track list."));
        return;
    }
    m_downloaded = m_failed = m_skipped = 0;
    m_jobTotal = static_cast<int>(failedTracks.size());
    m_matchOnlyJob = false;
    emit countsChanged();
    setStatus(QStringLiteral("downloading"));
    QStringList args{QStringLiteral("download"),
                     QStringLiteral("--tracks"), tracksFile,
                     QStringLiteral("--out"), m_outputDir,
                     QStringLiteral("--format"), m_convertAudio ? m_format : QStringLiteral("original"),
                     QStringLiteral("--quality"), m_convertAudio ? m_quality : QStringLiteral("0"),
                     QStringLiteral("--template"), m_filenameTemplate,
                     QStringLiteral("--match-jobs"), QString::number(m_matchJobs),
                     QStringLiteral("--jobs"), QString::number(m_downloadJobs)};
    if (!m_embedArt)
        args += QStringLiteral("--no-art");
    if (!m_useSpotifyCover)
        args += QStringLiteral("--no-spotify-cover");
    if (m_forceOverwrite)
        args += QStringLiteral("--force");
    if (m_exportPlaylist)
        args += QStringLiteral("--m3u8");
    if (m_saveLyrics)
        args += QStringLiteral("--lyrics");
    if (m_embedLyrics)
        args += QStringLiteral("--embed-lyrics");
    if (m_preferJioSaavn)
        args += QStringLiteral("--prefer-jiosaavn");
    else
        args += QStringLiteral("--no-prefer-jiosaavn");
    if (m_sponsorBlock)
        args += QStringLiteral("--sponsorblock");
    if (m_coverSize > 0)
        args += {QStringLiteral("--cover-size"), QString::number(m_coverSize)};
    if (m_enrichMetadata)
        args += QStringLiteral("--musicbrainz");
    if (m_saveCoverFile)
        args += QStringLiteral("--save-cover");
    if (m_trimSilence)
        args += QStringLiteral("--trim-silence");
    if (m_normalizeAudio)
        args += QStringLiteral("--normalize");
    if (!m_rateLimit.isEmpty())
        args += {QStringLiteral("--limit-rate"), m_rateLimit};
    startWorker(Mode::Download, args);
}

void Backend::cancel() {
    if (m_process.state() == QProcess::NotRunning)
        return;
    const Mode mode = m_mode;
    m_cancelled = true;
    m_process.terminate();
    if (!m_process.waitForFinished(500)) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    finishJob();
    if (mode == Mode::Download)
        cleanupPartialFiles();
    setStatus(QStringLiteral("cancelled"), tr("Cancelled."));
}

void Backend::stopPreview() {
    if (m_previewProcess.state() != QProcess::NotRunning) {
        m_previewProcess.terminate();
        if (!m_previewProcess.waitForFinished(300)) {
            m_previewProcess.kill();
            m_previewProcess.waitForFinished(500);
        }
    }
    if (!m_previewingUri.isEmpty()) {
        m_previewingUri.clear();
        emit previewChanged();
    }
}

void Backend::togglePreview(const QString &uri, const QString &previewUrl) {
    if (uri.isEmpty() || previewUrl.isEmpty())
        return;
    const bool wasSame = (m_previewingUri == uri);
    stopPreview();
    if (wasSame)
        return;
    const QString ffplay = QStandardPaths::findExecutable(QStringLiteral("ffplay"));
    const QString mpv = ffplay.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("mpv")) : QString{};
    if (ffplay.isEmpty() && mpv.isEmpty()) {
        setStatus(QStringLiteral("error"), tr("Install ffmpeg or mpv to play audio previews."));
        return;
    }
    m_previewingUri = uri;
    emit previewChanged();
    if (!ffplay.isEmpty()) {
        m_previewProcess.start(ffplay, {
            QStringLiteral("-nodisp"),
            QStringLiteral("-autoexit"),
            QStringLiteral("-loglevel"), QStringLiteral("quiet"),
            previewUrl,
        });
    } else {
        m_previewProcess.start(mpv, {
            QStringLiteral("--no-video"),
            QStringLiteral("--really-quiet"),
            previewUrl,
        });
    }
}

void Backend::clearCandidates() {
    if (m_candidateProcess.state() != QProcess::NotRunning) {
        m_candidateProcess.terminate();
        if (!m_candidateProcess.waitForFinished(300)) {
            m_candidateProcess.kill();
            m_candidateProcess.waitForFinished(500);
        }
    }
    if (!m_candidateMatches.isEmpty() || m_loadingCandidates) {
        m_candidateMatches.clear();
        m_loadingCandidates = false;
        emit candidatesChanged();
    }
}

void Backend::fetchCandidates(int trackIndex) {
    QVariantMap foundTrack;
    for (const auto &entry : m_tracks) {
        const auto map = entry.toMap();
        if (map.value(QStringLiteral("index")).toInt() == trackIndex) {
            foundTrack = map;
            break;
        }
    }
    if (foundTrack.isEmpty() || m_python.isEmpty())
        return;
    const QString script = workerPath();
    if (script.isEmpty())
        return;
    clearCandidates();
    m_loadingCandidates = true;
    emit candidatesChanged();

    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    if (!m_ytDlp.isEmpty() && m_ytDlp != QStringLiteral("yt-dlp"))
        env.insert(QStringLiteral("TRACKDROP_YTDLP"), m_ytDlp);
    if (!m_cookiesSource.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_COOKIES"), m_cookiesSource);
    if (!m_proxyUrl.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_PROXY"), m_proxyUrl);
    if (!m_pipedUrl.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_PIPED_URL"), m_pipedUrl);
    if (!m_deezerArl.isEmpty())
        env.insert(QStringLiteral("TRACKDROP_DEEZER_ARL"), m_deezerArl);
    m_candidateProcess.setProcessEnvironment(env);
    QStringList args{
        script,
        QStringLiteral("candidates"),
        QStringLiteral("--title"), foundTrack.value(QStringLiteral("title")).toString(),
        QStringLiteral("--artist"), foundTrack.value(QStringLiteral("artist")).toString(),
        QStringLiteral("--duration-ms"), QString::number(foundTrack.value(QStringLiteral("duration_ms")).toInt()),
    };
    if (m_preferJioSaavn)
        args << QStringLiteral("--prefer-jiosaavn");
    else
        args << QStringLiteral("--no-prefer-jiosaavn");
    m_candidateProcess.start(m_python, args);
}

void Backend::clear() {
    clearCandidates();
    stopPreview();
    if (m_busy)
        cancel();
    if (m_paused) {
        m_paused = false;
        emit pausedChanged();
    }
    savePendingResume(false);
    m_playlistUrl.clear();
    m_playlistTitle.clear();
    m_playlistSubtitle.clear();
    m_playlistCover.clear();
    m_playlistType.clear();
    m_playlistWarning.clear();
    m_linkType.clear();
    m_tracks.clear();
    m_downloaded = m_failed = m_skipped = 0;
    m_progress = 0;
    emit playlistUrlChanged();
    emit linkTypeChanged();
    emit playlistChanged();
    emit tracksChanged();
    emit countsChanged();
    emit progressChanged();
    setStatus(QStringLiteral("idle"));
}

void Backend::finishJob() {
    m_fetchTimer.stop();
    stopSleepInhibit();
    m_mode = Mode::None;
    m_busy = false;
    emit busyChanged();
    delete m_locker;
    m_locker = nullptr;
    delete m_tmp;
    m_tmp = nullptr;
}

void Backend::appendLog(const QString &line) const {
    if (QCoreApplication::applicationName() != QStringLiteral("trackdrop"))
        return;
    const QString stateDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                             + QStringLiteral("/trackdrop");
    QDir().mkpath(stateDir);
    const QString logPath = stateDir + QStringLiteral("/trackdrop.log");
    QFileInfo info(logPath);
    if (info.exists() && info.size() > 512 * 1024) {
        const QString backup = logPath + QStringLiteral(".1");
        QFile::remove(backup);
        QFile::rename(logPath, backup);
    }
    QFile f(logPath);
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        const QString ts = QDateTime::currentDateTime().toString(Qt::ISODate);
        f.write((ts + QLatin1Char(' ') + line + QLatin1Char('\n')).toUtf8());
    }
}

void Backend::startSleepInhibit() {
    if (QCoreApplication::applicationName() != QStringLiteral("trackdrop"))
        return;
#ifdef Q_OS_WIN
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
#elif defined(Q_OS_LINUX)
    const QString inhibit = QStandardPaths::findExecutable(QStringLiteral("systemd-inhibit"));
    if (inhibit.isEmpty())
        return;
    stopSleepInhibit();
    m_inhibitProcess = new QProcess(this);
    m_inhibitProcess->start(inhibit, {
        QStringLiteral("--what=sleep"),
        QStringLiteral("--who=TrackDrop"),
        QStringLiteral("--why=Downloading audio"),
        QStringLiteral("--mode=block"),
        QStringLiteral("sleep"),
        QStringLiteral("86400"),
    });
#endif
}

void Backend::stopSleepInhibit() {
#ifdef Q_OS_WIN
    if (QCoreApplication::applicationName() == QStringLiteral("trackdrop"))
        SetThreadExecutionState(ES_CONTINUOUS);
#endif
    if (!m_inhibitProcess)
        return;
    if (m_inhibitProcess->state() != QProcess::NotRunning) {
        m_inhibitProcess->terminate();
        if (!m_inhibitProcess->waitForFinished(300)) {
            m_inhibitProcess->kill();
            m_inhibitProcess->waitForFinished(300);
        }
    }
    delete m_inhibitProcess;
    m_inhibitProcess = nullptr;
}

void Backend::copyDiagnostics() {
    QStringList lines;
    lines << QStringLiteral("TrackDrop %1 Diagnostics").arg(appVersion());
    lines << QStringLiteral("OS: %1 | Qt: %2").arg(QSysInfo::prettyProductName(), QString::fromLatin1(qVersion()));
    lines << QStringLiteral("Format: %1 | Quality: %2 | Source: %3")
                 .arg(m_format, m_quality, m_preferJioSaavn ? QStringLiteral("JioSaavn") : QStringLiteral("YouTube Music"));
    for (const auto &dep : m_dependencies) {
        const QVariantMap m = dep.toMap();
        lines << QStringLiteral("Dep %1: %2").arg(
            m.value(QStringLiteral("name")).toString(),
            m.value(QStringLiteral("installed")).toBool() ? QStringLiteral("installed") : QStringLiteral("missing"));
    }
    const QString logPath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                            + QStringLiteral("/trackdrop/trackdrop.log");
    QFile f(logPath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QStringList logLines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        const qsizetype start = std::max<qsizetype>(0, logLines.size() - 120);
        lines << QStringLiteral("--- Recent log (%1) ---").arg(logPath);
        for (qsizetype i = start; i < logLines.size(); ++i)
            lines << logLines[i];
    }
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(lines.join(QLatin1Char('\n')));
    if (!m_installingDeps) {
        m_installStatus = tr("Diagnostics copied to clipboard.");
        emit installingDepsChanged();
    }
}

void Backend::copyBookmarklet() {
    const QString js = QStringLiteral(
        "javascript:(async()=>{"
        "const root=document.querySelector('[data-testid=\"playlist-tracklist\"]')||document;"
        "const rows=[...root.querySelectorAll('[data-testid=\"tracklist-row\"]')];"
        "if(rows.length&&location.hostname.includes('spotify.com')){"
        "let sc=rows[0].parentElement;"
        "while(sc&&sc!==document.body&&!(sc.scrollHeight>sc.clientHeight+40&&/(auto|scroll)/.test(getComputedStyle(sc).overflowY)))sc=sc.parentElement;"
        "if(!sc)sc=document.scrollingElement;"
        "const badge=document.createElement('div');"
        "badge.style.cssText='position:fixed;bottom:20px;right:20px;z-index:999999;background:#1db954;color:#000;padding:10px 16px;border-radius:8px;font:600 14px sans-serif;box-shadow:0 4px 16px rgba(0,0,0,.4)';"
        "document.body.appendChild(badge);"
        "const seen=new Map();"
        "const grab=()=>{for(const r of root.querySelectorAll('[data-testid=\"tracklist-row\"]')){"
        "if(r.closest('[data-testid=\"recommended-track-list\"]'))continue;"
        "const link=r.querySelector('a[href*=\"/track/\"]');"
        "const t=(r.querySelector('a[href*=\"/track/\"] div')||link)?.textContent?.trim();"
        "if(!t)continue;"
        "const arts=[...r.querySelectorAll('a[href*=\"/artist/\"]')].map(a=>a.textContent.trim()).filter(Boolean).join(', ');"
        "const d=r.querySelector('[data-testid=\"duration\"],[aria-colindex=\"5\"]')?.textContent?.trim()||'';"
        "const p=d.split(':').map(Number);"
        "const ms=p.length===2?(p[0]*60+p[1])*1000:(p.length===3?(p[0]*3600+p[1]*60+p[2])*1000:0);"
        "const k=link?.getAttribute('href')||(t+'|'+arts);"
        "if(!seen.has(k))seen.set(k,{title:t,artist:arts,duration_ms:ms});}};"
        "sc.scrollTop=0;await new Promise(r=>setTimeout(r,300));"
        "const step=Math.max(350,Math.floor((sc.clientHeight||600)*0.7));"
        "let idle=0,prev=0;"
        "while(idle<8){grab();badge.textContent='TrackDrop: '+seen.size+' tracks...';if(seen.size===prev&&sc.scrollTop+sc.clientHeight>=sc.scrollHeight-20)idle++;else if(seen.size===prev)idle++;else{prev=seen.size;idle=0;}if(sc.scrollTop+sc.clientHeight>=sc.scrollHeight-10&&idle>=3)break;sc.scrollTop+=step;await new Promise(r=>setTimeout(r,450));}"
        "grab();badge.remove();"
        "const title=(document.querySelector('h1')?.textContent||document.title||'Spotify Playlist').trim();"
        "const blob=new Blob([JSON.stringify({title,subtitle:'Imported from browser',tracks:[...seen.values()]},null,2)],{type:'application/json'});"
        "const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download=title.replace(/[^a-z0-9._-]+/gi,'_')+'.json';a.click();"
        "}else{location.href='trackdrop://'+encodeURIComponent(location.href);}})()");
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(js);
    setStatus(QStringLiteral("done"), tr("Copied browser bookmarklet to the clipboard."));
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
    if (QCoreApplication::applicationName() == QStringLiteral("trackdrop")) {
        const QString type = object.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("error")) {
            const QString msg = QStringLiteral("[trackdrop] error: ") + object.value(QStringLiteral("error")).toString();
            appendLog(msg);
            fprintf(stderr, "%s\n", qPrintable(msg));
            fflush(stderr);
        } else if (m_mode == Mode::Search && object.contains(QStringLiteral("results"))) {
            const QString msg = QStringLiteral("[trackdrop] search -> %1 results").arg(object.value(QStringLiteral("results")).toArray().size());
            appendLog(msg);
            fprintf(stderr, "%s\n", qPrintable(msg));
            fflush(stderr);
        } else if (m_mode == Mode::Fetch && object.contains(QStringLiteral("tracks"))) {
            const QString msg = QStringLiteral("[trackdrop] fetch -> %1 (%2 tracks)")
                                    .arg(object.value(QStringLiteral("title")).toString())
                                    .arg(object.value(QStringLiteral("tracks")).toArray().size());
            appendLog(msg);
            fprintf(stderr, "%s\n", qPrintable(msg));
            fflush(stderr);
        } else if (type == QStringLiteral("track")) {
            const QString st = object.value(QStringLiteral("status")).toString();
            if (st != QStringLiteral("searching")) {
                const QJsonObject m = object.value(QStringLiteral("match")).toObject();
                const QString src = m.value(QStringLiteral("source")).toString();
                const QString mt = m.value(QStringLiteral("title")).toString();
                const QString err = object.value(QStringLiteral("error")).toString();
                const QString msg = QStringLiteral("[trackdrop] #%1 %2%3%4%5")
                                        .arg(object.value(QStringLiteral("index")).toInt())
                                        .arg(st,
                                             src.isEmpty() ? QString() : QStringLiteral(" [") + src + QLatin1Char(']'),
                                             mt.isEmpty() ? QString() : QLatin1Char(' ') + mt,
                                             err.isEmpty() ? QString() : QStringLiteral(" -> ") + err);
                appendLog(msg);
                fprintf(stderr, "%s\n", qPrintable(msg));
                fflush(stderr);
            }
        } else if (type == QStringLiteral("done")) {
            const QString msg = QStringLiteral("[trackdrop] done: %1 saved, %2 skipped, %3 failed")
                                    .arg(object.value(QStringLiteral("done")).toInt())
                                    .arg(object.value(QStringLiteral("skipped")).toInt())
                                    .arg(object.value(QStringLiteral("error")).toInt());
            appendLog(msg);
            fprintf(stderr, "%s\n", qPrintable(msg));
            fflush(stderr);
        }
    }
    if (m_mode == Mode::Fetch)
        handleFetchLine(object);
    else if (m_mode == Mode::Search)
        handleSearchLine(object);
    else if (m_mode == Mode::Download)
        handleDownloadLine(object);
}

void Backend::clearSearchResults() {
    if (!m_searchResults.isEmpty()) {
        m_searchResults.clear();
        emit searchResultsChanged();
    }
}

void Backend::handleSearchLine(const QJsonObject &object) {
    if (object.value(QStringLiteral("type")).toString() == QStringLiteral("error")) {
        setStatus(QStringLiteral("error"), object.value(QStringLiteral("error")).toString());
        return;
    }
    m_searchResults.clear();
    const auto arr = object.value(QStringLiteral("results")).toArray();
    for (const auto &val : arr) {
        QVariantMap item = val.toObject().toVariantMap();
        const int ms = item.value(QStringLiteral("duration_ms")).toInt();
        item.insert(QStringLiteral("durationText"), ms > 0 ? formatDuration(ms) : QString{});
        m_searchResults.append(item);
    }
    emit searchResultsChanged();
    if (m_searchResults.isEmpty()) {
        setStatus(QStringLiteral("empty"));
        return;
    }
    setStatus(QString());
    emit searchResultsReady();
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
    m_playlistType = object.value(QStringLiteral("type")).toString();
    m_playlistWarning = object.value(QStringLiteral("warning")).toString();
    if (!m_playlistType.isEmpty() && m_linkType != m_playlistType) {
        m_linkType = m_playlistType;
        emit linkTypeChanged();
    }
    emit playlistChanged();

    const QString itemUrl = object.value(QStringLiteral("url")).toString().trimmed();
    if (!entries.isEmpty() && (!itemUrl.isEmpty() || !m_playlistUrl.isEmpty())) {
        addRecentHistory(QVariantMap{
            {QStringLiteral("url"), itemUrl.isEmpty() ? m_playlistUrl : itemUrl},
            {QStringLiteral("title"), m_playlistTitle.isEmpty() ? QStringLiteral("Track list") : m_playlistTitle},
            {QStringLiteral("subtitle"), m_playlistSubtitle},
            {QStringLiteral("cover"), m_playlistCover},
            {QStringLiteral("type"), m_playlistType},
            {QStringLiteral("trackCount"), entries.size()},
        });
    }

    m_tracks.clear();
    for (const QJsonValue &value : entries) {
        const QJsonObject track = value.toObject();
        const int durationMs = track.value(QStringLiteral("duration_ms")).toInt();
        m_tracks.append(QVariantMap{
            {QStringLiteral("index"), track.value(QStringLiteral("index")).toInt()},
            {QStringLiteral("disc"), track.value(QStringLiteral("disc")).toInt(1)},
            {QStringLiteral("title"), track.value(QStringLiteral("title")).toString()},
            {QStringLiteral("artist"), track.value(QStringLiteral("artist")).toString()},
            {QStringLiteral("album"), track.value(QStringLiteral("album")).toString()},
            {QStringLiteral("album_artist"), track.value(QStringLiteral("album_artist")).toString()},
            {QStringLiteral("date"), track.value(QStringLiteral("date")).toString()},
            {QStringLiteral("isrc"), track.value(QStringLiteral("isrc")).toString()},
            {QStringLiteral("is_podcast"), track.value(QStringLiteral("is_podcast")).toBool()},
            {QStringLiteral("cover"), track.value(QStringLiteral("cover")).toString()},
            {QStringLiteral("genre"), track.value(QStringLiteral("genre")).toString()},
            {QStringLiteral("preview"), track.value(QStringLiteral("preview")).toString()},
            {QStringLiteral("duration"), formatDuration(durationMs)},
            {QStringLiteral("duration_ms"), durationMs},
            {QStringLiteral("status"), QStringLiteral("pending")},
            {QStringLiteral("matchTitle"), QString()},
            {QStringLiteral("matchChannel"), QString()},
            {QStringLiteral("matchSource"), QString()},
            {QStringLiteral("match320"), false},
            {QStringLiteral("confidence"), QString()},
            {QStringLiteral("file"), QString()},
            {QStringLiteral("error"), QString()},
            {QStringLiteral("customUrl"), QString()},
            {QStringLiteral("directUrl"), track.value(QStringLiteral("directUrl")).toString()},
            {QStringLiteral("selected"), true},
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

int Backend::lowConfidenceCount() const {
    int count = 0;
    for (const QVariant &item : m_tracks) {
        if (item.toMap().value(QStringLiteral("confidence")).toString() == QStringLiteral("low"))
            ++count;
    }
    return count;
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
            track.insert(QStringLiteral("preMatched"), match.toVariantMap());
            track.insert(QStringLiteral("matchTitle"), match.value(QStringLiteral("title")).toString());
            track.insert(QStringLiteral("matchChannel"), match.value(QStringLiteral("channel")).toString());
            track.insert(QStringLiteral("matchSource"), match.value(QStringLiteral("source")).toString());
            track.insert(QStringLiteral("match320"), match.value(QStringLiteral("jiosaavn_320")).toBool());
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
            if (status == QStringLiteral("done") || (m_matchOnlyJob && status == QStringLiteral("matched")))
                ++m_downloaded;
            else if (status == QStringLiteral("skipped")) ++m_skipped;
            else if (status == QStringLiteral("error")) ++m_failed;
            if (status == QStringLiteral("done") || status == QStringLiteral("skipped")
                || status == QStringLiteral("error") || (m_matchOnlyJob && status == QStringLiteral("matched"))) {
                emit countsChanged();
                const int total = std::max(1, m_jobTotal > 0 ? m_jobTotal : static_cast<int>(m_tracks.size()));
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
        setStatus(m_matchOnlyJob
                      ? (m_failed > 0 ? QStringLiteral("matched_with_errors") : QStringLiteral("matched"))
                      : (m_failed > 0 ? QStringLiteral("done_with_errors") : QStringLiteral("done")));
        if (!m_matchOnlyJob)
            savePendingResume(false);
        notifyFinished();
        if (!m_matchOnlyJob && m_openWhenDone && (m_downloaded > 0 || m_skipped > 0)
            && QCoreApplication::applicationName() == QStringLiteral("trackdrop")) {
            openOutputFolder();
        }
        if (m_finishInBackground) {
            setFinishInBackground(false);
            QCoreApplication::quit();
        }
    }
}

void Backend::onProcessFinished(int exitCode, QProcess::ExitStatus status) {
    if (!m_cancelled) {
        onProcessOutput();
        const QString trailing = m_lineBuffer.trimmed();
        m_lineBuffer.clear();
        if (!trailing.isEmpty())
            handleLine(trailing);
    }
    const bool cancelled = m_cancelled;
    const Mode mode = m_mode;
    finishJob();
    if (cancelled || m_statusCode == QStringLiteral("error")
        || m_statusCode == QStringLiteral("done")
        || m_statusCode == QStringLiteral("done_with_errors")
        || m_statusCode == QStringLiteral("matched")
        || m_statusCode == QStringLiteral("matched_with_errors")
        || m_statusCode == QStringLiteral("fetched")
        || m_statusCode == QStringLiteral("empty"))
        return;

    const QString stderrText = m_processStderr.trimmed();
    if (exitCode != 0 || status != QProcess::NormalExit) {
        const QString detail = stderrText.section('\n', -2).trimmed();
        if (QCoreApplication::applicationName() == QStringLiteral("trackdrop")) {
            fprintf(stderr, "[trackdrop] helper exited (code=%d): %s\n", exitCode, qPrintable(detail));
            fflush(stderr);
        }
        setStatus(QStringLiteral("error"), detail.isEmpty()
                  ? tr("The helper exited unexpectedly.") : detail);
        return;
    }
    if (mode == Mode::Fetch) {
        setStatus(QStringLiteral("error"), tr("No playlist data was returned."));
    } else if (mode == Mode::Download) {
        m_progress = 100;
        emit progressChanged();
        setStatus(m_matchOnlyJob
                      ? (m_failed > 0 ? QStringLiteral("matched_with_errors") : QStringLiteral("matched"))
                      : (m_failed > 0 ? QStringLiteral("done_with_errors") : QStringLiteral("done")));
    }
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
    if (m_outputDir.trimmed().isEmpty())
        return;
    QDir().mkpath(m_outputDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_outputDir));
}

void Backend::setAutoCheckUpdates(bool enabled) {
    if (m_autoCheckUpdates == enabled)
        return;
    m_autoCheckUpdates = enabled;
    saveSettings();
    emit autoCheckUpdatesChanged();
}

QString Backend::parseLatestVersionFromGithubJson(const QByteArray &json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    auto cleanVer = [](QString v) {
        v = v.trimmed();
        if (v.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
            v = v.mid(1);
        return v;
    };
    if (doc.isObject()) {
        const QString tag = cleanVer(doc.object().value(QStringLiteral("tag_name")).toString());
        if (!QVersionNumber::fromString(tag).isNull())
            return tag;
        return {};
    }
    if (doc.isArray()) {
        QVersionNumber bestNum;
        QString bestStr;
        for (const QJsonValue &val : doc.array()) {
            const QString tag = cleanVer(val.toObject().value(QStringLiteral("name")).toString());
            const QVersionNumber num = QVersionNumber::fromString(tag);
            if (!num.isNull() && (bestNum.isNull() || QVersionNumber::compare(num, bestNum) > 0)) {
                bestNum = num;
                bestStr = tag;
            }
        }
        return bestStr;
    }
    return {};
}

bool Backend::isNewerVersion(const QString &candidate, const QString &current) {
    auto parse = [](QString s) {
        s = s.trimmed();
        if (s.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
            s = s.mid(1);
        return QVersionNumber::fromString(s);
    };
    const QVersionNumber candNum = parse(candidate);
    const QVersionNumber curNum = parse(current);
    if (candNum.isNull() || curNum.isNull())
        return false;
    return QVersionNumber::compare(candNum, curNum) > 0;
}

void Backend::checkForUpdates(bool automatic) {
    if (m_checkingUpdate || m_updatingApp)
        return;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (automatic && m_lastUpdateCheck > 0 && (now - m_lastUpdateCheck) < 86400)
        return;

    m_checkingUpdate = true;
    if (!automatic)
        m_updateStatus = tr("Checking for updates…");
    emit updateStateChanged();

    auto *nam = new QNetworkAccessManager(this);
    auto finishWith = [this, nam, automatic, now](const QString &latest, const QString &errorMsg) {
        nam->deleteLater();
        m_checkingUpdate = false;
        if (!errorMsg.isEmpty()) {
            if (!automatic)
                m_updateStatus = errorMsg;
            emit updateStateChanged();
            return;
        }
        m_lastUpdateCheck = now;
        saveSettings();
        m_latestVersion = latest;
        m_updateAvailable = isNewerVersion(latest, appVersion());
        if (m_updateAvailable) {
            m_updateStatus = tr("Update available: v%1").arg(latest);
        } else if (!automatic) {
            m_updateStatus = tr("You're on the latest version (v%1).").arg(appVersion());
        }
        emit updateStateChanged();
    };

    auto fetchUrl = [this, nam](const QUrl &url) {
        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("TrackDrop/%1").arg(appVersion()));
        req.setRawHeader("Accept", "application/vnd.github+json");
        req.setTransferTimeout(6000);
        return nam->get(req);
    };

    QNetworkReply *reply = fetchUrl(QUrl(QStringLiteral("https://api.github.com/repos/gskumar-lab/track-drop/releases/latest")));
    connect(reply, &QNetworkReply::finished, this, [this, reply, fetchUrl, finishWith]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (err == QNetworkReply::NoError) {
            const QString ver = parseLatestVersionFromGithubJson(body);
            if (!ver.isEmpty()) {
                finishWith(ver, {});
                return;
            }
        }
        if (status == 404 || err == QNetworkReply::NoError) {
            QNetworkReply *tagReply = fetchUrl(QUrl(QStringLiteral("https://api.github.com/repos/gskumar-lab/track-drop/tags?per_page=10")));
            connect(tagReply, &QNetworkReply::finished, this, [tagReply, finishWith]() {
                const QByteArray tagBody = tagReply->readAll();
                const auto tagErr = tagReply->error();
                const QString tagErrStr = tagReply->errorString();
                tagReply->deleteLater();
                if (tagErr != QNetworkReply::NoError) {
                    finishWith({}, tr("Could not check for updates: %1").arg(tagErrStr));
                    return;
                }
                const QString ver = parseLatestVersionFromGithubJson(tagBody);
                if (ver.isEmpty()) {
                    finishWith({}, tr("Could not parse release version."));
                    return;
                }
                finishWith(ver, {});
            });
            return;
        }
        finishWith({}, tr("Could not check for updates: %1").arg(errStr));
    });
}

void Backend::applyUpdate() {
    if (m_busy || m_updatingApp || m_checkingUpdate)
        return;
#ifdef Q_OS_WIN
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/gskumar-lab/track-drop/releases/latest")));
    m_updateStatus = tr("Opened the GitHub releases page to download the latest Windows build.");
    emit updateStateChanged();
    return;
#else
    const QString repoDir = QStringLiteral(TRACKDROP_SOURCE_DIR);
    if (repoDir.isEmpty() || !QDir(repoDir + QStringLiteral("/.git")).exists()) {
        m_updateStatus = tr("Source repository not found. Update by running ./bin/install from your clone.");
        emit updateStateChanged();
        return;
    }

    m_updatingApp = true;
    m_updateInstalled = false;
    m_updateStatus = tr("Pulling latest changes and rebuilding…");
    emit updateStateChanged();

    delete m_updateProcess;
    m_updateProcess = new QProcess(this);
    m_updateProcess->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_updateProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, repoDir](int exitCode, QProcess::ExitStatus status) {
        const QString out = QString::fromUtf8(m_updateProcess->readAllStandardOutput()).trimmed();
        m_updatingApp = false;
        if (status == QProcess::NormalExit && exitCode == 0) {
            m_updateInstalled = true;
            m_updateAvailable = false;
            const QString targetVer = m_latestVersion.isEmpty() ? appVersion() : m_latestVersion;
            m_updateStatus = tr("Updated to v%1. Restart TrackDrop to apply.").arg(targetVer);
        } else if (exitCode == 2 || out.contains(QStringLiteral("TRACKDROP_DIRTY_REPO"))) {
            m_updateStatus = tr("Local changes detected in %1. Commit or stash them before updating.").arg(repoDir);
        } else {
            const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const QString tail = lines.isEmpty() ? tr("Update failed.") : lines.last();
            m_updateStatus = tr("Update failed: %1").arg(tail);
        }
        emit updateStateChanged();
    });

    const QString script = QStringLiteral(
        "set -e\n"
        "repo=\"$1\"\n"
        "if [ -n \"$(git -C \"$repo\" status --porcelain)\" ]; then\n"
        "  echo TRACKDROP_DIRTY_REPO\n"
        "  exit 2\n"
        "fi\n"
        "git -C \"$repo\" fetch --tags origin\n"
        "git -C \"$repo\" pull --ff-only origin master\n"
        "\"$repo/bin/install\"\n");
    m_updateProcess->start(QStringLiteral("bash"), {QStringLiteral("-c"), script, QStringLiteral("trackdrop-update"), repoDir});
#endif
}

void Backend::restartApp() {
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {});
    QCoreApplication::quit();
}

QString Backend::extensionFolderPath() const {
    const QString appLocal = QCoreApplication::applicationDirPath() + QStringLiteral("/extension");
    if (QDir(appLocal).exists() && QFileInfo::exists(appLocal + QStringLiteral("/manifest.json")))
        return appLocal;
    const QString installed = QStandardPaths::locate(
        QStandardPaths::GenericDataLocation, QStringLiteral("trackdrop/extension"), QStandardPaths::LocateDirectory);
    if (!installed.isEmpty() && QFileInfo::exists(installed + QStringLiteral("/manifest.json")))
        return installed;
    const QString srcExt = QStringLiteral(TRACKDROP_SOURCE_DIR) + QStringLiteral("/extension");
    if (QDir(srcExt).exists() && QFileInfo::exists(srcExt + QStringLiteral("/manifest.json")))
        return srcExt;
    return {};
}

void Backend::openExtensionFolder() {
    const QString path = extensionFolderPath();
    if (path.isEmpty()) {
        setStatus(QStringLiteral("error"), tr("Browser extension folder was not found."));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Backend::copyText(const QString &text) {
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(text);
}

quint16 Backend::startImportServer(quint16 preferredPort) {
    if (m_importServer && m_importServer->isListening())
        return m_importServer->serverPort();
    if (!m_importServer) {
        m_importServer = new QTcpServer(this);
        connect(m_importServer, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *sock = m_importServer->nextPendingConnection()) {
                auto *buf = new QByteArray();
                connect(sock, &QTcpSocket::readyRead, this, [this, sock, buf]() {
                    buf->append(sock->readAll());
                    const int hdrEnd = buf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0)
                        return;
                    const QByteArray hdrs = buf->left(hdrEnd);
                    int contentLen = 0;
                    for (const QByteArray &line : hdrs.split('\n')) {
                        const int colon = line.indexOf(':');
                        if (colon > 0 && line.left(colon).trimmed().compare("content-length", Qt::CaseInsensitive) == 0)
                            contentLen = line.mid(colon + 1).trimmed().toInt();
                    }
                    if (buf->size() < hdrEnd + 4 + contentLen)
                        return;
                    const QByteArray req = *buf;
                    buf->clear();
                    handleImportRequest(sock, req);
                });
                connect(sock, &QTcpSocket::disconnected, sock, [sock, buf]() {
                    delete buf;
                    sock->deleteLater();
                });
            }
        });
    }
    if (preferredPort == 0) {
        return m_importServer->listen(QHostAddress::LocalHost, 0) ? m_importServer->serverPort() : 0;
    }
    for (quint16 p = preferredPort; p < preferredPort + 9; ++p) {
        if (m_importServer->listen(QHostAddress::LocalHost, p))
            return m_importServer->serverPort();
    }
    return 0;
}

void Backend::handleImportRequest(QTcpSocket *socket, const QByteArray &raw) {
    auto sendResp = [socket](int code, const QByteArray &statusText, const QByteArray &body) {
        QByteArray out;
        out += "HTTP/1.1 " + QByteArray::number(code) + " " + statusText + "\r\n";
        out += "Access-Control-Allow-Origin: *\r\n";
        out += "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
        out += "Access-Control-Allow-Headers: Content-Type\r\n";
        out += "Content-Type: application/json; charset=utf-8\r\n";
        out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
        out += "Connection: close\r\n\r\n";
        out += body;
        socket->write(out);
        socket->disconnectFromHost();
    };

    const int hdrEnd = raw.indexOf("\r\n\r\n");
    const QByteArray firstLine = raw.left(raw.indexOf('\n')).trimmed();
    const QList<QByteArray> parts = firstLine.split(' ');
    const QByteArray method = parts.value(0).toUpper();
    const QByteArray path = parts.value(1);

    if (method == "OPTIONS") {
        sendResp(204, "No Content", {});
        return;
    }
    if (method == "GET" && path == "/ping") {
        const QJsonObject obj{
            {QStringLiteral("app"), QStringLiteral("trackdrop")},
            {QStringLiteral("version"), appVersion()},
        };
        sendResp(200, "OK", QJsonDocument(obj).toJson(QJsonDocument::Compact));
        return;
    }
    if (method == "POST" && path == "/import") {
        if (m_busy) {
            sendResp(409, "Conflict", R"({"error":"TrackDrop is busy with an active job."})");
            return;
        }
        const QByteArray body = hdrEnd >= 0 ? raw.mid(hdrEnd + 4) : QByteArray{};
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            sendResp(400, "Bad Request", R"({"error":"Invalid JSON payload."})");
            return;
        }
        QJsonObject obj = doc.object();
        const QJsonArray rawTracks = obj.value(QStringLiteral("tracks")).toArray();
        if (rawTracks.isEmpty()) {
            sendResp(400, "Bad Request", R"({"error":"No tracks found in import payload."})");
            return;
        }
        QJsonArray normalized;
        for (int i = 0; i < rawTracks.size(); ++i) {
            QJsonObject t = rawTracks[i].toObject();
            if (!t.contains(QStringLiteral("index")))
                t.insert(QStringLiteral("index"), i + 1);
            if (!t.contains(QStringLiteral("disc")))
                t.insert(QStringLiteral("disc"), 1);
            normalized.append(t);
        }
        obj.insert(QStringLiteral("tracks"), normalized);
        if (obj.value(QStringLiteral("type")).toString().isEmpty())
            obj.insert(QStringLiteral("type"), QStringLiteral("playlist"));

        const QString url = obj.value(QStringLiteral("url")).toString().trimmed();
        if (!url.isEmpty() && m_playlistUrl != url) {
            m_playlistUrl = url;
            emit playlistUrlChanged();
        }
        m_downloaded = m_failed = m_skipped = 0;
        m_progress = 100;
        emit countsChanged();
        emit progressChanged();
        handleFetchLine(obj);
        emit importReceived();

        const QJsonObject okResp{
            {QStringLiteral("ok"), true},
            {QStringLiteral("count"), normalized.size()},
        };
        sendResp(200, "OK", QJsonDocument(okResp).toJson(QJsonDocument::Compact));
        return;
    }
    sendResp(404, "Not Found", R"({"error":"Not found"})");
}
