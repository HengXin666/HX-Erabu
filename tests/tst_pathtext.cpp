// Recent locations as the path bar's menu shows them, with Arke's own cases (crates/app/src/explorer/path_bar.rs
// tests a_long_location_keeps_its_drive_and_its_last_folders, the_last_folder_stays_readable_even_when_it_is_long),
// and the store keeping them newest first, each once, at most 50
#include "PathText.h"
#include "ViewStore.h"

#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

class TstPathText : public QObject
{
    Q_OBJECT
private slots:
    void aLongLocationKeepsItsDriveAndItsLastFolders()
    {
        QCOMPARE(elidePath(QStringLiteral(R"(D:\Projects\Reports)"), 30), QString());
        QCOMPARE(elidePath(QStringLiteral(R"(D:\Projects\Reports\2026\Quarterly\Final)"), 30),
                 QStringLiteral(R"(D:\…\2026\Quarterly\Final)"));
        QCOMPARE(elidePath(QStringLiteral("/home/user/projects/arke/crates/app"), 20), QStringLiteral("/home/…/crates/app"));
        QCOMPARE(elidePath(QStringLiteral(R"(\\server\share\a\b\c\d\e\f)"), 20), QStringLiteral(R"(\\server\…\b\c\d\e\f)"));
    }

    void theLastFolderStaysReadableEvenWhenItIsLong()
    {
        const QString longName(60, QLatin1Char('x'));
        const QString shortText = elidePath(QStringLiteral(R"(D:\a\b\)") + longName, 30);
        QVERIFY2(shortText.startsWith(QStringLiteral(R"(D:\…\)")), qPrintable(shortText));
        QVERIFY2(shortText.endsWith(longName.right(8)), qPrintable(shortText));
        QVERIFY2(textColumns(shortText) <= 30, qPrintable(shortText));
        const QString two = elidePath(QStringLiteral(R"(C:\a-folder-with-a-long-name)"), 12);
        QVERIFY2(two.contains(QChar(0x2026)) && textColumns(two) <= 12, qPrintable(two));
    }

    void wideCharactersTakeTwoColumns()
    {
        QCOMPARE(textColumns(QStringLiteral("下载")), 4);
        QCOMPARE(textColumns(QStringLiteral("ab")), 2);
        const QString cjk = QStringLiteral("/home/hx/资料/工作/二〇二六年第四季度/报告/最终版本合集");
        const QString s = elidePath(cjk, recentColumns);
        QVERIFY2(!s.isEmpty() && textColumns(s) <= recentColumns + 2, qPrintable(s));
        QVERIFY(s.startsWith(QStringLiteral("/home/…/")));
    }

    void recentLocationsAreNewestFirstEachOnce()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("views.json"));
        {
            ViewStore s(file);
            QVERIFY(s.rememberLocation(QStringLiteral("/a")));
            QVERIFY(s.rememberLocation(QStringLiteral("/b")));
            QVERIFY(!s.rememberLocation(QStringLiteral("/b"))); // first already
            QVERIFY(s.rememberLocation(QStringLiteral("/a")));
            QCOMPARE(s.recentLocations(), (QStringList{"/a", "/b"}));
            for (int i = 0; i < ViewStore::maxRecent + 5; ++i)
                s.rememberLocation(QStringLiteral("/f%1").arg(i));
            QCOMPARE(s.recentLocations().size(), ViewStore::maxRecent);
            QCOMPARE(s.recentLocations().constFirst(), QStringLiteral("/f%1").arg(ViewStore::maxRecent + 4));
            QVERIFY(s.save());
        }
        ViewStore again(file);
        QCOMPARE(again.recentLocations().size(), ViewStore::maxRecent);
        again.clearRecentLocations();
        QVERIFY(again.recentLocations().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstPathText)
#include "tst_pathtext.moc"
