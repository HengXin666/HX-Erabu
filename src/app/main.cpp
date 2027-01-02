// hx-erabu: the HX file picker.
//   hx-erabu [PATH|URL]            browse: a file manager window on PATH (default home); files open with their app,
//                                  closing the window quits (what the .desktop entry and a double-clicked AppImage run)
//   hx-erabu --portal              resident org.freedesktop.impl.portal.FileChooser backend (systemd starts it)
//   hx-erabu pick ... / hx-pick    kdialog-style command line, answered by the running service
//   hx-erabu extract ARCHIVE [-o DIR] [--password-file F] [--encoding E] [-r]   unpack any archive (ExtractCli.cpp)
//   hx-erabu compress FILE... -o ARCHIVE [--format zip|7z|tar.zst|tar.gz] [--password-file F] [--encrypt-names]
//                                  make an archive (CompressCli.cpp)
//   hx-erabu bench --soak N        open/close latency and memory of the running service (--idle S, --via-portal)
//   hx-erabu --shot DIR            render the picker for a set of requests to PNGs and quit (--theme, --folder)
//   hx-erabu --self-test           load the UI without a window and quit (CI smoke test)
//   hx-erabu extract --gui [--to here|subdir | -o DIR] ARCHIVE...   extract with a small progress window (Dolphin's
//                                  service menu); questions (password, existing file) are asked in it
//   hx-erabu --install-integration archive MimeTypes, Dolphin's extract service menu, split-volume MIME globs and the
//                                  icon under ~/.local/share, Exec pointing at this AppImage; --uninstall-integration
//                                  removes them. The first browse run installs them unless they were uninstalled
// --portal options: --test-hooks (TestAccept, TestHang over D-Bus), --bus-name NAME (a second instance for tests)
// Under systemd WatchdogSec= the service pings the watchdog from its event loop (Watchdog.h)
// After `hx-erabu-setup update` the browse window and --portal count their starts in the swap record beside the
// AppImage (HX-UI-Qt swap_guard.h) and confirm once the UI loaded (and the portal owns its bus name); a build that
// starts twice without confirming puts the previous one back and runs it instead
#include "Bench.h"
#include "BrowseService.h"
#include "Commands.h"
#include "HomeModel.h"
#include "PaletteModel.h"
#include "Prefs.h"
#include "CompressActions.h"
#include "CompressCli.h"
#include "DBusPlain.h"
#include "ArchiveCache.h"
#include "ArchiveMenu.h"
#include "ArchiveTasks.h"
#include "DesktopFiles.h"
#include "EngineTask.h"
#include "ExtractUi.h"
#include "ExtractCli.h"
#include "FileActions.h"
#include "SecretService.h"
#include "ImageProviders.h"
#include "Integration.h"
#include "PickCli.h"
#include "Picker.h"
#include "PortalService.h"
#include "Shooter.h"
#include "SidebarModel.h"
#include "SettingsLinks.h"
#include "Stats.h"
#include "Vault.h"
#include "Watchdog.h"

#include <HxUi/HxUi.h>
#include <update/swap_guard.h>

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImageReader>
#include <QLoggingCategory>
#include <QTimer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QTemporaryDir>
#include <QQuickWindow>
#include <QUrl>

#include <unistd.h>
#include <vector>

namespace {

void isolateState(const QString &tag)
{
    const QString base = QDir::temp().filePath(QStringLiteral("hx-erabu-") + tag);
    QDir().mkpath(base);
    qputenv("XDG_STATE_HOME", QFile::encodeName(base + QStringLiteral("/state")));
    // the user's settings stay out of shots and self-tests: they start from Arke's defaults
    qputenv("HX_ERABU_SETTINGS", QFile::encodeName(base + QStringLiteral("/settings.json")));
    qputenv("HX_ERABU_NO_WELCOME", "1"); // that file is new each time: not a first run for the welcome page
    QFile::remove(base + QStringLiteral("/settings.json"));
    // and the state (views.json's session, the sidebar's): the light shots after the dark ones, or a second run, would
    // come back with the last run's tabs and the no-folder shot (browse-start) would not open the home folder (#69)
    QDir(base + QStringLiteral("/state")).removeRecursively();
}

// the record hx-appimage-install.sh wrote next to the AppImage; empty when not started as an AppImage
QString swapRecord()
{
    return hxui::update::swapRecordForAppImage(QStringLiteral("HX-Erabu"));
}

// Counts this start of a freshly swapped build. Past the limit the previous build is back in place and replaces this
// process (same pid, so systemd and D-Bus activation keep waiting on it); returns only when this build goes on
void guardSwap(const QStringList &argv)
{
    const QString record = swapRecord();
    const auto g = hxui::update::guardStartup(record, qEnvironmentVariable("APPIMAGE"));
    if (g.verdict == hxui::update::StartupVerdict::Failed)
        qWarning("hx-erabu: rollback failed: %s", qPrintable(g.message));
    if (g.verdict != hxui::update::StartupVerdict::RolledBack)
        return;
    qWarning("hx-erabu: %s; starting %s", qPrintable(g.message), qPrintable(g.restartPath));
    // the AppImage runtime of the previous build sets its own; this build's would point into its mount
    for (const char *k : {"APPDIR", "APPIMAGE", "ARGV0", "OWD", "LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH"})
        unsetenv(k);
    const QByteArray path = QFile::encodeName(g.restartPath);
    QList<QByteArray> args{path};
    for (const QString &a : argv.mid(1))
        args.append(a.toLocal8Bit());
    std::vector<char *> raw;
    for (QByteArray &a : args)
        raw.push_back(a.data());
    raw.push_back(nullptr);
    execv(path.constData(), raw.data());
    qWarning("hx-erabu: could not start %s", path.constData());
}

void confirmSwapped()
{
    QString error;
    const QString record = swapRecord();
    if (!record.isEmpty() && !hxui::update::confirmSwap(record, &error) && !error.isEmpty())
        qWarning("hx-erabu: swap record: %s", qPrintable(error));
}

int runIntegration(bool install)
{
    const QString home = erabu::integration::defaultDataHome();
    QTextStream out(stdout);
    if (!install) {
        for (const QString &f : erabu::integration::uninstall(home))
            out << "removed " << f << "\n";
        erabu::integration::refreshCaches(home, true);
        return 0;
    }
    QString error;
    for (const QString &f : erabu::integration::install(home, erabu::integration::selfExec(), &error))
        out << "wrote " << f << "\n";
    erabu::integration::refreshCaches(home, true);
    if (!error.isEmpty()) {
        QTextStream(stderr) << "hx-erabu: " << error << "\n";
        return 1;
    }
    return 0;
}

// --self-test: what QML sees is what main() set up. Each singleton QML resolves must be main()'s instance (a QML
// singleton with a public default constructor is built by QML itself, which once hid the archive rows of the
// context menu), and the context menu QML asks for on an archive carries the archive rows. "" when all hold
QString selfTestQml(QQmlEngine &engine, const QList<std::pair<const char *, QObject *>> &singletons)
{
    QStringList bad;
    for (const auto &[name, object] : singletons) {
        if (engine.singletonInstance<QObject *>(QStringLiteral("HxErabu"), QString::fromLatin1(name)) != object)
            bad.append(QString::fromLatin1(name) + QStringLiteral(" is not main()'s"));
    }
    QTemporaryDir dir;
    QFile zip(dir.filePath(QStringLiteral("probe.zip")));
    zip.open(QIODevice::WriteOnly);
    zip.close();
    QQmlComponent c(&engine);
    c.setData("import QtQuick\nimport HxErabu\nQtObject { function ids(f, p) { return FileActions.menu({ folder: f, paths: [p] }).map(e => e.id); } }",
              QUrl(QStringLiteral("qrc:/self-test.qml")));
    std::unique_ptr<QObject> probe(c.create());
    QVariant ids;
    if (!probe || !QMetaObject::invokeMethod(probe.get(), "ids", Q_RETURN_ARG(QVariant, ids), Q_ARG(QVariant, dir.path()),
                                             Q_ARG(QVariant, zip.fileName())))
        bad.append(QStringLiteral("menu probe failed: ") + c.errorString().trimmed());
    else if (!ids.toStringList().contains(QStringLiteral("archive.open")))
        bad.append(QStringLiteral("no archive rows in the QML menu (") + ids.toStringList().join(u',') + u')');
    return bad.join(QStringLiteral("; "));
}

QQuickWindow *loadUi(QQmlApplicationEngine &engine)
{
    engine.addImageProvider(QStringLiteral("erabu-thumb"), new erabu::ThumbProvider);
    engine.addImageProvider(QStringLiteral("erabu-icon"), new erabu::ThemeIconProvider);
    engine.loadFromModule("HxErabu", "Main");
    if (engine.rootObjects().isEmpty())
        return nullptr;
    return qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
}

} // namespace

int main(int argc, char *argv[])
{
    const QString self = QFileInfo(QString::fromLocal8Bit(argv[0])).fileName();
    const QString first = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    if (self == QLatin1String("hx-pick") || first == QLatin1String("pick") || first == QLatin1String("bench")) {
        QCoreApplication app(argc, argv);
        QStringList args = app.arguments().mid(1);
        if (self != QLatin1String("hx-pick"))
            args.removeFirst();
        return first == QLatin1String("bench") ? erabu::runBench(args) : erabu::runPickCli(args);
    }
    if (first == QLatin1String("compress")) {
        QCoreApplication app(argc, argv);
        QCoreApplication::setApplicationName(QStringLiteral("hx-erabu"));
        return erabu::runCompressCli(app.arguments().mid(2));
    }
    if (first == QLatin1String("extract")) {
        for (int i = 2; i < argc; ++i)
            if (qstrcmp(argv[i], "--gui") == 0)
                return erabu::runExtractUi(argc, argv);
        QCoreApplication app(argc, argv);
        QCoreApplication::setApplicationName(QStringLiteral("hx-erabu"));
        erabu::installSecretServiceVault();
        return erabu::runExtractCli(app.arguments().mid(2));
    }
    if (first == QLatin1String("--install-integration") || first == QLatin1String("--uninstall-integration")) {
        QCoreApplication app(argc, argv);
        return runIntegration(first == QLatin1String("--install-integration"));
    }

    QStringList originalArgs; // QGuiApplication takes its own options out of argv
    for (int i = 0; i < argc; ++i)
        originalArgs.append(QString::fromLocal8Bit(argv[i]));
    QQuickWindow::setDefaultAlphaBuffer(true);
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("hx-erabu"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("HX-Erabu"));
    QGuiApplication::setApplicationVersion(QStringLiteral(ERABU_VERSION));
    QGuiApplication::setDesktopFileName(QString::fromLatin1(erabu::integration::kAppId));
    QGuiApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("HX-Erabu: file chooser portal backend"));
    p.addHelpOption();
    p.addVersionOption();
    const QCommandLineOption portal(QStringLiteral("portal"), QStringLiteral("serve the FileChooser portal"));
    const QCommandLineOption hooks(QStringLiteral("test-hooks"), QStringLiteral("allow TestAccept over D-Bus"));
    const QCommandLineOption busName(QStringLiteral("bus-name"), QStringLiteral("bus name to own"), QStringLiteral("name"),
                                     QString::fromLatin1(erabu::kBusName));
    const QCommandLineOption shot(QStringLiteral("shot"), QStringLiteral("render shots to dir and quit"), QStringLiteral("dir"));
    const QCommandLineOption folder(QStringLiteral("folder"), QStringLiteral("folder the shots show"), QStringLiteral("dir"));
    const QCommandLineOption theme(QStringLiteral("theme"), QStringLiteral("dark or light (shots)"), QStringLiteral("theme"));
    const QCommandLineOption selfTest(QStringLiteral("self-test"), QStringLiteral("load the UI and quit"));
    p.addOptions({portal, hooks, busName, shot, folder, theme, selfTest});
    p.addPositionalArgument(QStringLiteral("path"), QStringLiteral("folder or file to browse (default: home)"), QStringLiteral("[path]"));
    p.process(app);
    // every mode is an option; without one hx-erabu is a file manager window
    const bool browsing = !p.isSet(portal) && !p.isSet(shot) && !p.isSet(selfTest);
    if (p.isSet(portal) && QDBusConnection::sessionBus().interface()
        && QDBusConnection::sessionBus().interface()->isServiceRegistered(p.value(busName))) {
        // another instance serves: exit cleanly before this start is counted against a fresh build
        qWarning("hx-erabu: %s is already owned", qPrintable(p.value(busName)));
        return 0;
    }
    if (browsing || p.isSet(portal))
        guardSwap(originalArgs);

    const bool shooting = p.isSet(shot);
    if (shooting) {
        isolateState(QStringLiteral("shot"));
        qputenv("HXUI_REDUCED_MOTION", "1");
    } else if (p.isSet(selfTest)) {
        isolateState(QStringLiteral("self-test"));
    }

    erabu::ensureIconSearchPaths();
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
        QIcon::setThemeName(erabu::kdeIconTheme());
    hxui::init(app);
    {
        QStringList mimes;
        for (const QByteArray &m : QImageReader::supportedMimeTypes())
            mimes.append(QString::fromLatin1(m));
        erabu::FolderModel::setDecodableMimes(mimes);
    }
    erabu::registerDBusTypes();
    erabu::installSecretServiceVault();

    // the settings, the commands and their keys, the Ctrl+T / Ctrl+Shift+P palette and Home's data (Arke settings.rs,
    // commands.rs, palette.rs, home.rs); QML's singletons of the same names are these
    erabu::Prefs prefs(erabu::SettingsStore::defaultFile());
    erabu::Prefs::setInstance(&prefs);
    erabu::Commands commands(&prefs);
    erabu::Commands::setInstance(&commands);
    erabu::PaletteModel palette(&prefs, &commands, erabu::PaletteModel::defaultSessionFile());
    erabu::PaletteModel::setInstance(&palette);
    erabu::HomeModel home(&prefs, erabu::recentFile());
    erabu::HomeModel::setInstance(&home);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &prefs, &erabu::Prefs::flush);

    erabu::Picker picker(erabu::ViewStore::defaultFile());
    erabu::Picker::setInstance(&picker);
    erabu::FileActions actions(nullptr);
    erabu::FileActions::setInstance(&actions);
    erabu::ArchiveTasks tasks(erabu::makeEngineTask);
    erabu::ArchiveTasks::setInstance(&tasks);
    // each side's archive browser extracts through the one task list
    picker.paneAt(0)->archive()->setTasks(&tasks);
    picker.paneAt(1)->archive()->setTasks(&tasks);
    // Settings rows whose switch is another part's (SettingsLinks.h, #69). The toolbar switch of #66 kept
    // "把压缩文件作为文件夹打开" in views.json: a true there becomes the setting once
    if (picker.archivesAsFolders() && prefs.isDefault(QStringLiteral("archives_as_folders")))
        prefs.set(QStringLiteral("archives_as_folders"), true);
    erabu::linkSettings(&prefs, {{QStringLiteral("archives_as_folders"), &picker, "archivesAsFolders"},
                                 {QStringLiteral("folder_sizes"), picker.paneAt(0)->files(), "folderSizes"},
                                 {QStringLiteral("folder_sizes"), picker.paneAt(1)->files(), "folderSizes"},
                                 {QStringLiteral("confirm_recycle"), &actions, "confirmRecycle"},
                                 {QStringLiteral("warn_extension_change"), &actions, "warnExtensionChange"}});
    // the archive rows of the context menu; disguised archives are recognised by a cached quick detect
    erabu::DetectCache detectCache;
    erabu::addArchiveActions(actions.registry(), detectCache);
    // inside archives: each pane's ArchiveBrowser takes copy, paste, delete, rename and new (a zip that can change)
    erabu::connectArchiveEditing(actions);
    // files taken out of archives for preview / open: on quit only what was used in the last minutes stays
    const auto quit = [](int code) {
        erabu::archivecache::prune(erabu::archivecache::root(), 0, erabu::archivecache::kKeepOnQuitMs);
        return code;
    };
    erabu::Vault vault(nullptr);
    erabu::Vault::setInstance(&vault);
    // 压缩为 zip / 7z / 压缩到… in the context menu, their jobs in the task panel
    erabu::Compressor compressor(actions);
    erabu::Compressor::setInstance(&compressor);
    QQmlApplicationEngine engine;
    QQuickWindow *window = loadUi(engine);
    picker.setWindow(window);
    picker.setUiAvailable(window != nullptr);

    if (p.isSet(selfTest)) {
        const QString qml = selfTestQml(engine, {{"Picker", &picker}, {"FileActions", &actions}, {"ArchiveTasks", &tasks}, {"Vault", &vault}, {"Compressor", &compressor},
                                                   {"Prefs", &prefs}, {"Commands", &commands}, {"PaletteModel", &palette}, {"HomeModel", &home}});
        QTextStream(stdout) << "hx-erabu " << ERABU_VERSION << " ui " << (window ? "ok" : "FAILED") << " places "
                            << (erabu::SidebarModel::instance() ? erabu::SidebarModel::instance()->rowCount() : 0) << " qml " << (qml.isEmpty() ? QStringLiteral("ok") : qml) << "\n";
        return window && qml.isEmpty() ? 0 : 1;
    }
    if (shooting) {
        if (!window)
            return 1;
        if (p.isSet(theme))
            window->setProperty("forcedTheme", p.value(theme));
        const QString dir = p.isSet(folder) ? p.value(folder) : erabu::Shooter::makeFixture();
        auto *shooter = new erabu::Shooter(&picker, window, p.value(shot), dir,
                                           p.isSet(theme) ? p.value(theme) : (picker.systemDark() ? QStringLiteral("dark") : QStringLiteral("light")), &app);
        QObject::connect(shooter, &erabu::Shooter::finished, &app, [](int fails) { QCoreApplication::exit(fails ? 2 : 0); });
        shooter->start();
        return app.exec();
    }
    if (browsing) {
        if (!window)
            return 1;
        confirmSwapped();
        QGuiApplication::setQuitOnLastWindowClosed(true);
        const QString dataHome = erabu::integration::defaultDataHome();
        if (!erabu::integration::installed(dataHome) && !erabu::integration::declined(dataHome)) {
            QString error;
            erabu::integration::install(dataHome, erabu::integration::selfExec(), &error);
            erabu::integration::refreshCaches(dataHome, false);
            if (!error.isEmpty())
                qWarning("hx-erabu: desktop integration: %s", qPrintable(error));
        }
        // the desktop entry passes %U: a local path or a file:// URL
        const QString arg = p.positionalArguments().value(0);
        const QString path = arg.startsWith(QLatin1String("file:")) ? QUrl(arg).toLocalFile() : arg;
        // one window (Arke's Single window): a browse window already open takes the folder in a tab
        if (erabu::BrowseService::handOver(path.isEmpty() ? QString() : QFileInfo(path).absoluteFilePath()))
            return 0;
        erabu::BrowseService single([&picker](const QString &where) { picker.openInTab(where); });
        single.serve();
        picker.browse(path);
        // closing the window releases it (Picker::release) but kept this process, and with it org.hx.Erabu.Browse:
        // every later start handed its folder to a process with no window and exited (#73). The process ends once
        // the window is closed and no copy, compress or extract job is left; openInTab opens a closed window again.
        const auto endWhenIdle = [&picker, &actions, &tasks, &compressor] {
            QTimer::singleShot(0, &picker, [&picker, &actions, &tasks, &compressor] {
                if (!picker.active() && actions.runningJobs() == 0 && tasks.running() == 0 && compressor.running() == 0)
                    QCoreApplication::quit();
            });
        };
        QObject::connect(&picker, &erabu::Picker::activeChanged, &app, endWhenIdle);
        QObject::connect(&actions, &erabu::FileActions::jobsChanged, &app, endWhenIdle);
        QObject::connect(&tasks, &erabu::ArchiveTasks::changed, &app, endWhenIdle);
        QObject::connect(&compressor, &erabu::Compressor::finished, &app, endWhenIdle);
        // scripts/launch-smoke.sh closes the window as a click on × would, to check the process then ends
        if (const int ms = qEnvironmentVariableIntValue("ERABU_SMOKE_CLOSE_MS"))
            QTimer::singleShot(ms, window, [window] { window->close(); });
        return quit(app.exec());
    }

    // a UI that failed to load still serves: every call is forwarded to KDE (PortalService checks available())
    if (!window)
        qWarning("hx-erabu: picker UI failed to load; forwarding every request to KDE");
    QDBusConnection bus = QDBusConnection::sessionBus();
    erabu::PortalService service(bus, &picker);
    erabu::Stats stats(&picker, p.isSet(hooks));
    if (!bus.registerObject(QLatin1String(erabu::kObjectPath), &service, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties)
        || !bus.registerObject(QStringLiteral("/org/hx/Erabu"), &stats, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)) {
        qWarning("hx-erabu: could not export objects");
        return 1;
    }
    if (!bus.registerService(p.value(busName))) {
        // another instance owns the name: nothing is wrong, so exit cleanly (no OnFailure fallback)
        qWarning("hx-erabu: %s is already owned", qPrintable(p.value(busName)));
        return 0;
    }
    if (window) // a UI that failed to load is not a working build: two such starts roll back
        confirmSwapped();
    if (const int ms = erabu::startWatchdog(&app))
        qInfo("hx-erabu: systemd watchdog ping every %d ms", ms);
    return quit(app.exec());
}
