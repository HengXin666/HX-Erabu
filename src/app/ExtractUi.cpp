#include "ExtractUi.h"

#include "ArchiveTasks.h"
#include "EngineTask.h"
#include "DesktopFiles.h"
#include "ImageProviders.h"
#include "Picker.h"
#include "Vault.h"

#include <HxUi/HxUi.h>

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTextStream>
#include <QUrl>

namespace erabu {

int runExtractUi(int &argc, char **argv)
{
    QQuickWindow::setDefaultAlphaBuffer(true);
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("hx-erabu"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("HX-Erabu"));
    QGuiApplication::setDesktopFileName(QStringLiteral("hx-erabu"));

    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("hx-erabu extract --gui: extract archives with a progress window"));
    p.addHelpOption();
    const QCommandLineOption gui(QStringLiteral("gui"), QStringLiteral("show the progress window"));
    const QCommandLineOption to(QStringLiteral("to"), QStringLiteral("here or subdir (a folder named after the archive)"),
                                QStringLiteral("where"), QStringLiteral("subdir"));
    const QCommandLineOption out(QStringList{QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("extract into DIR"), QStringLiteral("dir"));
    const QCommandLineOption theme(QStringLiteral("theme"), QStringLiteral("dark or light"), QStringLiteral("theme"));
    p.addOptions({gui, to, out, theme});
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

    Vault vault;
    Vault::setInstance(&vault);
    ArchiveTasks tasks(makeEngineTask);
    ArchiveTasks::setInstance(&tasks);
    QQmlApplicationEngine engine;
    engine.loadFromModule("HxErabu", "ExtractWindow");
    auto *window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window)
        return 1;
    window->setProperty("forcedTheme", p.isSet(theme) ? p.value(theme) : (kdeDark() ? QStringLiteral("dark") : QStringLiteral("light")));

    for (const QString &a : p.positionalArguments()) {
        const QString path = a.startsWith(QLatin1String("file:")) ? QUrl(a).toLocalFile() : a;
        if (p.isSet(out))
            tasks.extract(path, p.value(out));
        else
            tasks.extractTo(path, p.value(to));
    }
    window->show();
    return app.exec();
}

} // namespace erabu
