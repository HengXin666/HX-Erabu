// Picker's two roles: browsing opens files with their app and keeps the window, picking answers the portal
#include "Picker.h"

#include <QDBusConnection>
#include <QDBusMessage>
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

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_file = m_dir.filePath(QStringLiteral("notes.txt"));
        m_sub = m_dir.filePath(QStringLiteral("sub"));
        QFile f(m_file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QVERIFY(QDir().mkpath(m_sub));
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
