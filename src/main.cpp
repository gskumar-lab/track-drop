// TrackDrop — turn a Spotify playlist into tagged local audio files.

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {
int runProcess(const QString &program, const QStringList &arguments) {
    QProcess process;
    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(program, arguments);
    if (!process.waitForStarted(5000))
        return 1;
    process.waitForFinished(-1);
    return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : 1;
}

void printHelp() {
    printf("TrackDrop %s — save songs, albums, and playlists from Spotify, Apple Music, Deezer, JioSaavn, YouTube, SoundCloud, and Bandcamp\n\n"
           "Usage:\n"
           "  trackdrop                          Open the app window\n"
           "  trackdrop <url>                    Open the window with a link loaded\n"
           "  trackdrop doctor                   Check python3, yt-dlp and ffmpeg\n"
           "  trackdrop fetch <url>              Print track metadata as JSON lines\n"
           "  trackdrop download <url> --out DIR [--format original|m4a|mp3|opus] [--quality 0|320K|192K|128K] [--template STR] [--limit N] [--limit-rate RATE] [--jobs N] [--match-jobs N] [--no-art] [--no-spotify-cover] [--force] [--m3u8] [--lyrics] [--embed-lyrics] [--sponsorblock] [--save-cover] [--trim-silence] [--normalize] [--cover-size 0|640|300] [--musicbrainz] [--cookies SRC] [--proxy URL] [--match-only] [--prefer-jiosaavn|--no-prefer-jiosaavn] [--deezer-arl TOKEN]\n"
           "  trackdrop --help | --version\n",
           TRACKDROP_VERSION);
}

int runCli(const QStringList &args) {
    const QString command = args.value(0);
    if (command == QStringLiteral("--help") || command == QStringLiteral("-h")
        || command == QStringLiteral("help")) {
        printHelp();
        return 0;
    }
    if (command == QStringLiteral("--version") || command == QStringLiteral("-v")) {
        printf("trackdrop %s\n", TRACKDROP_VERSION);
        return 0;
    }
    if (command == QStringLiteral("doctor")) {
        bool ok = true;
        for (const QString &tool : {QStringLiteral("python3"), QStringLiteral("yt-dlp"),
                                    QStringLiteral("ffmpeg")}) {
            const QString path = tool == QStringLiteral("python3")
                                     ? Backend::findPythonExecutable()
                                     : QStandardPaths::findExecutable(tool);
            if (path.isEmpty()) {
                printf("MISSING  %s\n", qPrintable(tool));
                ok = false;
            } else {
                QProcess version;
                version.start(path, {tool == QStringLiteral("ffmpeg")
                                        ? QStringLiteral("-version") : QStringLiteral("--version")});
                if (!version.waitForFinished(3000))
                    version.kill();
                const QString text = QString::fromUtf8(version.readAllStandardOutput())
                                         .section('\n', 0, 0).trimmed();
                printf("OK       %-8s %s\n", qPrintable(tool), qPrintable(text));
            }
        }
        return ok ? 0 : 1;
    }

    if (command != QStringLiteral("fetch") && command != QStringLiteral("download")) {
        fprintf(stderr, "trackdrop: unknown command '%s'\n", qPrintable(command));
        printHelp();
        return 1;
    }

    QString scriptError;
    const QString script = Backend::extractWorkerScript(&scriptError);
    if (script.isEmpty()) {
        fprintf(stderr, "trackdrop: %s\n", qPrintable(scriptError.isEmpty()
            ? QStringLiteral("could not write the bundled worker script") : scriptError));
        return 1;
    }
    const QString python = Backend::findPythonExecutable();
    if (python.isEmpty()) {
        fprintf(stderr, "trackdrop: python3 is required\n");
        return 1;
    }
    if (command == QStringLiteral("fetch")) {
        const QString url = args.value(1);
        if (url.isEmpty() || url.startsWith(QLatin1Char('-'))) {
            fprintf(stderr, "trackdrop: fetch needs a Spotify URL\n");
            return 1;
        }
        return runProcess(python, {QStringLiteral("-u"), script, QStringLiteral("fetch"), url});
    }

    QString url, outDir, format, quality, tmpl, limit, limitRate, jobs, matchJobs, cookies, proxy, deezerArl, coverSize;
    bool musicbrainz = false;
    bool noArt = false;
    bool noSpotifyCover = false;
    bool force = false;
    bool m3u8 = false;
    bool lyrics = false;
    bool normalizeAudio = false;
    bool embedLyrics = false;
    bool sponsorBlock = false;
    bool saveCover = false;
    bool trimSilence = false;
    bool matchOnly = false;
    bool preferJioSaavn = true;
    for (int i = 1; i < args.size(); ++i) {
        const QString &arg = args[i];
        if (arg == QStringLiteral("--out") && i + 1 < args.size()) {
            outDir = args[++i];
        } else if (arg == QStringLiteral("--format") && i + 1 < args.size()) {
            format = args[++i];
        } else if (arg == QStringLiteral("--quality") && i + 1 < args.size()) {
            quality = args[++i];
        } else if (arg == QStringLiteral("--template") && i + 1 < args.size()) {
            tmpl = args[++i];
        } else if (arg == QStringLiteral("--limit") && i + 1 < args.size()) {
            limit = args[++i];
        } else if (arg == QStringLiteral("--limit-rate") && i + 1 < args.size()) {
            limitRate = args[++i];
        } else if (arg == QStringLiteral("--jobs") && i + 1 < args.size()) {
            jobs = args[++i];
        } else if (arg == QStringLiteral("--match-jobs") && i + 1 < args.size()) {
            matchJobs = args[++i];
        } else if (arg == QStringLiteral("--cookies") && i + 1 < args.size()) {
            cookies = args[++i];
        } else if (arg == QStringLiteral("--proxy") && i + 1 < args.size()) {
            proxy = args[++i];
        } else if (arg == QStringLiteral("--deezer-arl") && i + 1 < args.size()) {
            deezerArl = args[++i];
        } else if (arg == QStringLiteral("--cover-size") && i + 1 < args.size()) {
            coverSize = args[++i];
        } else if (arg == QStringLiteral("--musicbrainz")) {
            musicbrainz = true;
        } else if (arg == QStringLiteral("--no-art")) {
            noArt = true;
        } else if (arg == QStringLiteral("--no-spotify-cover")) {
            noSpotifyCover = true;
        } else if (arg == QStringLiteral("--force")) {
            force = true;
        } else if (arg == QStringLiteral("--m3u8")) {
            m3u8 = true;
        } else if (arg == QStringLiteral("--lyrics")) {
            lyrics = true;
        } else if (arg == QStringLiteral("--embed-lyrics")) {
            embedLyrics = true;
        } else if (arg == QStringLiteral("--sponsorblock")) {
            sponsorBlock = true;
        } else if (arg == QStringLiteral("--save-cover")) {
            saveCover = true;
        } else if (arg == QStringLiteral("--trim-silence")) {
            trimSilence = true;
        } else if (arg == QStringLiteral("--normalize")) {
            normalizeAudio = true;
        } else if (arg == QStringLiteral("--match-only")) {
            matchOnly = true;
        } else if (arg == QStringLiteral("--prefer-jiosaavn")) {
            preferJioSaavn = true;
        } else if (arg == QStringLiteral("--no-prefer-jiosaavn")) {
            preferJioSaavn = false;
        } else if (arg.startsWith(QLatin1Char('-'))) {
            fprintf(stderr, "trackdrop: unknown or incomplete option '%s'\n", qPrintable(arg));
            return 1;
        } else if (url.isEmpty()) {
            url = arg;
        } else {
            fprintf(stderr, "trackdrop: unexpected argument '%s'\n", qPrintable(arg));
            return 1;
        }
    }
    if (url.isEmpty() || outDir.isEmpty()) {
        fprintf(stderr, "trackdrop: download needs a URL and --out DIR\n");
        return 1;
    }
    if (!format.isEmpty() && format != QStringLiteral("original") && format != QStringLiteral("m4a")
        && format != QStringLiteral("mp3") && format != QStringLiteral("opus")) {
        fprintf(stderr, "trackdrop: invalid format '%s' (expected original, m4a, mp3, or opus)\n",
                qPrintable(format));
        return 1;
    }
    if (!quality.isEmpty()) {
        if (quality != QStringLiteral("0"))
            quality = quality.toUpper();
        if (quality != QStringLiteral("0") && quality != QStringLiteral("320K")
            && quality != QStringLiteral("192K") && quality != QStringLiteral("128K")) {
            fprintf(stderr, "trackdrop: invalid quality '%s' (expected 0, 320K, 192K, or 128K)\n",
                    qPrintable(quality));
            return 1;
        }
    }
    if (!limit.isEmpty()) {
        bool ok = false;
        const int n = limit.toInt(&ok);
        if (!ok || n < 0) {
            fprintf(stderr, "trackdrop: invalid limit '%s'\n", qPrintable(limit));
            return 1;
        }
    }
    if (!jobs.isEmpty()) {
        bool ok = false;
        const int n = jobs.toInt(&ok);
        if (!ok || n < 1) {
            fprintf(stderr, "trackdrop: invalid jobs '%s'\n", qPrintable(jobs));
            return 1;
        }
    }
    if (!matchJobs.isEmpty()) {
        bool ok = false;
        const int n = matchJobs.toInt(&ok);
        if (!ok || n < 1) {
            fprintf(stderr, "trackdrop: invalid match-jobs '%s'\n", qPrintable(matchJobs));
            return 1;
        }
    }

    QProcess fetch;
    fetch.start(python, {QStringLiteral("-u"), script, QStringLiteral("fetch"), url});
    if (!fetch.waitForFinished(60000)) {
        fetch.kill();
        fetch.waitForFinished(1000);
        fprintf(stderr, "trackdrop: timed out reading the playlist\n");
        return 1;
    }
    const QByteArray metadata = fetch.readAllStandardOutput();
    if (fetch.exitCode() != 0 || metadata.trimmed().isEmpty()) {
        const QJsonObject obj = QJsonDocument::fromJson(metadata).object();
        const QString jsonError = obj.value(QStringLiteral("error")).toString();
        const QString errText = !jsonError.isEmpty()
                                    ? jsonError
                                    : QString::fromUtf8(fetch.readAllStandardError()).trimmed();
        fprintf(stderr, "trackdrop: %s\n", qPrintable(errText.isEmpty()
            ? QStringLiteral("could not read the playlist") : errText));
        return 1;
    }
    QTemporaryFile tracks;
    if (!tracks.open()) {
        fprintf(stderr, "trackdrop: could not write the temporary track list\n");
        return 1;
    }
    tracks.write(metadata);
    tracks.close();

    QStringList downloadArgs{QStringLiteral("-u"), script, QStringLiteral("download"),
                             QStringLiteral("--tracks"), tracks.fileName(),
                             QStringLiteral("--out"), outDir};
    if (!format.isEmpty())
        downloadArgs += {QStringLiteral("--format"), format};
    if (!quality.isEmpty())
        downloadArgs += {QStringLiteral("--quality"), quality};
    if (!tmpl.isEmpty())
        downloadArgs += {QStringLiteral("--template"), tmpl};
    if (!limit.isEmpty())
        downloadArgs += {QStringLiteral("--limit"), limit};
    if (!limitRate.isEmpty())
        downloadArgs += {QStringLiteral("--limit-rate"), limitRate};
    if (!jobs.isEmpty())
        downloadArgs += {QStringLiteral("--jobs"), jobs};
    if (!matchJobs.isEmpty())
        downloadArgs += {QStringLiteral("--match-jobs"), matchJobs};
    if (noArt)
        downloadArgs += QStringLiteral("--no-art");
    if (noSpotifyCover)
        downloadArgs += QStringLiteral("--no-spotify-cover");
    if (force)
        downloadArgs += QStringLiteral("--force");
    if (m3u8)
        downloadArgs += QStringLiteral("--m3u8");
    if (lyrics)
        downloadArgs += QStringLiteral("--lyrics");
    if (embedLyrics)
        downloadArgs += QStringLiteral("--embed-lyrics");
    if (sponsorBlock)
        downloadArgs += QStringLiteral("--sponsorblock");
    if (saveCover)
        downloadArgs += QStringLiteral("--save-cover");
    if (trimSilence)
        downloadArgs += QStringLiteral("--trim-silence");
    if (normalizeAudio)
        downloadArgs += QStringLiteral("--normalize");
    if (!cookies.isEmpty())
        downloadArgs += {QStringLiteral("--cookies"), cookies};
    if (!proxy.isEmpty())
        downloadArgs += {QStringLiteral("--proxy"), proxy};
    if (matchOnly)
        downloadArgs += QStringLiteral("--match-only");
    if (preferJioSaavn)
        downloadArgs += QStringLiteral("--prefer-jiosaavn");
    else
        downloadArgs += QStringLiteral("--no-prefer-jiosaavn");
    if (!deezerArl.isEmpty())
        downloadArgs += {QStringLiteral("--deezer-arl"), deezerArl};
    if (!coverSize.isEmpty())
        downloadArgs += {QStringLiteral("--cover-size"), coverSize};
    if (musicbrainz)
        downloadArgs += QStringLiteral("--musicbrainz");
    return runProcess(python, downloadArgs);
}

bool isCliInvocation(int argc, char *argv[]) {
    if (argc <= 1)
        return false;
    const QString first = QString::fromLocal8Bit(argv[1]);
    return !(first.startsWith(QStringLiteral("http")) || first.startsWith(QStringLiteral("spotify:")));
}
} // namespace

int main(int argc, char *argv[]) {
    // Decide before QGuiApplication's constructor: without a display it aborts.
    const bool cli = isCliInvocation(argc, argv);
    if (cli) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
#ifdef Q_OS_WIN
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
        const bool hasOut = hOut && hOut != INVALID_HANDLE_VALUE && GetFileType(hOut) != FILE_TYPE_UNKNOWN;
        const bool hasErr = hErr && hErr != INVALID_HANDLE_VALUE && GetFileType(hErr) != FILE_TYPE_UNKNOWN;
        if (!hasOut && !hasErr && AttachConsole(ATTACH_PARENT_PROCESS)) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        } else {
            auto bindPipe = [](HANDLE h, FILE *stream) {
                if (!h || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN)
                    return;
                if (_fileno(stream) < 0)
                    freopen("NUL", "w", stream);
                const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(h), _O_TEXT);
                if (fd != -1 && _fileno(stream) >= 0) {
                    _dup2(fd, _fileno(stream));
                    setvbuf(stream, nullptr, _IONBF, 0);
                }
            };
            bindPipe(hOut, stdout);
            bindPipe(hErr, stderr);
        }
#endif
    }

    if (cli) {
        QCoreApplication core(argc, argv);
        core.setApplicationName(QStringLiteral("trackdrop"));
        core.setApplicationVersion(QStringLiteral(TRACKDROP_VERSION));
        QStringList args;
        for (int i = 1; i < argc; ++i)
            args << QString::fromLocal8Bit(argv[i]);
        return runCli(args);
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("trackdrop"));
    app.setApplicationVersion(QStringLiteral(TRACKDROP_VERSION));
    app.setDesktopFileName(QStringLiteral("trackdrop"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("trackdrop"), QIcon(QStringLiteral(":/trackdrop.svg"))));

    QQuickStyle::setStyle(QStringLiteral("Material"));

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg.startsWith(QStringLiteral("trackdrop://"), Qt::CaseInsensitive))
            arg = QUrl::fromPercentEncoding(arg.mid(12).toUtf8());
        if (arg.startsWith(QStringLiteral("http"))
            || arg.startsWith(QStringLiteral("spotify:"))
            || arg.startsWith(QStringLiteral("file://"))
            || arg.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)
            || arg.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive)
            || arg.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
            backend.setPlaylistUrl(arg);
            break;
        }
    }

    if (qEnvironmentVariableIntValue("TRACKDROP_DEMO") == 1)
        backend.loadDemo();

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
                              ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
                const QImage image = window->grabWindow();
                // Some offscreen graphics backends hand back a transparent frame;
                // leaving the file unwritten lets `omarchy agent look app` retry
                // with its software renderer instead of keeping a blank image.
                int sampled = 0, opaque = 0;
                for (int y = 0; y < image.height(); y += 4)
                    for (int x = 0; x < image.width(); x += 4) {
                        ++sampled;
                        if (qAlpha(image.pixel(x, y)) > 0)
                            ++opaque;
                    }
                if (sampled > 0 && opaque * 10 > sampled)
                    image.save(shot);
            }
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
