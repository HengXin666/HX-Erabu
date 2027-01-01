// The sidebar's model on a home folder, a KDE places file, drives and a gvfs folder of the test's own: the rows in
// Arke's order, folding and hiding sections and places (remembered), favorites pinned, renamed, moved and taken off
// with Undo written back to the places file Dolphin reads, the tree listed in the background, the menus' rows, a
// network location added from the dialog's form, a gvfs share listed on MountTracker's signal; then
// qml/components/sidebar/SidebarPane.qml on it offscreen (ERABU_SHOT_DIR=dir saves sidebar-{light,dark}.png)
#include "ImageProviders.h"
#include "SidebarModel.h"
#include "UserPlaces.h"

#include <HxUi/HxUi.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QStringList keys(const SidebarModel &m)
{
    QStringList out;
    for (int i = 0; i < m.rowCount(); ++i)
        out.append(m.data(m.index(i), SidebarModel::KeyRole).toString());
    return out;
}

QStringList ids(const QVariantList &menu)
{
    QStringList out;
    for (const QVariant &v : menu) {
        const QVariantMap e = v.toMap();
        if (!e.value(QStringLiteral("separator")).toBool())
            out.append(e.value(QStringLiteral("id")).toString());
    }
    return out;
}

// an item by objectName among the visual children: a ListView's delegates and a Loader's item are not QObject children
QQuickItem *findItem(QQuickItem *root, const QString &name)
{
    if (!root)
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (QQuickItem *c : root->childItems())
        if (QQuickItem *hit = findItem(c, name))
            return hit;
    return nullptr;
}

} // namespace

class TstSidebar : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_home;
    SidebarModel::Config config()
    {
        SidebarModel::Config c;
        c.stateFile = m_dir.filePath(QStringLiteral("state/sidebar.json"));
        c.placesFile = m_dir.filePath(QStringLiteral("share/user-places.xbel"));
        c.gtkConfig = m_dir.filePath(QStringLiteral("config"));
        c.home = m_home;
        c.gvfsRoot = m_dir.filePath(QStringLiteral("gvfs"));
        c.trashDir = m_dir.filePath(QStringLiteral("share/Trash/files"));
        c.known = {{m_home + "/Desktop", "桌面", "monitor", "Desktop"}, {m_home + "/Downloads", "下载", "download", "Downloads"}};
        const QString data = m_dir.filePath(QStringLiteral("data"));
        c.drives = [data] {
            Drive root;
            root.path = "/";
            root.root = true;
            root.free = 50;
            root.total = 100;
            Drive games;
            games.path = data;
            games.label = "games";
            games.device = "/dev/nonexistent1";
            games.free = 5;
            games.total = 100;
            Drive nas;
            nas.path = "/mnt/nas";
            nas.label = "nas:/export";
            nas.remote = true;
            return QList<Drive>{root, games, nas};
        };
        const QString gvfs = c.gvfsRoot;
        c.shares = [gvfs] { return gvfsShares(gvfs); };
        c.system = false;
        return c;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_home = m_dir.filePath(QStringLiteral("home"));
        for (const char *d : {"Desktop", "Downloads", "Loli/a/deep", "Loli/b", "Apps"})
            QVERIFY(QDir().mkpath(m_home + QLatin1Char('/') + QLatin1String(d)));
        QVERIFY(QDir().mkpath(m_dir.filePath(QStringLiteral("data/sub"))));
        QVERIFY(QDir().mkpath(m_dir.filePath(QStringLiteral("gvfs"))));
        UserPlaces p;
        p.parse(QByteArray());
        p.add(placesHrefOf(m_home), "Home", "user-home");
        p.add(placesHrefOf(m_home + "/Desktop"), "Desktop", "user-desktop");
        p.add(placesHrefOf(m_home + "/Downloads"), "Downloads", "folder-downloads");
        p.add("remote:/", "Network", "folder-network");
        p.add(placesHrefOf(m_home + "/Loli"), "Loli", "inode-directory");
        p.add(placesHrefOf(m_home + "/Apps"), "Apps", "folder-games");
        p.add("sftp://bob@nas.local/srv", "srv（nas.local）", "folder-remote");
        write(m_dir.filePath(QStringLiteral("share/user-places.xbel")), p.toXml());
    }

    void rowsAsArkeLaysThemOut()
    {
        SidebarModel m(config(), nullptr);
        const QString home = m_home;
        QCOMPARE(keys(m), (QStringList{"home", "h:favorites", "tiles", "f:" + home + "/Loli", "f:" + home + "/Apps", "h:thisPc",
                                       "p:" + home, "p:/", "p:" + m_dir.filePath("data"), "h:network", "n:/mnt/nas",
                                       "n:sftp://bob@nas.local/srv"}));
        const QVariantList tiles = m.tiles();
        QCOMPARE(tiles.size(), 2);
        QCOMPARE(tiles[0].toMap().value("label").toString(), QStringLiteral("桌面")); // KDE's English name read as Arke's
        const int root = m.indexOfKey("p:/");
        QCOMPARE(m.data(m.index(root), SidebarModel::LabelRole).toString(), QStringLiteral("文件系统"));
        QCOMPARE(m.data(m.index(root), SidebarModel::FreeTextRole).toString(), QStringLiteral("50 B"));
        QCOMPARE(m.data(m.index(root), SidebarModel::UsedRole).toDouble(), 0.5);
        const int apps = m.indexOfKey("f:" + home + "/Apps");
        QCOMPARE(m.data(m.index(apps), SidebarModel::ThemeIconRole).toString(), QStringLiteral("folder-games"));
        QVERIFY(m.data(m.index(m.indexOfKey("h:network")), SidebarModel::AddButtonRole).toBool());
        QVERIFY(!m.data(m.index(m.indexOfKey("n:sftp://bob@nas.local/srv")), SidebarModel::MountedRole).toBool());
        m.setCurrent(home + "/Loli");
        QTRY_VERIFY(m.data(m.index(m.indexOfKey("f:" + home + "/Loli")), SidebarModel::MarkedRole).toBool());
    }

    void sectionsFoldHideAndMoveRemembered()
    {
        {
            SidebarModel m(config(), nullptr);
            m.activate("h:thisPc");
            QVERIFY(!keys(m).contains("p:/"));
            QVERIFY(ids(m.menu("h:network")).contains("moveUp"));
            m.trigger("h:network", "hideSection");
            QVERIFY(!keys(m).contains("h:network"));
            // network drives stay in reach under This PC while Network is hidden (tree.rs:1487)
            m.activate("h:thisPc");
            QVERIFY(keys(m).contains("n:/mnt/nas") || keys(m).contains("p:/mnt/nas"));
            QVERIFY(ids(m.menu("")).contains(QString())); // "显示隐藏的项目 ›"
            QVERIFY(m.moveByKey("h:thisPc", -1));
        }
        SidebarModel again(config(), nullptr);
        QStringList k = keys(again);
        QVERIFY(!k.contains("h:network"));
        QVERIFY(k.indexOf("h:thisPc") < k.indexOf("h:favorites"));
        again.trigger("", "show:network");
        again.trigger("", "resetSections");
        k = keys(again);
        QVERIFY(k.contains("h:network"));
        QVERIFY(k.indexOf("h:favorites") < k.indexOf("h:thisPc"));
    }

    void placesHideAndComeBack()
    {
        SidebarModel m(config(), nullptr);
        const QString data = "p:" + m_dir.filePath("data");
        QVERIFY(ids(m.menu(data)).contains("hide"));
        m.trigger(data, "hide");
        QVERIFY(!keys(m).contains(data));
        m.trigger("", "showPlace:" + m_dir.filePath("data"));
        QVERIFY(keys(m).contains(data));
    }

    void favoritesWrittenBackForDolphin()
    {
        const QString xbel = m_dir.filePath(QStringLiteral("share/user-places.xbel"));
        const QByteArray before = read(xbel);
        SidebarModel m(config(), nullptr);
        QSignalSpy notices(&m, &SidebarModel::notice);
        const QString apps = "f:" + m_home + "/Apps";
        QCOMPARE(ids(m.menu(apps)).first(), QStringLiteral("pin"));
        QVERIFY(m.rename(apps, QStringLiteral("程序")));
        QVERIFY(read(xbel).contains("<title>程序</title>"));
        QVERIFY(m.rename(apps, QString())); // empty: back to the default
        QVERIFY(read(xbel).contains("<title>Apps</title>"));

        // pinned: on the tiles while they have room, and in the places file
        m.trigger("p:" + m_dir.filePath("data"), "pin");
        QVERIFY(read(xbel).contains(placesHrefOf(m_dir.filePath("data")).toUtf8()));
        QCOMPARE(m.tiles().size(), 3);
        m.trigger("tile:" + m_dir.filePath("data"), "toList");
        QVERIFY(keys(m).contains("f:" + m_dir.filePath("data")));
        // taken off with Undo
        m.trigger("f:" + m_dir.filePath("data"), "pin");
        QVERIFY(!read(xbel).contains(placesHrefOf(m_dir.filePath("data")).toUtf8()));
        QVERIFY(notices.last().at(2).toBool());
        m.undoTakeOff();
        QVERIFY(read(xbel).contains(placesHrefOf(m_dir.filePath("data")).toUtf8()));
        // moved before Loli in the file's order
        QVERIFY(m.moveByKey("f:" + m_dir.filePath("data"), -1));
        QStringList k = keys(m);
        QVERIFY(k.indexOf("f:" + m_dir.filePath("data")) < k.indexOf("f:" + m_home + "/Apps"));
        m.takeOff("f:" + m_dir.filePath("data"));

        // groups: a new one takes the favorite, is renamed, folds, and goes
        m.trigger("f:" + m_home + "/Loli", "newGroup");
        QVERIFY(keys(m).contains("g:新分组"));
        QVERIFY(m.rename("g:新分组", "工作"));
        QVERIFY(keys(m).contains("g:工作"));
        m.activate("g:工作");
        QCOMPARE(m.data(m.index(m.indexOfKey("g:工作")), SidebarModel::CountRole).toInt(), 1);
        QVERIFY(!keys(m).contains("f:" + m_home + "/Loli"));
        m.trigger("g:工作", "deleteGroup");
        QVERIFY(keys(m).contains("f:" + m_home + "/Loli"));
        write(xbel, before);
    }

    void treeListsInTheBackground()
    {
        SidebarModel m(config(), nullptr);
        const QString loli = "f:" + m_home + "/Loli";
        m.toggle(loli);
        QTRY_VERIFY(keys(m).contains("t:" + loli + "|" + m_home + "/Loli/a"));
        const int a = m.indexOfKey("t:" + loli + "|" + m_home + "/Loli/a");
        QVERIFY(m.data(m.index(a), SidebarModel::ExpandableRole).toBool());
        const int b = m.indexOfKey("t:" + loli + "|" + m_home + "/Loli/b");
        QVERIFY(!m.data(m.index(b), SidebarModel::ExpandableRole).toBool()); // no subfolders: no chevron
        QCOMPARE(m.data(m.index(a), SidebarModel::DepthRole).toInt(), 1);
        QVERIFY(ids(m.menu(m.data(m.index(a), SidebarModel::KeyRole).toString())).contains("renameFolder"));
        m.toggle(loli);
        QVERIFY(!keys(m).contains("t:" + loli + "|" + m_home + "/Loli/a"));
    }

    void aRestingDragOpensAndSettles()
    {
        SidebarModel m(config(), nullptr);
        const QString loli = "f:" + m_home + "/Loli";
        QVERIFY(m.springExpand(loli));
        QVERIFY(!m.springExpand(loli)); // open already
        QTRY_VERIFY(keys(m).contains("t:" + loli + "|" + m_home + "/Loli/a"));
        m.springSettle(false); // no drop: it closes again
        QVERIFY(!keys(m).contains("t:" + loli + "|" + m_home + "/Loli/a"));
        QVERIFY(m.springExpand(loli));
        m.springSettle(true); // dropped: it stays open
        QTRY_VERIFY(keys(m).contains("t:" + loli + "|" + m_home + "/Loli/a"));
        m.toggle(loli);
    }

    void groupsDragAndRailPeek()
    {
        const QString xbel = m_dir.filePath(QStringLiteral("share/user-places.xbel"));
        const QByteArray before = read(xbel);
        SidebarModel m(config(), nullptr);
        m.trigger("f:" + m_home + "/Loli", "newGroup");
        QVERIFY(m.rename("g:新分组", "甲"));
        m.trigger("f:" + m_home + "/Apps", "newGroup");
        QVERIFY(m.rename("g:新分组", "乙"));
        QStringList k = keys(m);
        QVERIFY(k.indexOf("g:甲") < k.indexOf("g:乙"));
        QVERIFY(m.moveGroupOnto("g:乙", "g:甲"));
        k = keys(m);
        QVERIFY(k.indexOf("g:乙") < k.indexOf("g:甲"));
        QVERIFY(!m.moveGroupOnto("g:乙", "g:乙"));
        m.trigger("g:甲", "deleteGroup");
        m.trigger("g:乙", "deleteGroup");
        write(xbel, before);

        QVERIFY(!m.peek()); // off by default, as Arke
        QCOMPARE(ids(m.menu("rail")), QStringList{"peek"});
        m.trigger("rail", "peek");
        QVERIFY(m.peek());
        SidebarModel again(config(), nullptr);
        QVERIFY(again.peek());
        again.setPeek(false);
    }

    void networkLocationsFromTheDialog()
    {
        SidebarModel m(config(), nullptr);
        QVERIFY(!m.addNetworkPlace({{"protocol", "sftp"}, {"host", "nas2"}}, QString()).isEmpty()); // needs a user
        QCOMPARE(m.addNetworkPlace({{"protocol", "ftp"}, {"host", "ftp.example"}, {"port", "21"}}, QString()), QString());
        QVERIFY(keys(m).contains("n:ftp://ftp.example/"));
        QVERIFY(read(m_dir.filePath(QStringLiteral("share/user-places.xbel"))).contains("ftp://ftp.example/"));
        QVERIFY(ids(m.menu("n:ftp://ftp.example/")).contains("forget"));
        m.trigger("n:ftp://ftp.example/", "forget");
        QVERIFY(!keys(m).contains("n:ftp://ftp.example/"));
    }

    // a share gvfs mounts shows under Network on MountTracker's signal, as in Arke gvfs_devices.rs:323 `watch`
    void aGvfsMountSignalListsTheSharesAgain()
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            QSKIP("no session bus");
        SidebarModel m(config(), nullptr);
        const QString share = m_dir.filePath(QStringLiteral("gvfs/smb-share:server=nas,share=media"));
        const QString key = "n:" + share;
        QVERIFY(!keys(m).contains(key));
        QVERIFY(QDir().mkpath(share));
        QTest::qWait(50);
        QVERIFY(!keys(m).contains(key)); // nothing polls the folder
        QVERIFY(bus.send(QDBusMessage::createSignal(QStringLiteral("/org/gtk/vfs/mounttracker"),
                                                    QStringLiteral("org.gtk.vfs.MountTracker"), QStringLiteral("Mounted"))));
        QTRY_VERIFY(keys(m).contains(key));
        QCOMPARE(m.data(m.index(m.indexOfKey(key)), SidebarModel::LabelRole).toString(), QStringLiteral("nas 上的 media"));
        QVERIFY(QDir().rmdir(share));
        QVERIFY(bus.send(QDBusMessage::createSignal(QStringLiteral("/org/gtk/vfs/mounttracker"),
                                                    QStringLiteral("org.gtk.vfs.MountTracker"), QStringLiteral("Unmounted"))));
        QTRY_VERIFY(!keys(m).contains(key));
    }

    // the path bar's leading › (Arke path_bar.rs:638): home and the mounted drives, then the mounted network places
    void rootsForThePathBar()
    {
        SidebarModel m(config(), nullptr);
        const QVariantList pc = m.thisPc();
        QCOMPARE(pc.size(), 3);
        QCOMPARE(pc[0].toMap().value("kind").toString(), QStringLiteral("profile"));
        QCOMPARE(pc[1].toMap().value("path").toString(), QStringLiteral("/"));
        QCOMPARE(pc[1].toMap().value("kind").toString(), QStringLiteral("drive"));
        QCOMPARE(pc[1].toMap().value("freeText").toString(), QStringLiteral("50 B"));
        const QVariantList net = m.network();
        QCOMPARE(net.size(), 1); // the sftp location is not mounted: no folder to go to
        QCOMPARE(net[0].toMap().value("path").toString(), QStringLiteral("/mnt/nas"));
    }

    // where a drop lands, for the window's drop policy (Arke explorer/drop_policy.rs through FileActions.dropDecision)
    void dropTargetsForThePolicy()
    {
        SidebarModel m(config(), nullptr);
        QCOMPARE(m.dropTarget("h:favorites").value("kind").toString(), QStringLiteral("add"));
        QCOMPARE(m.dropTarget("foot:recycle").value("kind").toString(), QStringLiteral("trash"));
        QCOMPARE(m.dropTarget("foot:recycle").value("path").toString(), m.trashFolder());
        const QVariantMap root = m.dropTarget("p:/");
        QCOMPARE(root.value("kind").toString(), QStringLiteral("folder"));
        QCOMPARE(root.value("path").toString(), QStringLiteral("/"));
        QCOMPARE(m.dropTarget("n:sftp://bob@nas.local/srv").value("kind").toString(), QString()); // not mounted
    }

    // the Properties window's favorite button (Arke properties/commands.rs:216 `toggle_favorite`, favorites.rs:57)
    void favoriteFromProperties()
    {
        SidebarModel m(config(), nullptr);
        const QString b = m_home + "/Loli/b";
        QVERIFY(m.favoritePaths().contains(m_home + "/Loli"));
        QVERIFY(m.favoritePaths().contains(m_home + "/Desktop")); // a tile
        QVERIFY(!m.favoritePaths().contains(m_home));             // the home folder is This PC's
        QVERIFY(!m.favoritePaths().contains(b));
        QSignalSpy changed(&m, &SidebarModel::tilesChanged);
        m.setFavorite(b, true);
        QTRY_VERIFY(m.favoritePaths().contains(b));
        QVERIFY(changed.count() > 0);
        m.setFavorite(b, false);
        QTRY_VERIFY(!m.favoritePaths().contains(b));
    }

    // Ctrl+B collapses the sidebar to its column of icons and back; the keyboard in it goes to the file list
    // (Arke rail.rs:242 `toggle_sidebar`, :322-336). The key itself is the window's (Main.qml's CommandKeys runs
    // toggle_sidebar as places.toggleRail()), so this window binds it the same way
    void ctrlBCollapsesAndHandsTheKeys()
    {
        SidebarModel m(config(), nullptr);
        m.setRailed(false);
        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("erabu-icon"), new ThemeIconProvider);
        engine.rootContext()->setContextProperty(QStringLiteral("sidebarModel"), &m);
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR "/components/sidebar")).toString().toUtf8() + R"("
            B.ApplicationWindow {
                id: win
                width: 400; height: 620; visible: true
                property int leaves: 0
                property alias pane: pane
                Row {
                    anchors.fill: parent
                    SidebarPane { id: pane; width: 260; height: parent.height; sidebar: sidebarModel; onLeaveRequested: { win.leaves++; other.forceActiveFocus(); } }
                    Item { id: other; objectName: "other"; width: 140; height: parent.height; focus: true }
                }
                Shortcut { sequence: "Ctrl+B"; onActivated: pane.toggleRail() }
            }
        )", QUrl(QStringLiteral("file:///tst_sidebar_keys.qml")));
        std::unique_ptr<QObject> root(c.create());
        QVERIFY2(root, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *pane = root->property("pane").value<QQuickItem *>();
        QVERIFY(pane);
        QMetaObject::invokeMethod(pane, "focusSidebar");
        const auto inPane = [&] {
            for (QQuickItem *it = window->activeFocusItem(); it; it = it->parentItem())
                if (it == pane)
                    return true;
            return false;
        };
        QTRY_VERIFY(inPane());
        QTest::keyClick(window, Qt::Key_B, Qt::ControlModifier);
        QTRY_VERIFY(m.railed());
        QTRY_COMPARE(root->property("leaves").toInt(), 1);
        QVERIFY(!inPane());
        QTest::keyClick(window, Qt::Key_B, Qt::ControlModifier);
        QTRY_VERIFY(!m.railed());
        QCOMPARE(root->property("leaves").toInt(), 1); // opening does not move the keyboard
    }

    void paneLoadsOnItsOwn()
    {
        SidebarModel m(config(), nullptr);
        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("erabu-icon"), new ThemeIconProvider); // as main.cpp does
        engine.rootContext()->setContextProperty(QStringLiteral("sidebarModel"), &m);
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR "/components/sidebar")).toString().toUtf8() + R"("
            B.ApplicationWindow {
                width: 260; height: 620; visible: true
                color: Theme.background
                function setMode(m) { Theme.mode = m }
                SidebarPane { id: pane; objectName: "pane"; anchors.fill: parent; sidebar: sidebarModel }
            }
        )", QUrl(QStringLiteral("file:///tst_sidebar.qml")));
        std::unique_ptr<QObject> root(c.create());
        QVERIFY2(root, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QQuickItem *content = window->contentItem();
        QTRY_VERIFY(findItem(content, QStringLiteral("heading-favorites")));
        QVERIFY(findItem(content, QStringLiteral("heading-network")));
        QVERIFY(findItem(content, QStringLiteral("network-add")));
        QVERIFY(findItem(content, QStringLiteral("p:/")));
        const QString shots = qEnvironmentVariable("ERABU_SHOT_DIR");
        if (!shots.isEmpty()) {
            for (const char *mode : {"light", "dark"}) {
                QMetaObject::invokeMethod(root.get(), "setMode", Q_ARG(QVariant, QString::fromLatin1(mode)));
                QTest::qWait(200);
                window->grabWindow().save(shots + QStringLiteral("/sidebar-%1.png").arg(QLatin1String(mode)));
            }
        }
    }
};

QTEST_MAIN(TstSidebar)
#include "tst_sidebar.moc"
