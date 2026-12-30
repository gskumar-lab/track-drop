#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "filepicker.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

struct ProcessResult {
    int code;
    QString out;
    QString err;
};

ProcessResult run(const QString &program, const QStringList &args, int timeout = 15000) {
    QProcess process;
    process.start(program, args);
    if (!process.waitForStarted(timeout))
        return {-1, {}, "failed to start " + program};
    if (!process.waitForFinished(timeout))
        process.kill();
    return {process.exitCode(), QString::fromUtf8(process.readAllStandardOutput()),
            QString::fromUtf8(process.readAllStandardError())};
}

class FakePicker : public FilePicker {
    Q_OBJECT
public:
    void pickDirectory(const QString &currentPath) override { m_last = currentPath; }
    QString lastPath() const { return m_last; }

private:
    QString m_last;
};

} // namespace

class TrackDropTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        m_worker = QFileInfo(QFINDTESTDATA("../src/trackdrop_worker.py")).absoluteFilePath();
        m_fixtures = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath()
                     + QStringLiteral("/../tests/fixtures");
        m_binary = QDir(QCoreApplication::applicationDirPath()).filePath("trackdrop");
    }

    void workerParsesSpotifyEmbed() {
        const QString py = Backend::findPythonExecutable();
        const auto result = run(py, {m_worker, "fetch",
                                           "https://open.spotify.com/playlist/37i9dQZF1DXcBWIGoYBM5M?si=x",
                                           "--html", m_fixtures + "/embed.html"});
        QCOMPARE(result.code, 0);
        const QJsonObject data = QJsonDocument::fromJson(result.out.toUtf8()).object();
        QCOMPARE(data.value("title").toString(), QString("My Mix"));
        QCOMPARE(data.value("cover").toString(), QString("https://i.scdn.co/image/cover"));
        const QJsonArray tracks = data.value("tracks").toArray();
        QCOMPARE(tracks.size(), 2);
        QCOMPARE(tracks[0].toObject().value("artist").toString(), QString("Artist A & Artist B"));
        QCOMPARE(tracks[0].toObject().value("duration_ms").toInt(), 180000);

        QTemporaryDir dir;
        const QString trackHtml = dir.filePath("track.html");
        QVERIFY(write(trackHtml,
                      R"(<html><script id="__NEXT_DATA__" type="application/json">)"
                      R"({"props":{"pageProps":{"state":{"data":{"entity":{)"
                      R"("type":"track","title":"Solo Song","duration":215000,)"
                      R"("releaseDate":{"isoString":"2024-05-01T00:00:00Z"},)"
                      R"("artists":[{"name":"First Artist"},{"name":"Second Artist"}],)"
                      R"("visualIdentity":{"image":[{"url":"https://i.scdn.co/small","maxWidth":64},)"
                      R"({"url":"https://i.scdn.co/large","maxWidth":640}]}}}}}}})"
                      R"(</script></html>)"));
        const auto single = run(py, {m_worker, "fetch",
                                            "https://open.spotify.com/track/7aYW9bfmULF9q2hwe2HtpU",
                                            "--html", trackHtml});
        QCOMPARE(single.code, 0);
        const QJsonObject singleData = QJsonDocument::fromJson(single.out.toUtf8()).object();
        QCOMPARE(singleData.value("type").toString(), QString("track"));
        QCOMPARE(singleData.value("cover").toString(), QString("https://i.scdn.co/large"));
        const QJsonArray singleTracks = singleData.value("tracks").toArray();
        QCOMPARE(singleTracks.size(), 1);
        QCOMPARE(singleTracks[0].toObject().value("title").toString(), QString("Solo Song"));
        QCOMPARE(singleTracks[0].toObject().value("artist").toString(), QString("First Artist, Second Artist"));
        QCOMPARE(singleTracks[0].toObject().value("date").toString(), QString("2024-05-01"));
        QCOMPARE(singleTracks[0].toObject().value("duration_ms").toInt(), 215000);
    }

    void workerMatchingSelfTest() {
        const auto result = run(Backend::findPythonExecutable(), {m_worker, "selftest"});
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.contains("selftest ok"));
    }

    void backendLoadsTracksFromWorker() {
        QTemporaryDir dir;
        const QString script = dir.filePath("fake_worker.py");
        QVERIFY(QFile::copy(m_fixtures + "/fake_worker.py", script));
        Backend backend(script);
        backend.setPlaylistUrl("https://open.spotify.com/playlist/123");
        backend.fetchPlaylist();
        QTRY_COMPARE(backend.statusCode(), QString("fetched"));
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.playlistTitle(), QString("Fake Playlist"));
        QCOMPARE(backend.tracks().size(), 2);
        QCOMPARE(backend.progress(), 100);
        QVERIFY(!backend.busy());
        QCOMPARE(backend.tracks().first().toMap().value("duration").toString(), QString("3:00"));
        QCOMPARE(backend.tracks().first().toMap().value("duration_ms").toInt(), 180000);
    }

    void workerSkipsExistingFilesAndParsesIntlLinks() {
        const QString py = Backend::findPythonExecutable();
        const auto intl = run(py, {m_worker, "fetch",
                                          "https://open.spotify.com/intl-de/playlist/37i9dQZF1DXcBWIGoYBM5M",
                                          "--html", m_fixtures + "/embed.html"});
        QCOMPARE(intl.code, 0);
        QCOMPARE(QJsonDocument::fromJson(intl.out.toUtf8()).object().value("title").toString(), QString("My Mix"));

        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("tracks.json"),
                      R"({"title":"My Mix","type":"playlist","tracks":[{"index":1,"title":"Track A","artist":"Artist A","duration_ms":180000,"uri":"spotify:track:uriA"}]})"));
        QVERIFY(QDir(dir.path()).mkpath("My Mix"));
        QVERIFY(write(dir.filePath("My Mix/Artist A - Track A.m4a"), "audio"));

        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("TRACKDROP_YTDLP"), QStringLiteral("/nonexistent/yt-dlp"));
        process.setProcessEnvironment(env);
        process.start(py,
                      {m_worker, QStringLiteral("download"), QStringLiteral("--tracks"),
                       dir.filePath("tracks.json"), QStringLiteral("--out"), dir.path(),
                       QStringLiteral("--template"), QStringLiteral("{artist} - {title}"),
                       QStringLiteral("--m3u8"), QStringLiteral("--jobs"), QStringLiteral("2")});
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitCode(), 0);
        const QString out = QString::fromUtf8(process.readAllStandardOutput());
        QVERIFY2(out.contains(QStringLiteral("\"status\": \"skipped\"")), qPrintable(out));
        QVERIFY2(out.contains(QStringLiteral("Artist A - Track A.m4a")), qPrintable(out));
        QVERIFY2(out.contains(QStringLiteral("\"skipped\": 1")), qPrintable(out));
        QVERIFY(QFileInfo::exists(dir.filePath("My Mix/.trackdrop-index.json")));

        // Re-running with a different filename template still skips the track via URI index.
        QProcess process2;
        process2.setProcessEnvironment(env);
        process2.start(py,
                       {m_worker, QStringLiteral("download"), QStringLiteral("--tracks"),
                        dir.filePath("tracks.json"), QStringLiteral("--out"), dir.path(),
                        QStringLiteral("--template"), QStringLiteral("{title}"),
                        QStringLiteral("--jobs"), QStringLiteral("2")});
        QVERIFY(process2.waitForFinished(10000));
        QCOMPARE(process2.exitCode(), 0);
        const QString out2 = QString::fromUtf8(process2.readAllStandardOutput());
        QVERIFY2(out2.contains(QStringLiteral("\"status\": \"skipped\"")), qPrintable(out2));
        QVERIFY2(out2.contains(QStringLiteral("\"skipped\": 1")), qPrintable(out2));
        QFile m3u(dir.filePath("My Mix/My Mix.m3u8"));
        QVERIFY(m3u.open(QIODevice::ReadOnly));
        const QString m3uText = QString::fromUtf8(m3u.readAll());
        QVERIFY(m3uText.contains(QStringLiteral("#EXTM3U")));
        QVERIFY(m3uText.contains(QStringLiteral("Artist A - Track A.m4a")));
    }

    void backendPassesDurationMsAndResetsTracks() {
        QTemporaryDir dir;
        const QString worker = dir.filePath("inspect_worker.py");
        QVERIFY(write(worker,
                      "import json, sys\n"
                      "cmd = sys.argv[1]\n"
                      "if cmd == 'fetch':\n"
                      "    print(json.dumps({'title': 'P', 'subtitle': '', 'cover': '', 'tracks': [\n"
                      "        {'index': 1, 'title': 'A', 'artist': 'X', 'duration_ms': 123000},\n"
                      "        {'index': 2, 'title': 'B', 'artist': 'Y', 'duration_ms': 234000},\n"
                      "    ]}), flush=True)\n"
                      "elif cmd == 'download':\n"
                      "    tracks_path = sys.argv[sys.argv.index('--tracks') + 1]\n"
                      "    with open(tracks_path) as f:\n"
                      "        data = json.load(f)\n"
                      "    with open('" + dir.filePath("tracks_seen.json").toUtf8() + "', 'w') as f:\n"
                      "        json.dump(data, f)\n"
                      "    print(json.dumps({'type': 'track', 'index': 1, 'status': 'done', 'file': '/tmp/a.m4a'}), flush=True)\n"
                      "    print(json.dumps({'type': 'track', 'index': 1, 'status': 'check'}), flush=True)\n"
                      "    print(json.dumps({'type': 'done', 'done': 1, 'skipped': 0, 'error': 0}), flush=True)\n"));

        Backend backend(worker);
        backend.setOutputDir(dir.path());
        backend.setPlaylistUrl("https://open.spotify.com/playlist/123");
        backend.fetchPlaylist();
        QTRY_COMPARE(backend.statusCode(), QString("fetched"));
        QTRY_VERIFY(!backend.busy());

        backend.downloadAll();
        QTRY_COMPARE(backend.statusCode(), QString("done"));
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.progress(), 100);

        QFile seen(dir.filePath("tracks_seen.json"));
        QVERIFY(seen.open(QIODevice::ReadOnly));
        const QJsonObject seenObj = QJsonDocument::fromJson(seen.readAll()).object();
        QCOMPARE(seenObj.value("title").toString(), QString("P"));
        const QJsonArray sent = seenObj.value("tracks").toArray();
        QCOMPARE(sent.size(), 2);
        QCOMPARE(sent[0].toObject().value("duration_ms").toInt(), 123000);
        QCOMPARE(sent[0].toObject().value("status").toString(), QString("pending"));
        seen.close();

        // Running downloadAll a second time resets previous per-track status before sending tracks.
        QVERIFY(QFile::remove(dir.filePath("tracks_seen.json")));
        backend.downloadAll();
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.statusCode(), QString("done"));
        QFile seenAgain(dir.filePath("tracks_seen.json"));
        QVERIFY(seenAgain.open(QIODevice::ReadOnly));
        const QJsonArray sentAgain = QJsonDocument::fromJson(seenAgain.readAll()).object().value("tracks").toArray();
        QCOMPARE(sentAgain[0].toObject().value("status").toString(), QString("pending"));
        seenAgain.close();

        // Unselecting track 2 and setting a custom URL on track 1 only sends track 1 with customUrl.
        backend.setTrackSelected(2, false);
        backend.setTrackCustomUrl(1, "https://www.youtube.com/watch?v=custom123");
        QVERIFY(QFile::remove(dir.filePath("tracks_seen.json")));
        backend.downloadAll();
        QTRY_COMPARE(backend.statusCode(), QString("done"));
        QTRY_VERIFY(!backend.busy());
        QFile seenFiltered(dir.filePath("tracks_seen.json"));
        QVERIFY(seenFiltered.open(QIODevice::ReadOnly));
        const QJsonArray sentFiltered = QJsonDocument::fromJson(seenFiltered.readAll()).object().value("tracks").toArray();
        QCOMPARE(sentFiltered.size(), 1);
        QCOMPARE(sentFiltered[0].toObject().value("customUrl").toString(), QString("https://www.youtube.com/watch?v=custom123"));
        seenFiltered.close();
    }

    void backendDownloadsAndReportsProgress() {
        QTemporaryDir dir;
        const QString script = dir.filePath("fake_worker.py");
        QVERIFY(QFile::copy(m_fixtures + "/fake_worker.py", script));
        Backend backend(script);
        backend.setOutputDir(dir.path());
        QVERIFY(!backend.convertAudio());
        backend.setConvertAudio(true);
        backend.setFormat("mp3");
        backend.setQuality("320K");
        backend.setMatchJobs(6);
        backend.setDownloadJobs(2);
        backend.setEmbedArt(false);
        backend.setUseSpotifyCover(false);
        backend.setForceOverwrite(true);
        backend.setSaveLyrics(true);
        backend.setEmbedLyrics(true);
        backend.setPreferJioSaavn(true);
        backend.setSponsorBlock(true);
        backend.setSaveCoverFile(true);
        backend.setTrimSilence(true);
        backend.setOpenWhenDone(true);
        QVERIFY(backend.openWhenDone());
        backend.setCookiesSource("firefox");
        QCOMPARE(backend.cookiesSource(), QString("firefox"));
        backend.setProxyUrl("socks5://127.0.0.1:1080");
        QCOMPARE(backend.proxyUrl(), QString("socks5://127.0.0.1:1080"));
        backend.setRateLimit("2M");
        backend.setPlaylistUrl("https://open.spotify.com/playlist/123");
        QCOMPARE(backend.linkType(), QString("playlist"));
        backend.fetchPlaylist();
        QTRY_COMPARE(backend.statusCode(), QString("fetched"));
        QTRY_VERIFY(!backend.busy());

        backend.downloadAll();
        QTRY_COMPARE(backend.statusCode(), QString("done"));
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.downloadedCount(), 2);
        QCOMPARE(backend.progress(), 100);
        QCOMPARE(backend.tracks().first().toMap().value("status").toString(), QString("done"));
        QCOMPARE(backend.tracks().first().toMap().value("matchTitle").toString(), QString("First Song"));
        backend.selectFailedTracks();
        QVERIFY(!backend.tracks().first().toMap().value("selected").toBool());
        backend.selectAllTracks(true);
        QFile argsFile(dir.path() + "/args.txt");
        QVERIFY2(argsFile.open(QIODevice::ReadOnly), qPrintable(argsFile.errorString() + " in " + dir.path()));
        const QString args = QString::fromUtf8(argsFile.readAll());
        QVERIFY2(args.contains("--format mp3"), qPrintable(args));
        QVERIFY(args.contains("--quality 320K"));
        QVERIFY(args.contains("--save-cover"));
        QVERIFY(args.contains("--trim-silence"));
        QVERIFY(args.contains("--embed-lyrics"));
        QVERIFY(args.contains("--prefer-jiosaavn"));
        backend.setDeezerArl("test_arl");
        QCOMPARE(backend.deezerArl(), QString("test_arl"));

        backend.matchOnly();
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.statusCode(), QString("matched"));
        QFile argsFile2(dir.path() + "/args.txt");
        QVERIFY(argsFile2.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(argsFile2.readAll()).contains("--match-only"));
        QVERIFY(args.contains("--match-jobs 6"));
        QVERIFY(args.contains("--jobs 2"));
        QVERIFY(args.contains("--no-art"));
        QVERIFY(args.contains("--no-spotify-cover"));
        QVERIFY(args.contains("--force"));
        QVERIFY(args.contains("--lyrics"));
        QVERIFY(args.contains("--sponsorblock"));
        QVERIFY(args.contains("--limit-rate 2M"));
        QVERIFY(args.contains("--out " + dir.path()));
    }

    void backendCancelsRunningJob() {
        QTemporaryDir dir;
        const QString script = dir.filePath("fake_worker.py");
        QVERIFY(QFile::copy(m_fixtures + "/fake_worker.py", script));
        // The fake worker only sleeps when invoked with --slow; pass it through
        // a dedicated wrapper that adds the flag.
        const QString slow = dir.filePath("slow_worker.py");
        QVERIFY(write(slow, "#!/usr/bin/env python3\nimport sys, subprocess\n"
                            "sys.exit(subprocess.call([sys.executable, r'" + script.toUtf8() + "', *sys.argv[1:], '--slow']))\n"));
        Backend slowBackend(slow);
        slowBackend.setPlaylistUrl("https://open.spotify.com/playlist/123");
        slowBackend.fetchPlaylist();
        QTRY_COMPARE(slowBackend.statusCode(), QString("fetched"));
        QTRY_VERIFY(!slowBackend.busy());
        slowBackend.setOutputDir(dir.path());
        QVERIFY(write(dir.filePath("01 - Song.m4a.part"), "partial"));
        slowBackend.downloadAll();
        QTRY_VERIFY(slowBackend.busy());
        slowBackend.cancel();
        QVERIFY(!slowBackend.busy());
        QCOMPARE(slowBackend.statusCode(), QString("cancelled"));
        QVERIFY(!QFileInfo::exists(dir.filePath("01 - Song.m4a.part")));

        const QString hang = dir.filePath("hang_worker.py");
        QVERIFY(write(hang, "import time\ntime.sleep(30)\n"));
        Backend timeoutBackend(hang);
        timeoutBackend.setFetchTimeoutMs(150);
        timeoutBackend.setPlaylistUrl("https://open.spotify.com/playlist/123");
        timeoutBackend.fetchPlaylist();
        QTRY_COMPARE(timeoutBackend.statusCode(), QString("error"));
        QVERIFY(!timeoutBackend.busy());
        QVERIFY(timeoutBackend.statusDetail().contains("Timed out"));
    }

    void backendUsesFolderPicker() {
        QTemporaryDir dir;
        FakePicker picker;
        Backend backend;
        backend.setFilePicker(&picker);
        backend.chooseOutputDir();
        QCOMPARE(picker.lastPath(), backend.outputDir());
        emit picker.directorySelected(dir.path());
        QCOMPARE(backend.outputDir(), dir.path());
    }

    void backendChecksForTools() {
        Backend backend;
        QCOMPARE(backend.dependencies().size(), 4);
        backend.setYtDlp("/nonexistent/yt-dlp");
        QVERIFY(!backend.ready());
        QVERIFY(backend.toolError().contains("yt-dlp"));
        bool foundMissing = false;
        for (const QVariant &v : backend.dependencies()) {
            const QVariantMap dep = v.toMap();
            if (dep.value("name").toString() == "yt-dlp")
                foundMissing = !dep.value("installed").toBool();
        }
        QVERIFY(foundMissing);
        backend.setYtDlp("yt-dlp");
        backend.checkTools();
        QVERIFY(backend.ready());
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

#ifdef Q_OS_LINUX
    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }
#endif

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", "{\"Save\": \"Guardar\", \"Open\": \"Abrir\"}"));
        QVERIFY(write(dir.path() + "/pt-BR.json", "{\"Save\": \"Salvar\"}"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", "{\"Save\": \"Gem\"}"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json",
                      "{\"%n clips\": {\"one\": \"%n clip\", \"other\": \"%n clips\"}, "
                      "\"%n files\": {\"one\": \"%n file\", \"other\": \"%n files\"}}"));
        QVERIFY(write(dir.path() + "/ru.json",
                      "{\"%n clips\": {\"one\": \"%n клип\", \"few\": \"%n клипа\", "
                      "\"many\": \"%n клипов\", \"other\": \"%n клипа\"}}"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend;

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *status = item(window->contentItem(), "statusLabel");
        QVERIFY(status);
        QCOMPARE(status->property("text").toString(), QString("Search or paste a link"));

        auto *button = item(window->contentItem(), "downloadButton");
        QVERIFY(button);
        QCOMPARE(button->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        QTest::keyClick(window, Qt::Key_F1);
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        auto *field = item(window->contentItem(), "urlField");
        QVERIFY(field);
        QVERIFY(field->property("activeFocus").toBool());
        field->setProperty("text", "https://open.spotify.com/playlist/abc");
        QCOMPARE(backend.playlistUrl(), QString("https://open.spotify.com/playlist/abc"));
        QCOMPARE(backend.linkType(), QString("playlist"));

        field->setProperty("text", "https://open.spotify.com/track/xyz");
        QCOMPARE(backend.linkType(), QString("track"));

        field->setProperty("text", "https://music.youtube.com/playlist?list=PL123");
        QCOMPARE(backend.linkType(), QString("playlist"));

        field->setProperty("text", "https://youtu.be/dQw4w9WgXcQ");
        QCOMPARE(backend.linkType(), QString("track"));

        field->setProperty("text", "https://soundcloud.com/artist/sets/chill-mix");
        QCOMPARE(backend.linkType(), QString("playlist"));

        field->setProperty("text", "https://soundcloud.com/artist/some-track");
        QCOMPARE(backend.linkType(), QString("track"));

        field->setProperty("text", "https://artist.bandcamp.com/album/demo");
        QCOMPARE(backend.linkType(), QString("album"));

        field->setProperty("text", "https://artist.bandcamp.com/track/song");
        QCOMPARE(backend.linkType(), QString("track"));

        field->setProperty("text", "https://music.apple.com/us/album/demo/12345");
        QCOMPARE(backend.linkType(), QString("album"));

        field->setProperty("text", "https://music.apple.com/us/album/demo/12345?i=67890");
        QCOMPARE(backend.linkType(), QString("track"));

        field->setProperty("text", "https://music.apple.com/us/playlist/mix/pl.abc");
        QCOMPARE(backend.linkType(), QString("playlist"));

        field->setProperty("text", "https://open.spotify.com/episode/123abc");
        QCOMPARE(backend.linkType(), QString("podcast"));
        field->setProperty("text", "https://podcasts.apple.com/us/podcast/demo/id123456");
        QCOMPARE(backend.linkType(), QString("podcast"));
        field->setProperty("text", "https://anchor.fm/s/1082563c8/podcast/rss");
        QCOMPARE(backend.linkType(), QString("podcast"));

        field->setProperty("text", "https://www.jiosaavn.com/song/pathikichu/KiwfdyV2e3A");
        QCOMPARE(backend.linkType(), QString("track"));
        field->setProperty("text", "https://www.jiosaavn.com/album/vidaamuyarchi/abc123");
        QCOMPARE(backend.linkType(), QString("album"));
        field->setProperty("text", "https://www.jiosaavn.com/featured/top-hits/xyz789");
        QCOMPARE(backend.linkType(), QString("playlist"));

        field->setProperty("text", "https://www.deezer.com/track/3135556");
        QCOMPARE(backend.linkType(), QString("track"));
        field->setProperty("text", "https://www.deezer.com/en/album/302127");
        QCOMPARE(backend.linkType(), QString("album"));
        field->setProperty("text", "https://www.deezer.com/playlist/908622995");
        QCOMPARE(backend.linkType(), QString("playlist"));
        field->setProperty("text", "Vaaranam Aayiram");
        QCOMPARE(backend.linkType(), QString("search"));

        QCOMPARE(backend.previewingUri(), QString(""));
        backend.togglePreview(QString(), QString());
        backend.stopPreview();
        QCOMPARE(backend.previewingUri(), QString(""));

        QCOMPARE(backend.candidateMatches().size(), 0);
        backend.clearCandidates();
        QVERIFY(!backend.loadingCandidates());

        auto *settingsPopup = window->findChild<QObject *>("settingsPopup");
        QVERIFY(settingsPopup);
        QTest::keyClick(window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_VERIFY(settingsPopup->property("opened").toBool());
        auto *matchJobsBox = settingsPopup->findChild<QObject *>("matchJobsBox");
        auto *downloadJobsBox = settingsPopup->findChild<QObject *>("downloadJobsBox");
        auto *coverSwitch = settingsPopup->findChild<QObject *>("coverSwitch");
        QVERIFY(matchJobsBox && downloadJobsBox && coverSwitch);
        matchJobsBox->setProperty("value", 3);
        downloadJobsBox->setProperty("value", 2);
        QCOMPARE(backend.matchJobs(), 3);
        QCOMPARE(backend.downloadJobs(), 2);
        backend.setUseSpotifyCover(false);
        QCOMPARE(coverSwitch->property("checked").toBool(), false);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!settingsPopup->property("visible").toBool());

        // Zoom in/out with Ctrl+=, Ctrl++, Ctrl+-, Ctrl+0, and keypad +/-.
        QCOMPARE(window->property("zoomFactor").toReal(), 1.0);
        QTest::keyClick(window, Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(window->property("zoomFactor").toReal(), 1.1);
        QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier | Qt::KeypadModifier);
        QCOMPARE(window->property("zoomFactor").toReal(), 1.2);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(window->property("zoomFactor").toReal(), 1.1);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier | Qt::KeypadModifier);
        QCOMPARE(window->property("zoomFactor").toReal(), 1.0);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(window->property("zoomFactor").toReal(), 0.9);
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(window->property("zoomFactor").toReal(), 1.0);

        backend.clear();
        QCOMPARE(field->property("text").toString(), QString(""));
        QCOMPARE(backend.linkType(), QString(""));

        auto *dirField = item(window->contentItem(), "dirField");
        QVERIFY(dirField);
        dirField->setProperty("text", dir.path() + "/one");
        QCOMPARE(backend.outputDir(), dir.path() + "/one");
        backend.setOutputDir(dir.path() + "/two");
        QCOMPARE(dirField->property("text").toString(), dir.path() + "/two");

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void cliDoctorAndHelp() {
        const auto help = run(m_binary, {QStringLiteral("--help")});
        QCOMPARE(help.code, 0);
        QVERIFY(help.out.contains(QStringLiteral("Usage:")));
        const auto doctor = run(m_binary, {QStringLiteral("doctor")});
        QCOMPARE(doctor.code, 0);
        QVERIFY(doctor.out.contains(QStringLiteral("OK       python3")));
        const auto unknown = run(m_binary, {QStringLiteral("not-a-command")});
        QCOMPARE(unknown.code, 1);
        QVERIFY(unknown.err.contains(QStringLiteral("unknown command")));
    }

    void updateVersionParsing() {
        QCOMPARE(Backend::parseLatestVersionFromGithubJson(R"({"tag_name":"v0.15.0"})"),
                 QStringLiteral("0.15.0"));
        QCOMPARE(Backend::parseLatestVersionFromGithubJson(R"([{"name":"v0.13.0"},{"name":"v0.15.1"},{"name":"v0.14.0"}])"),
                 QStringLiteral("0.15.1"));
        QVERIFY(Backend::isNewerVersion(QStringLiteral("0.15.0"), QStringLiteral("0.14.0")));
        QVERIFY(!Backend::isNewerVersion(QStringLiteral("0.14.0"), QStringLiteral("0.14.0")));
        QVERIFY(!Backend::isNewerVersion(QStringLiteral("0.13.9"), QStringLiteral("0.14.0")));
    }

    void importServerPingAndPost() {
        Backend backend;
        const quint16 port = backend.startImportServer(0);
        QVERIFY(port > 0);

        QTcpSocket pingSock;
        pingSock.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(pingSock.waitForConnected(2000));
        pingSock.write("GET /ping HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
        QTRY_VERIFY(pingSock.bytesAvailable() > 0);
        const QByteArray pingResp = pingSock.readAll();
        QVERIFY(pingResp.contains("200 OK"));
        QVERIFY(pingResp.contains("\"app\":\"trackdrop\""));

        const QByteArray payload = R"({"title":"Browser Mix","tracks":[{"title":"Song A","artist":"Artist A","duration_ms":180000}]})";
        QTcpSocket postSock;
        postSock.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(postSock.waitForConnected(2000));
        postSock.write("POST /import HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nContent-Length: "
                       + QByteArray::number(payload.size()) + "\r\n\r\n" + payload);
        QTRY_COMPARE(backend.tracks().size(), 1);
        QCOMPARE(backend.playlistTitle(), QStringLiteral("Browser Mix"));
        QTRY_VERIFY(postSock.bytesAvailable() > 0);
        QVERIFY(postSock.readAll().contains("\"ok\":true"));
    }

private:
    QString m_worker;
    QString m_fixtures;
    QString m_binary;
};

QTEST_MAIN(TrackDropTests)
#include "trackdrop_tests.moc"
