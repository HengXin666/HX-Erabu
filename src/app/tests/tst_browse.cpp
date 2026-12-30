// Picker's two roles: browsing opens files with their app and keeps the window, picking answers the portal
#include "Picker.h"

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
};

QTEST_MAIN(TstBrowse)
#include "tst_browse.moc"
