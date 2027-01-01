// ListText: the texts the file list writes, as Arke words them (dates, sizes, counts, types, groups, status row)
#include "ListText.h"

#include <QTest>

using namespace erabu;
using namespace erabu::listtext;

class TstListText : public QObject
{
    Q_OBJECT
private slots:
    void shortTimes()
    {
        const QDateTime now(QDate(2026, 4, 15), QTime(18, 0));
        QCOMPARE(shortTime(QDateTime(QDate(2026, 4, 15), QTime(17, 40)), now), QStringLiteral("今天 17:40"));
        QCOMPARE(shortTime(QDateTime(QDate(2026, 4, 14), QTime(9, 5)), now), QStringLiteral("昨天 09:05"));
        QCOMPARE(shortTime(QDateTime(QDate(2026, 4, 12), QTime(9, 5)), now), QStringLiteral("4月12日"));
        QCOMPARE(shortTime(QDateTime(QDate(2025, 4, 12), QTime(9, 5)), now), QStringLiteral("2025/4/12"));
        QCOMPARE(shortTime(QDateTime(), now), QString());
        QCOMPARE(fullTime(QDateTime(QDate(2026, 4, 12), QTime(17, 40))), QStringLiteral("2026-04-12 17:40"));
    }

    void sizesAndCounts()
    {
        QCOMPARE(size(0), QStringLiteral("0 B"));
        QCOMPARE(size(431), QStringLiteral("431 B"));
        QCOMPARE(size(1843), QStringLiteral("1.8 KB"));
        QCOMPARE(size(17 * 1024), QStringLiteral("17 KB"));
        QCOMPARE(size(-5), QStringLiteral("0 B"));
        QCOMPARE(count(7), QStringLiteral("7"));
        QCOMPARE(count(12345), QStringLiteral("12,345"));
        QCOMPARE(count(1234567), QStringLiteral("1,234,567"));
    }

    void typesAndExtensions()
    {
        QCOMPARE(typeLabel(QStringLiteral("a"), true, false), QStringLiteral("文件夹"));
        QCOMPARE(typeLabel(QStringLiteral("a"), true, true), QStringLiteral("文件夹快捷方式"));
        QCOMPARE(typeLabel(QStringLiteral("Makefile"), false, false), QStringLiteral("文件"));
        QCOMPARE(typeLabel(QStringLiteral("a.PNG"), false, false), QStringLiteral("PNG 图像"));
        QCOMPARE(typeLabel(QStringLiteral("go.mod"), false, false), QStringLiteral("文本文档"));
        QCOMPARE(typeLabel(QStringLiteral("x.zzqqx"), false, false), QStringLiteral("ZZQQX 文件"));
        QCOMPARE(extension(QStringLiteral("a.JPG"), false), QStringLiteral(".JPG"));
        QCOMPARE(extension(QStringLiteral(".gitignore"), false), QString());
        QCOMPARE(extension(QStringLiteral("dir.d"), true), QString());
        QCOMPARE(extensionKey(QStringLiteral("a.tar.GZ"), false), QStringLiteral("gz"));
        QCOMPARE(permissions(0755), QStringLiteral("rwxr-xr-x"));
        QCOMPARE(permissions(01777), QStringLiteral("rwxrwxrwt"));
        QCOMPARE(permissions(04644), QStringLiteral("rwSr--r--"));
    }

    void dateGroups()
    {
        const QDateTime now(QDate(2026, 4, 15), QTime(12, 0)); // a Wednesday
        auto label = [&](QDate d) { return dateGroup(QDateTime(d, QTime(8, 0)), now).label; };
        QCOMPARE(label(QDate(2026, 4, 15)), QStringLiteral("今天"));
        QCOMPARE(label(QDate(2026, 4, 14)), QStringLiteral("昨天"));
        QCOMPARE(label(QDate(2026, 4, 13)), QStringLiteral("本周早些时候"));
        QCOMPARE(label(QDate(2026, 4, 8)), QStringLiteral("上周"));
        QCOMPARE(label(QDate(2026, 4, 2)), QStringLiteral("本月早些时候"));
        QCOMPARE(label(QDate(2026, 3, 2)), QStringLiteral("上个月"));
        QCOMPARE(label(QDate(2026, 1, 2)), QStringLiteral("今年早些时候"));
        QCOMPARE(label(QDate(2024, 1, 2)), QStringLiteral("2024年"));
        QCOMPARE(label(QDate(2026, 5, 2)), QStringLiteral("未来"));
        QCOMPARE(dateGroup(QDateTime(), now).label, QStringLiteral("未知"));
        // newer groups rank higher
        QVERIFY(dateGroup(QDateTime(QDate(2026, 4, 15), QTime()), now).rank > dateGroup(QDateTime(QDate(2026, 4, 14), QTime()), now).rank);
        QVERIFY(dateGroup(QDateTime(QDate(2025, 1, 1), QTime()), now).rank > dateGroup(QDateTime(QDate(2024, 1, 1), QTime()), now).rank);
    }

    void sizeAndNameGroups()
    {
        QCOMPARE(sizeGroup(0).label, QStringLiteral("空（0 KB）"));
        QCOMPARE(sizeGroup(1000).label, QStringLiteral("微小（0 – 16 KB）"));
        QCOMPARE(sizeGroup(100 * 1024).label, QStringLiteral("小（16 KB – 1 MB）"));
        QCOMPARE(sizeGroup(5ll << 30).label, QStringLiteral("巨大（超过 4 GB）"));
        QCOMPARE(nameGroup(QStringLiteral("apple")).label, QStringLiteral("A"));
        QCOMPARE(nameGroup(QStringLiteral("Zed")).label, QStringLiteral("Z"));
        QCOMPARE(nameGroup(QStringLiteral("7up")).label, QStringLiteral("0–9"));
        QCOMPARE(nameGroup(QStringLiteral("ｂ全角")).label, QStringLiteral("B"));
        // a Chinese name by its pinyin initial, Simplified and Traditional alike (groups.rs:1268, views.rs:1700-1740)
        QCOMPARE(nameGroup(QStringLiteral("报告.docx")).label, QStringLiteral("B"));
        QCOMPARE(nameGroup(QStringLiteral("報表.xlsx")).label, QStringLiteral("B"));
        QCOMPARE(nameGroup(QStringLiteral("中文")).label, QStringLiteral("Z"));
        QCOMPARE(nameGroup(QStringLiteral("银行")).label, QStringLiteral("Y"));
        QCOMPARE(nameGroup(QStringLiteral("ファイル.txt")).label, QStringLiteral("其他"));
        QCOMPARE(nameRank(QStringLiteral("報")), nameRank(QStringLiteral("banana")));
        QVERIFY(nameGroup(QStringLiteral("1")).rank < nameGroup(QStringLiteral("a")).rank);
    }

    void statusRow()
    {
        FolderInfo f;
        f.listed = f.shown = 16;
        QCOMPARE(folderInfo(f), QStringLiteral("16 个项目"));
        f.filtering = true;
        f.shown = 3;
        f.hidden = 2;
        f.hiddenKey = QStringLiteral("Ctrl+H");
        QCOMPARE(folderInfo(f), QStringLiteral("匹配 3 个，共 16 个项目 · 另有 2 个隐藏项（Ctrl+H 显示）"));
        f = {};
        f.listed = f.shown = 2;
        f.totalShown = true;
        f.totalFiles = 17 * 1024;
        f.hasFolders = true;
        f.totalState = 1;
        QCOMPARE(folderInfo(f), QStringLiteral("2 个项目 · 文件共 17 KB · 正在计算…"));
        f.totalState = 2;
        f.total = 20 * 1024;
        QCOMPARE(folderInfo(f), QStringLiteral("2 个项目 · 文件共 17 KB · 含子文件夹共 20 KB"));
        FolderInfo loading;
        loading.loading = true;
        QCOMPARE(folderInfo(loading), QString());

        const QDateTime now(QDate(2026, 4, 15), QTime(18, 0));
        SelectionInfo s;
        QCOMPARE(selectionInfo(s, now), QString());
        s.count = 1;
        s.bytes = 17 * 1024;
        s.modified = QDateTime(QDate(2026, 4, 14), QTime(10, 37));
        s.created = QDateTime(QDate(2026, 4, 15), QTime(17, 54));
        QCOMPARE(selectionInfo(s, now), QStringLiteral("已选择 1 个 · 17 KB · 修改于 昨天 10:37 · 创建于 今天 17:54"));
        s = {};
        s.count = 3;
        s.bytes = 431;
        s.unsized = 2;
        QCOMPARE(selectionInfo(s, now), QStringLiteral("已选择 3 个 · 431 B（不含 2 个文件夹）"));
    }
};

QTEST_GUILESS_MAIN(TstListText)
#include "tst_listtext.moc"
