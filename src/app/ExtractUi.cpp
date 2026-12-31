#include "ExtractUi.h"

#include "ArchiveMenu.h"
#include "ArchiveTasks.h"
#include "EngineTask.h"
#include "DesktopFiles.h"
#include "ImageProviders.h"
#include "Integration.h"
#include "Picker.h"
#include "Vault.h"

#include <HxUi/HxUi.h>

#include <QCommandLineParser>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

namespace erabu {

constexpr int kNothingFoundMs = 2500; // how long "没有发现压缩包" stays before the window closes

int runExtractUi(int &argc, char **argv)
{
    QQuickWindow::setDefaultAlphaBuffer(true);
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("hx-erabu"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("HX-Erabu"));
    QGuiApplication::setDesktopFileName(QString::fromLatin1(integration::kAppId));

    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("hx-erabu extract --gui: extract archives with a progress window"));
    p.addHelpOption();
    const QCommandLineOption gui(QStringLiteral("gui"), QStringLiteral("show the progress window"));
    const QCommandLineOption to(QStringLiteral("to"), QStringLiteral("here or subdir (a folder named after the archive)"),
                                QStringLiteral("where"), QStringLiteral("subdir"));
    const QCommandLineOption out(QStringList{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("extract into DIR"), QStringLiteral("dir"));
    const QCommandLineOption theme(QStringLiteral("theme"), QStringLiteral("dark or light"), QStringLiteral("theme"));
    const QCommandLineOption findHidden(QStringLiteral("find-hidden"),
                                        QStringLiteral("look for an archive hidden in each file (a video, a picture) first; "
                                                       "extract what is found, say so when nothing is"));
    p.addOptions({gui, to, out, theme, findHidden});
    p.addPositionalArgument(QStringLiteral("archives"), QStringLiteral("archives (paths or file:// URLs)"), QStringLiteral("ARCHIVE..."));
    QStringList args = app.arguments();
    args.removeAt(1); // "extract"
    p.process(args);
    if (p.positionalArguments().isEmpty() || (p.value(to) != QLatin1String("here") && p.value(to) != QLatin1String("subdir"))) {
        QTextStream(stderr) << p.helpText();
        return 1;
    }

    ensureIconSearchPaths();
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
        QIcon::setThemeName(kdeIconTheme());
    hxui::init(app);

    Vault vault(nullptr);
    Vault::setInstance(&vault);
    ArchiveTasks tasks(makeEngineTask);
    ArchiveTasks::setInstance(&tasks);
    QQmlApplicationEngine engine;
    engine.loadFromModule("HxErabu", "ExtractWindow");
    auto *window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window)
        return 1;
    window->setProperty("forcedTheme", p.isSet(theme) ? p.value(theme) : (kdeDark() ? QStringLiteral("dark") : QStringLiteral("light")));

    QStringList paths;
    for (const QString &a : p.positionalArguments())
        paths.append(a.startsWith(QLatin1String("file:")) ? QUrl(a).toLocalFile() : a);
    const auto start = [&tasks, &p, &out, &to](const QStringList &archives) {
        for (const QString &path : archives) {
            if (p.isSet(out))
                tasks.extract(path, p.value(out));
            else
                tasks.extractTo(path, p.value(to));
        }
    };
    if (p.isSet(findHidden)) {
        // Dolphin's row on videos and pictures: the window says it is looking, then extracts what carries an archive;
        // when nothing does it says so and closes by itself
        window->setProperty("notice", QCoreApplication::translate("ExtractUi", "正在查找藏着的压缩包…"));
        window->setProperty("noticeTone", QStringLiteral("info"));
        auto *watch = new QFutureWatcher<QStringList>(&app);
        QObject::connect(watch, &QFutureWatcher<QStringList>::finished, &app, [watch, window, start] {
            const QStringList found = watch->result();
            if (found.isEmpty()) {
                window->setProperty("notice", QCoreApplication::translate("ExtractUi", "没有发现压缩包"));
                window->setProperty("noticeTone", QStringLiteral("neutral"));
                QTimer::singleShot(kNothingFoundMs, window, &QWindow::close);
                return;
            }
            window->setProperty("notice", QString());
            start(found);
        });
        watch->setFuture(QtConcurrent::run(findHiddenArchives, paths));
    } else {
        start(paths);
    }
    window->show();
    return app.exec();
}

} // namespace erabu
