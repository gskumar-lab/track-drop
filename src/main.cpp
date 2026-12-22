// Spool — turn a Spotify playlist into tagged local audio files.

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {
QString writeWorkerScript() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    const QString path = dir + QStringLiteral("/spool_worker.py");
    QFile source(QStringLiteral(":/spool_worker.py"));
    if (!source.open(QIODevice::ReadOnly))
        return {};
    QSaveFile target(path);
    if (!target.open(QIODevice::WriteOnly) || target.write(source.readAll()) < 0 || !target.commit())
        return {};
    return path;
}

int runProcess(const QString &program, const QStringList &arguments,
               const QByteArray &stdinData = {}, bool forwardOutput = true) {
    QProcess process;
    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    if (!stdinData.isEmpty()) {
        process.start(program, arguments);
        if (!process.waitForStarted(5000))
            return 1;
        process.write(stdinData);
        process.closeWriteChannel();
    } else {
        process.start(program, arguments);
        if (!process.waitForStarted(5000))
            return 1;
    }
    while (process.state() != QProcess::NotRunning) {
        process.waitForReadyRead(-1);
        if (forwardOutput) {
            const QByteArray out = process.readAllStandardOutput();
            if (!out.isEmpty()) {
                fwrite(out.constData(), 1, out.size(), stdout);
                fflush(stdout);
            }
        }
    }
    const QByteArray out = process.readAllStandardOutput();
    if (!out.isEmpty() && forwardOutput) {
        fwrite(out.constData(), 1, out.size(), stdout);
        fflush(stdout);
    }
    const QByteArray err = process.readAllStandardError();
    if (!err.isEmpty()) {
        fwrite(err.constData(), 1, err.size(), stderr);
        fflush(stderr);
    }
    return process.exitCode();
}

void printHelp() {
    printf("Spool 0.1.0 — turn a Spotify playlist into tagged local audio files\n\n"
           "Usage:\n"
           "  spool                          Open the app window\n"
           "  spool <spotify-url>            Open the window with a link loaded\n"
           "  spool doctor                   Check python3, yt-dlp and ffmpeg\n"
           "  spool fetch <url>              Print playlist metadata as JSON lines\n"
           "  spool download <url> --out DIR [--format m4a|mp3|opus] [--limit N]\n"
           "  spool --help | --version\n");
}

int runCli(const QStringList &args, const QString &script) {
    const QString command = args.value(0);
    if (command == QStringLiteral("--help") || command == QStringLiteral("-h")
        || command == QStringLiteral("help")) {
        printHelp();
        return 0;
    }
    if (command == QStringLiteral("--version") || command == QStringLiteral("-v")) {
        printf("spool 0.1.0\n");
        return 0;
    }
    if (command == QStringLiteral("doctor")) {
        bool ok = true;
        for (const QString &tool : {QStringLiteral("python3"), QStringLiteral("yt-dlp"),
                                    QStringLiteral("ffmpeg")}) {
            const QString path = QStandardPaths::findExecutable(tool);
            if (path.isEmpty()) {
                printf("MISSING  %s\n", qPrintable(tool));
                ok = false;
            } else {
                QProcess version;
                version.start(path, {tool == QStringLiteral("ffmpeg")
                                        ? QStringLiteral("-version") : QStringLiteral("--version")});
                version.waitForFinished(3000);
                const QString text = QString::fromUtf8(version.readAllStandardOutput())
                                         .section('\n', 0, 0).trimmed();
                printf("OK       %-8s %s\n", qPrintable(tool), qPrintable(text));
            }
        }
        return ok ? 0 : 1;
    }

    if (script.isEmpty()) {
        fprintf(stderr, "spool: could not write the bundled worker script\n");
        return 1;
    }
    const QString python = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (python.isEmpty()) {
        fprintf(stderr, "spool: python3 is required\n");
        return 1;
    }
    if (command == QStringLiteral("fetch")) {
        const QString url = args.value(1);
        if (url.isEmpty()) {
            fprintf(stderr, "spool: fetch needs a Spotify URL\n");
            return 1;
        }
        return runProcess(python, {QStringLiteral("-u"), script, QStringLiteral("fetch"), url});
    }
    if (command == QStringLiteral("download")) {
        const QString url = args.value(1);
        const int outIndex = args.indexOf(QStringLiteral("--out"));
        if (url.isEmpty() || outIndex < 0 || outIndex + 1 >= args.size()) {
            fprintf(stderr, "spool: download needs a URL and --out DIR\n");
            return 1;
        }
        QProcess fetch;
        fetch.start(python, {QStringLiteral("-u"), script, QStringLiteral("fetch"), url});
        fetch.waitForFinished(60000);
        const QByteArray metadata = fetch.readAllStandardOutput();
        if (fetch.exitCode() != 0 || metadata.trimmed().isEmpty()) {
            fprintf(stderr, "spool: could not read the playlist\n");
            return 1;
        }
        QTemporaryFile tracks;
        if (!tracks.open()) {
            fprintf(stderr, "spool: could not write the temporary track list\n");
            return 1;
        }
        tracks.write(metadata);
        tracks.close();

        QStringList downloadArgs{QStringLiteral("-u"), script, QStringLiteral("download"),
                                 QStringLiteral("--tracks"), tracks.fileName(),
                                 QStringLiteral("--out"), args.value(outIndex + 1)};
        const int formatIndex = args.indexOf(QStringLiteral("--format"));
        if (formatIndex >= 0 && formatIndex + 1 < args.size())
            downloadArgs += {QStringLiteral("--format"), args.value(formatIndex + 1)};
        const int limitIndex = args.indexOf(QStringLiteral("--limit"));
        if (limitIndex >= 0 && limitIndex + 1 < args.size())
            downloadArgs += {QStringLiteral("--limit"), args.value(limitIndex + 1)};
        return runProcess(python, downloadArgs);
    }
    fprintf(stderr, "spool: unknown command '%s'\n", qPrintable(command));
    printHelp();
    return 1;
}

bool isCliInvocation(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg.startsWith(QStringLiteral("http")) || arg.startsWith(QStringLiteral("spotify:")))
            return false;
        if (arg == QStringLiteral("doctor") || arg == QStringLiteral("fetch")
            || arg == QStringLiteral("download") || arg == QStringLiteral("help")
            || arg.startsWith(QStringLiteral("-")))
            return true;
    }
    return false;
}
} // namespace

int main(int argc, char *argv[]) {
    // Decide before QGuiApplication's constructor: without a display it aborts.
    const bool cli = isCliInvocation(argc, argv);
    if (cli)
        qputenv("QT_QPA_PLATFORM", "offscreen");

    if (cli) {
        QCoreApplication core(argc, argv);
        core.setApplicationName(QStringLiteral("spool"));
        core.setApplicationVersion(QStringLiteral("0.1.0"));
        QStringList args;
        for (int i = 1; i < argc; ++i)
            args << QString::fromLocal8Bit(argv[i]);
        return runCli(args, writeWorkerScript());
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("spool"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setDesktopFileName(QStringLiteral("spool"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("spool"), QIcon(QStringLiteral(":/spool.svg"))));

    QQuickStyle::setStyle(QStringLiteral("Material"));

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg.startsWith(QStringLiteral("http")) || arg.startsWith(QStringLiteral("spotify:"))) {
            backend.setPlaylistUrl(arg);
            break;
        }
    }

    if (qEnvironmentVariableIntValue("SPOOL_DEMO") == 1)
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
