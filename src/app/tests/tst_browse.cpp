// Picker's two roles: browsing opens files with their app and keeps the window, picking answers the portal
#include "Picker.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

class TstBrowse : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_file;
    QString m_sub;
    QString m_scene;

    // a window shaped like Main.qml's: a list whose rows take every mouse button, and blank space below it that
    // takes them too, so a side button reaches the history only if the window handles it before its children
    void showScene(Picker &picker, QQuickView &view)
    {
        view.setSource(QUrl::fromLocalFile(m_scene));
        QCOMPARE(view.status(), QQuickView::Ready);
        picker.setWindow(&view);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_file = m_dir.filePath(QStringLiteral("notes.txt"));
        m_sub = m_dir.filePath(QStringLiteral("sub"));
        QFile f(m_file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QVERIFY(QDir().mkpath(m_sub));
        QVERIFY(QDir().mkpath(m_sub + QStringLiteral("/deeper")));
        m_scene = m_dir.filePath(QStringLiteral("scene.qml"));
        QFile qml(m_scene);
        QVERIFY(qml.open(QIODevice::WriteOnly));
        qml.write(R"(import QtQuick
Item {
    id: root
    width: 400; height: 300
    property int clicks: 0
    ListView {
        width: 400; height: 200; model: 20
        delegate: Rectangle {
            width: 400; height: 20
            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: root.clicks++ }
        }
    }
    MouseArea { y: 200; width: 400; height: 100; acceptedButtons: Qt.AllButtons; onClicked: root.clicks++ }
}
)");
    }

    // side buttons (BTN_SIDE / BTN_EXTRA) and the Browser Back / Forward keys walk the history wherever they land, as
    // in Arke (workspace/render.rs, explorer/view.rs mouse_navigation, commands.rs go_back / go_forward)
    void sideButtonsWalkHistory()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        QQuickView view;
        showScene(picker, view);
        picker.browse(m_dir.path());
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        picker.navigate(m_sub);
        picker.navigate(m_sub + QStringLiteral("/deeper"));
        const QPoint onList(200, 50), blank(200, 250);

        QTest::mouseClick(&view, Qt::BackButton, {}, onList);
        QCOMPARE(picker.folder(), m_sub);
        QTest::mouseClick(&view, Qt::BackButton, {}, blank);
        QCOMPARE(picker.folder(), m_dir.path());
        QTest::mouseClick(&view, Qt::ForwardButton, {}, blank);
        QCOMPARE(picker.folder(), m_sub);
        QTest::mouseClick(&view, Qt::ForwardButton, {}, onList);
        QCOMPARE(picker.folder(), m_sub + QStringLiteral("/deeper"));
        QCOMPARE(view.rootObject()->property("clicks").toInt(), 0); // the rows and the blank space never saw them

        // like Arke (#497): a press alone does nothing, the release steps once; a release whose press went to
        // another window does not step
        QTest::mousePress(&view, Qt::BackButton, {}, onList);
        QCOMPARE(picker.folder(), m_sub + QStringLiteral("/deeper"));
        QTest::mouseRelease(&view, Qt::BackButton, {}, onList);
        QCOMPARE(picker.folder(), m_sub);
        QTest::mouseRelease(&view, Qt::ForwardButton, {}, blank);
        QCOMPARE(picker.folder(), m_sub);
        QTest::mouseClick(&view, Qt::ForwardButton, {}, blank);
        QCOMPARE(picker.folder(), m_sub + QStringLiteral("/deeper"));

        QTest::keyClick(&view, Qt::Key_Back);
        QCOMPARE(picker.folder(), m_sub);
        QTest::keyClick(&view, Qt::Key_Forward);
        QCOMPARE(picker.folder(), m_sub + QStringLiteral("/deeper"));

        QTest::mouseClick(&view, Qt::LeftButton, {}, onList); // other buttons still reach the view
        QCOMPARE(view.rootObject()->property("clicks").toInt(), 1);
        QCOMPARE(picker.folder(), m_sub + QStringLiteral("/deeper"));
        picker.reject();
    }

    // the file chooser (a portal request) walks its history the same way
    void sideButtonsWhilePicking()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        QQuickView view;
        showScene(picker, view);
        PickRequest req;
        req.currentFolder = m_dir.path();
        picker.begin(9, req);
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        picker.navigate(m_sub);

        QTest::mouseClick(&view, Qt::BackButton, {}, QPoint(200, 250));
        QCOMPARE(picker.folder(), m_dir.path());
        QTest::mouseClick(&view, Qt::ForwardButton, {}, QPoint(200, 50));
        QCOMPARE(picker.folder(), m_sub);
        picker.reject();
    }

    void browseOpensFilesAndStays()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        QList<QUrl> opened;
        picker.setOpener([&](const QUrl &u) { opened.append(u); return true; });
        QSignalSpy finished(&picker, &PickerHost::finished);
        picker.browse(m_dir.path());
        QVERIFY(picker.browsing());
        QVERIFY(picker.active());
        QVERIFY(!picker.busy()); // a browse window never blocks portal calls
        QVERIFY(picker.multiple());
        QCOMPARE(picker.folder(), m_dir.path());

        QCOMPARE(picker.accept({m_file}), QStringLiteral("opened"));
        QCOMPARE(opened, QList<QUrl>{QUrl::fromLocalFile(m_file)});
        QCOMPARE(finished.count(), 0);
        QVERIFY(picker.browsing());

        QCOMPARE(picker.accept({m_sub}), QStringLiteral("navigated"));
        QCOMPARE(picker.folder(), m_sub);
        QCOMPARE(opened.size(), 1);

        picker.reject(); // closing the window ends browsing without a portal answer
        QVERIFY(!picker.browsing());
        QVERIFY(!picker.active());
        QCOMPARE(finished.count(), 0);
    }

    void browseStartsAtFileFolderOrHome()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        picker.browse(m_file);
        QCOMPARE(picker.folder(), m_dir.path());
        picker.reject();
        picker.browse(QString());
        QCOMPARE(picker.folder(), QDir::homePath());
        picker.reject();
    }

    void pickAcceptsInsteadOfOpening()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        int opens = 0;
        picker.setOpener([&](const QUrl &) { ++opens; return true; });
        QSignalSpy finished(&picker, &PickerHost::finished);
        PickRequest req;
        req.currentFolder = m_dir.path();
        picker.begin(7, req);
        QVERIFY(!picker.browsing());
        QCOMPARE(picker.accept({m_file}), QStringLiteral("accepted"));
        QCOMPARE(opens, 0);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toULongLong(), 7u);
        QVERIFY(!picker.active());
    }

    // a share gvfs mounts shows under Network on MountTracker's signal, as in Arke gvfs_devices.rs:323 `watch`
    void aGvfsMountSignalListsTheSharesAgain()
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            QSKIP("no session bus");
        QTemporaryDir runtime;
        QVERIFY(QDir().mkpath(runtime.filePath(QStringLiteral("gvfs"))));
        const QByteArray was = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        const auto listed = [](const Picker &p, const QString &folder) {
            for (const QVariant &v : p.network())
                if (v.toMap().value(QStringLiteral("path")).toString() == folder)
                    return true;
            return false;
        };
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        const QString share = runtime.filePath(QStringLiteral("gvfs/smb-share:server=nas,share=media"));
        QVERIFY(!listed(picker, share));
        QVERIFY(QDir().mkpath(share));
        QTest::qWait(50);
        QVERIFY(!listed(picker, share)); // nothing polls the folder
        QVERIFY(bus.send(QDBusMessage::createSignal(QStringLiteral("/org/gtk/vfs/mounttracker"),
                                                    QStringLiteral("org.gtk.vfs.MountTracker"), QStringLiteral("Mounted"))));
        QTRY_VERIFY(listed(picker, share));
        QVERIFY(QDir().rmdir(share));
        QVERIFY(bus.send(QDBusMessage::createSignal(QStringLiteral("/org/gtk/vfs/mounttracker"),
                                                    QStringLiteral("org.gtk.vfs.MountTracker"), QStringLiteral("Unmounted"))));
        QTRY_VERIFY(!listed(picker, share));
        qputenv("XDG_RUNTIME_DIR", was);
    }
};

QTEST_MAIN(TstBrowse)
#include "tst_browse.moc"
