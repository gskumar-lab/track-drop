#pragma once

#include <QDir>
#include <QEventLoopLocker>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class FilePicker;
class QNetworkReply;
class QTcpServer;
class QTcpSocket;
class QTemporaryDir;

// Owns the app's state and runs the Python worker off the GUI thread.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString playlistUrl READ playlistUrl WRITE setPlaylistUrl NOTIFY playlistUrlChanged)
    Q_PROPERTY(QString outputDir READ outputDir WRITE setOutputDir NOTIFY outputDirChanged)
    Q_PROPERTY(QString format READ format WRITE setFormat NOTIFY formatChanged)
    Q_PROPERTY(bool convertAudio READ convertAudio WRITE setConvertAudio NOTIFY convertAudioChanged)
    Q_PROPERTY(QString quality READ quality WRITE setQuality NOTIFY qualityChanged)
    Q_PROPERTY(QString filenameTemplate READ filenameTemplate WRITE setFilenameTemplate NOTIFY filenameTemplateChanged)
    Q_PROPERTY(QString rateLimit READ rateLimit WRITE setRateLimit NOTIFY rateLimitChanged)
    Q_PROPERTY(QString cookiesSource READ cookiesSource WRITE setCookiesSource NOTIFY cookiesSourceChanged)
    Q_PROPERTY(QString proxyUrl READ proxyUrl WRITE setProxyUrl NOTIFY proxyUrlChanged)
    Q_PROPERTY(QString pipedUrl READ pipedUrl WRITE setPipedUrl NOTIFY pipedUrlChanged)
    Q_PROPERTY(bool exportPlaylist READ exportPlaylist WRITE setExportPlaylist NOTIFY exportPlaylistChanged)
    Q_PROPERTY(bool saveLyrics READ saveLyrics WRITE setSaveLyrics NOTIFY saveLyricsChanged)
    Q_PROPERTY(bool embedLyrics READ embedLyrics WRITE setEmbedLyrics NOTIFY embedLyricsChanged)
    Q_PROPERTY(bool sponsorBlock READ sponsorBlock WRITE setSponsorBlock NOTIFY sponsorBlockChanged)
    Q_PROPERTY(bool saveCoverFile READ saveCoverFile WRITE setSaveCoverFile NOTIFY saveCoverFileChanged)
    Q_PROPERTY(bool trimSilence READ trimSilence WRITE setTrimSilence NOTIFY trimSilenceChanged)
    Q_PROPERTY(bool normalizeAudio READ normalizeAudio WRITE setNormalizeAudio NOTIFY normalizeAudioChanged)
    Q_PROPERTY(bool openWhenDone READ openWhenDone WRITE setOpenWhenDone NOTIFY openWhenDoneChanged)
    Q_PROPERTY(bool preferJioSaavn READ preferJioSaavn WRITE setPreferJioSaavn NOTIFY preferJioSaavnChanged)
    Q_PROPERTY(int coverSize READ coverSize WRITE setCoverSize NOTIFY coverSizeChanged)
    Q_PROPERTY(bool enrichMetadata READ enrichMetadata WRITE setEnrichMetadata NOTIFY enrichMetadataChanged)
    Q_PROPERTY(double zoomFactor READ zoomFactor WRITE setZoomFactor NOTIFY zoomFactorChanged)
    Q_PROPERTY(QString spotifyClientId READ spotifyClientId WRITE setSpotifyClientId NOTIFY spotifyCredentialsChanged)
    Q_PROPERTY(QString spotifyClientSecret READ spotifyClientSecret WRITE setSpotifyClientSecret NOTIFY spotifyCredentialsChanged)
    Q_PROPERTY(QString deezerArl READ deezerArl WRITE setDeezerArl NOTIFY deezerArlChanged)
    Q_PROPERTY(int matchJobs READ matchJobs WRITE setMatchJobs NOTIFY matchJobsChanged)
    Q_PROPERTY(int downloadJobs READ downloadJobs WRITE setDownloadJobs NOTIFY downloadJobsChanged)
    Q_PROPERTY(bool embedArt READ embedArt WRITE setEmbedArt NOTIFY embedArtChanged)
    Q_PROPERTY(bool useSpotifyCover READ useSpotifyCover WRITE setUseSpotifyCover NOTIFY useSpotifyCoverChanged)
    Q_PROPERTY(bool forceOverwrite READ forceOverwrite WRITE setForceOverwrite NOTIFY forceOverwriteChanged)
    Q_PROPERTY(QString linkType READ linkType NOTIFY linkTypeChanged)
    Q_PROPERTY(QString playlistTitle READ playlistTitle NOTIFY playlistChanged)
    Q_PROPERTY(QString playlistSubtitle READ playlistSubtitle NOTIFY playlistChanged)
    Q_PROPERTY(QString playlistCover READ playlistCover NOTIFY playlistChanged)
    Q_PROPERTY(QString playlistWarning READ playlistWarning NOTIFY playlistChanged)
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    Q_PROPERTY(QString statusCode READ statusCode NOTIFY statusChanged)
    Q_PROPERTY(QString statusDetail READ statusDetail NOTIFY statusChanged)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool finishInBackground READ finishInBackground WRITE setFinishInBackground NOTIFY finishInBackgroundChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(QString toolError READ toolError NOTIFY readyChanged)
    Q_PROPERTY(QVariantList dependencies READ dependencies NOTIFY readyChanged)
    Q_PROPERTY(bool installingDeps READ installingDeps NOTIFY installingDepsChanged)
    Q_PROPERTY(QString installStatus READ installStatus NOTIFY installingDepsChanged)
    Q_PROPERTY(int installProgress READ installProgress NOTIFY installingDepsChanged)
    Q_PROPERTY(int downloadedCount READ downloadedCount NOTIFY countsChanged)
    Q_PROPERTY(int failedCount READ failedCount NOTIFY countsChanged)
    Q_PROPERTY(int skippedCount READ skippedCount NOTIFY countsChanged)
    Q_PROPERTY(int lowConfidenceCount READ lowConfidenceCount NOTIFY tracksChanged)
    Q_PROPERTY(QString previewingUri READ previewingUri NOTIFY previewChanged)
    Q_PROPERTY(QVariantList candidateMatches READ candidateMatches NOTIFY candidatesChanged)
    Q_PROPERTY(bool loadingCandidates READ loadingCandidates NOTIFY candidatesChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchResultsChanged)
    Q_PROPERTY(QVariantList recentHistory READ recentHistory NOTIFY recentHistoryChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY updateStateChanged)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY updateStateChanged)
    Q_PROPERTY(bool checkingUpdate READ checkingUpdate NOTIFY updateStateChanged)
    Q_PROPERTY(bool updatingApp READ updatingApp NOTIFY updateStateChanged)
    Q_PROPERTY(bool updateInstalled READ updateInstalled NOTIFY updateStateChanged)
    Q_PROPERTY(QString updateStatus READ updateStatus NOTIFY updateStateChanged)
    Q_PROPERTY(bool autoCheckUpdates READ autoCheckUpdates WRITE setAutoCheckUpdates NOTIFY autoCheckUpdatesChanged)

public:
    explicit Backend(QString workerScript = {}, QObject *parent = nullptr);
    ~Backend() override;

    QString playlistUrl() const { return m_playlistUrl; }
    void setPlaylistUrl(const QString &url);
    QString outputDir() const { return m_outputDir; }
    void setOutputDir(const QString &dir);
    QString format() const { return m_format; }
    void setFormat(const QString &format);
    bool convertAudio() const { return m_convertAudio; }
    void setConvertAudio(bool enabled);
    QString quality() const { return m_quality; }
    void setQuality(const QString &quality);
    QString filenameTemplate() const { return m_filenameTemplate; }
    void setFilenameTemplate(const QString &tmpl);
    QString rateLimit() const { return m_rateLimit; }
    void setRateLimit(const QString &rate);
    QString cookiesSource() const { return m_cookiesSource; }
    void setCookiesSource(const QString &source);
    QString proxyUrl() const { return m_proxyUrl; }
    void setProxyUrl(const QString &url);
    QString pipedUrl() const { return m_pipedUrl; }
    void setPipedUrl(const QString &url);
    bool exportPlaylist() const { return m_exportPlaylist; }
    void setExportPlaylist(bool enabled);
    bool saveLyrics() const { return m_saveLyrics; }
    void setSaveLyrics(bool enabled);
    bool embedLyrics() const { return m_embedLyrics; }
    void setEmbedLyrics(bool enabled);
    bool sponsorBlock() const { return m_sponsorBlock; }
    void setSponsorBlock(bool enabled);
    bool saveCoverFile() const { return m_saveCoverFile; }
    void setSaveCoverFile(bool enabled);
    bool trimSilence() const { return m_trimSilence; }
    void setTrimSilence(bool enabled);
    bool normalizeAudio() const { return m_normalizeAudio; }
    void setNormalizeAudio(bool enabled);
    bool openWhenDone() const { return m_openWhenDone; }
    void setOpenWhenDone(bool enabled);
    bool preferJioSaavn() const { return m_preferJioSaavn; }
    void setPreferJioSaavn(bool enabled);
    int coverSize() const { return m_coverSize; }
    void setCoverSize(int size);
    bool enrichMetadata() const { return m_enrichMetadata; }
    void setEnrichMetadata(bool enabled);
    double zoomFactor() const { return m_zoomFactor; }
    void setZoomFactor(double factor);
    QString spotifyClientId() const { return m_spotifyClientId; }
    void setSpotifyClientId(const QString &id);
    QString spotifyClientSecret() const { return m_spotifyClientSecret; }
    void setSpotifyClientSecret(const QString &secret);
    QString deezerArl() const { return m_deezerArl; }
    void setDeezerArl(const QString &arl);
    int matchJobs() const { return m_matchJobs; }
    void setMatchJobs(int jobs);
    int downloadJobs() const { return m_downloadJobs; }
    void setDownloadJobs(int jobs);
    bool embedArt() const { return m_embedArt; }
    void setEmbedArt(bool enabled);
    bool useSpotifyCover() const { return m_useSpotifyCover; }
    void setUseSpotifyCover(bool enabled);
    bool forceOverwrite() const { return m_forceOverwrite; }
    void setForceOverwrite(bool enabled);
    QString linkType() const { return m_linkType; }
    QString playlistTitle() const { return m_playlistTitle; }
    QString playlistSubtitle() const { return m_playlistSubtitle; }
    QString playlistCover() const { return m_playlistCover; }
    QString playlistWarning() const { return m_playlistWarning; }
    QVariantList tracks() const { return m_tracks; }
    QString statusCode() const { return m_statusCode; }
    QString statusDetail() const { return m_statusDetail; }
    int progress() const { return m_progress; }
    bool busy() const { return m_busy; }
    bool paused() const { return m_paused; }
    bool finishInBackground() const { return m_finishInBackground; }
    void setFinishInBackground(bool enabled);
    bool ready() const { return m_ready; }
    QString toolError() const { return m_toolError; }
    QVariantList dependencies() const { return m_dependencies; }
    bool installingDeps() const { return m_installingDeps; }
    QString installStatus() const { return m_installStatus; }
    int installProgress() const { return m_installProgress; }
    int downloadedCount() const { return m_downloaded; }
    int failedCount() const { return m_failed; }
    int skippedCount() const { return m_skipped; }
    int lowConfidenceCount() const;
    QString previewingUri() const { return m_previewingUri; }
    QVariantList candidateMatches() const { return m_candidateMatches; }
    bool loadingCandidates() const { return m_loadingCandidates; }
    QString appVersion() const { return QStringLiteral(TRACKDROP_VERSION); }
    QString latestVersion() const { return m_latestVersion; }
    bool updateAvailable() const { return m_updateAvailable; }
    bool checkingUpdate() const { return m_checkingUpdate; }
    bool updatingApp() const { return m_updatingApp; }
    bool updateInstalled() const { return m_updateInstalled; }
    QString updateStatus() const { return m_updateStatus; }
    bool autoCheckUpdates() const { return m_autoCheckUpdates; }
    void setAutoCheckUpdates(bool enabled);

    static QString parseLatestVersionFromGithubJson(const QByteArray &json);
    static bool isNewerVersion(const QString &candidate, const QString &current);
    static QString findPythonExecutable();
    quint16 startImportServer(quint16 preferredPort = 38472);

    // Tests inject a fake yt-dlp and a fake picker instead of touching the desktop.
    void setYtDlp(const QString &path);
    void setFilePicker(FilePicker *picker);
    void setFetchTimeoutMs(int ms) { m_fetchTimeoutMs = ms; }
    // Seeds made-up tracks for offscreen visual checks (TRACKDROP_DEMO=1).
    void loadDemo();
    static QString extractWorkerScript(QString *error = nullptr);

    Q_INVOKABLE void fetchPlaylist();
    Q_INVOKABLE void downloadAll();
    Q_INVOKABLE void pauseDownload();
    Q_INVOKABLE void resumeDownload();
    Q_INVOKABLE void matchOnly();
    Q_INVOKABLE void togglePreview(const QString &uri, const QString &previewUrl);
    Q_INVOKABLE void stopPreview();
    Q_INVOKABLE void fetchCandidates(int trackIndex);
    Q_INVOKABLE void clearCandidates();
    Q_INVOKABLE void clearSearchResults();
    QVariantList searchResults() const { return m_searchResults; }
    QVariantList recentHistory() const { return m_recentHistory; }
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void removeHistoryItem(const QString &url);
    Q_INVOKABLE void retryFailed();
    Q_INVOKABLE void setTrackSelected(int index, bool selected);
    Q_INVOKABLE void selectAllTracks(bool selected);
    Q_INVOKABLE void selectRemainingTracks();
    Q_INVOKABLE void selectFailedTracks();
    Q_INVOKABLE void setTrackCustomUrl(int index, const QString &url);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void chooseOutputDir();
    Q_INVOKABLE void openOutputFolder();
    Q_INVOKABLE void checkTools();
    Q_INVOKABLE void installDependencies();
    Q_INVOKABLE void cancelInstallDependencies();
    Q_INVOKABLE void copyDiagnostics();
    Q_INVOKABLE void copyBookmarklet();
    Q_INVOKABLE QString extensionFolderPath() const;
    Q_INVOKABLE void openExtensionFolder();
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void checkForUpdates(bool automatic = false);
    Q_INVOKABLE void applyUpdate();
    Q_INVOKABLE void restartApp();

signals:
    void playlistUrlChanged();
    void outputDirChanged();
    void formatChanged();
    void convertAudioChanged();
    void qualityChanged();
    void filenameTemplateChanged();
    void rateLimitChanged();
    void cookiesSourceChanged();
    void proxyUrlChanged();
    void pipedUrlChanged();
    void exportPlaylistChanged();
    void saveLyricsChanged();
    void embedLyricsChanged();
    void sponsorBlockChanged();
    void saveCoverFileChanged();
    void trimSilenceChanged();
    void normalizeAudioChanged();
    void openWhenDoneChanged();
    void preferJioSaavnChanged();
    void coverSizeChanged();
    void enrichMetadataChanged();
    void zoomFactorChanged();
    void spotifyCredentialsChanged();
    void deezerArlChanged();
    void matchJobsChanged();
    void downloadJobsChanged();
    void updateStateChanged();
    void autoCheckUpdatesChanged();
    void importReceived();
    void embedArtChanged();
    void useSpotifyCoverChanged();
    void forceOverwriteChanged();
    void linkTypeChanged();
    void playlistChanged();
    void tracksChanged();
    void statusChanged();
    void progressChanged();
    void busyChanged();
    void pausedChanged();
    void finishInBackgroundChanged();
    void readyChanged();
    void installingDepsChanged();
    void countsChanged();
    void previewChanged();
    void candidatesChanged();
    void searchResultsChanged();
    void searchResultsReady();
    void recentHistoryChanged();

private slots:
    void onProcessOutput();
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);
    void onProcessError(QProcess::ProcessError error);
    void onDirectorySelected(const QString &path);
    void onPickerFailed(const QString &message);

private:
    enum class Mode { None, Fetch, Download, Search };

    void startWorker(Mode mode, const QStringList &args);
    void finishJob();
    void startDownloadBatch(const QVariantList &batchTracks, bool resetCounts);
    void handleLine(const QString &line);
    void handleFetchLine(const QJsonObject &object);
    void handleSearchLine(const QJsonObject &object);
    void handleDownloadLine(const QJsonObject &object);
    void handleImportRequest(QTcpSocket *socket, const QByteArray &raw);
    void updateTrack(const QJsonObject &object);
    void setStatus(const QString &code, const QString &detail = {});
    void loadSettings();
    void saveSettings() const;
    void addRecentHistory(const QVariantMap &entry);
    void cleanupPartialFiles() const;
    void savePendingResume(bool active) const;
    void loadPendingResume();
    void notifyFinished() const;
    void appendLog(const QString &line) const;
    void startSleepInhibit();
    void stopSleepInhibit();
    QString workerPath();
    QString writeTracksFile(const QVariantList &tracks);

    QString m_playlistUrl;
    QString m_outputDir = QDir::homePath() + "/Music/TrackDrop";
    QVariantList m_searchResults;
    QVariantList m_recentHistory;
    QString m_format = "m4a";
    bool m_convertAudio = false;
    QString m_quality = "0";
    QString m_filenameTemplate = "{index} - {artist} - {title}";
    QString m_rateLimit;
    QString m_cookiesSource;
    QString m_proxyUrl;
    QString m_pipedUrl;
    bool m_exportPlaylist = false;
    bool m_saveLyrics = false;
    bool m_embedLyrics = false;
    bool m_sponsorBlock = false;
    bool m_saveCoverFile = false;
    bool m_trimSilence = false;
    bool m_normalizeAudio = false;
    bool m_openWhenDone = false;
    bool m_preferJioSaavn = true;
    int m_coverSize = 0;
    bool m_enrichMetadata = false;
    double m_zoomFactor = 1.0;
    QString m_spotifyClientId;
    QString m_spotifyClientSecret;
    QString m_deezerArl;
    int m_matchJobs = 4;
    int m_downloadJobs = 4;
    bool m_embedArt = true;
    bool m_useSpotifyCover = true;
    bool m_forceOverwrite = false;
    QString m_linkType;
    QString m_playlistTitle;
    QString m_playlistSubtitle;
    QString m_playlistCover;
    QString m_playlistType;
    QString m_playlistWarning;
    QVariantList m_tracks;
    QString m_statusCode = "idle";
    QString m_statusDetail;
    int m_progress = 0;
    bool m_busy = false;
    bool m_paused = false;
    bool m_finishInBackground = false;
    bool m_ready = false;
    QString m_toolError;
    QVariantList m_dependencies;
    bool m_installingDeps = false;
    QString m_installStatus;
    int m_installProgress = -1;
    bool m_installCancelled = false;
    QNetworkReply *m_installReply = nullptr;
    QProcess *m_installProcess = nullptr;
#ifdef Q_OS_WIN
    void startWindowsDirectInstall(const QStringList &missingPkgs);
#endif
    int m_downloaded = 0, m_failed = 0, m_skipped = 0;
    int m_jobTotal = 0;
    bool m_matchOnlyJob = false;

    QString m_workerScript;
    QString m_ytDlp = "yt-dlp";
    QString m_python = "python3";
    FilePicker *m_picker = nullptr;
    QProcess m_process;
    QString m_previewingUri;
    QProcess m_previewProcess;
    QVariantList m_candidateMatches;
    bool m_loadingCandidates = false;
    QProcess m_candidateProcess;
    QTimer m_fetchTimer;
    int m_fetchTimeoutMs = 45000;
    Mode m_mode = Mode::None;
    bool m_cancelled = false;
    QString m_lineBuffer;
    QString m_processStderr;
    QProcess *m_inhibitProcess = nullptr;
    QEventLoopLocker *m_locker = nullptr;
    QTemporaryDir *m_tmp = nullptr;

    QString m_latestVersion;
    bool m_updateAvailable = false;
    bool m_checkingUpdate = false;
    bool m_updatingApp = false;
    bool m_updateInstalled = false;
    QString m_updateStatus;
    bool m_autoCheckUpdates = true;
    qint64 m_lastUpdateCheck = 0;
    QProcess *m_updateProcess = nullptr;
    QTcpServer *m_importServer = nullptr;
};
