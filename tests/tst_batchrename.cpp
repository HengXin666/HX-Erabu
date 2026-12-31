// Batch rename: find / replace (text, regex with groups, case), numbering with "#" runs and {name}, letter case,
// extensions kept (double ones whole), and the plan's checks: invalid names, the same new name twice, a name
// taken by a file outside the batch, swaps within the batch allowed
#include "BatchRename.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

class TstBatchRename : public QObject
{
    Q_OBJECT

    static RenameRule replace(const QString &find, const QString &with, bool regex = false)
    {
        RenameRule r;
        r.find = find;
        r.replace = with;
        r.regex = regex;
        return r;
    }
    static void touch(const QString &path)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
    }

private slots:
    void split()
    {
        QString b, e;
        splitName(QStringLiteral("a.tar.gz"), false, &b, &e);
        QCOMPARE(b, QStringLiteral("a"));
        QCOMPARE(e, QStringLiteral(".tar.gz"));
        splitName(QStringLiteral(".bashrc"), false, &b, &e);
        QCOMPARE(b, QStringLiteral(".bashrc"));
        QVERIFY(e.isEmpty());
        splitName(QStringLiteral("v1.2"), true, &b, &e); // folders have no extension
        QCOMPARE(b, QStringLiteral("v1.2"));
    }

    void replaceText()
    {
        QCOMPARE(renamed(QStringLiteral("IMG_0412.JPG"), false, 0, replace(QStringLiteral("img_"), QStringLiteral("东京-"))),
                 QStringLiteral("东京-0412.JPG"));
        RenameRule cs = replace(QStringLiteral("img"), QStringLiteral("x"));
        cs.matchCase = true;
        QCOMPARE(renamed(QStringLiteral("IMG_img.jpg"), false, 0, cs), QStringLiteral("IMG_x.jpg"));
        // the extension is left alone unless asked
        QCOMPARE(renamed(QStringLiteral("a.jpg"), false, 0, replace(QStringLiteral("jpg"), QStringLiteral("png"))), QStringLiteral("a.jpg"));
        RenameRule ext = replace(QStringLiteral(".jpeg"), QStringLiteral(".jpg"));
        ext.includeExtension = true;
        QCOMPARE(renamed(QStringLiteral("a.jpeg"), false, 0, ext), QStringLiteral("a.jpg"));
    }

    void replaceRegex()
    {
        const RenameRule r = replace(QStringLiteral("^(\\d{4})-(\\d{2})"), QStringLiteral("\\2.\\1"), true);
        QCOMPARE(renamed(QStringLiteral("2026-12 旅行.md"), false, 0, r), QStringLiteral("12.2026 旅行.md"));
        QString err;
        renamed(QStringLiteral("a"), false, 0, replace(QStringLiteral("(("), QString(), true), &err);
        QVERIFY(!err.isEmpty());
        QTemporaryDir d;
        touch(d.filePath(QStringLiteral("a")));
        const RenamePlan p = planRenames({d.filePath(QStringLiteral("a"))}, replace(QStringLiteral("(("), QString(), true));
        QVERIFY(!p.error.isEmpty());
        QVERIFY(!p.runnable());
    }

    void number()
    {
        RenameRule r;
        r.mode = RenameRule::Mode::Number;
        r.pattern = QStringLiteral("旅行_###");
        r.start = 9;
        QCOMPARE(renamed(QStringLiteral("x.JPG"), false, 0, r), QStringLiteral("旅行_009.JPG"));
        QCOMPARE(renamed(QStringLiteral("y.tar.gz"), false, 2, r), QStringLiteral("旅行_011.tar.gz"));
        r.pattern = QStringLiteral("{name} (#)");
        r.step = 10;
        QCOMPARE(renamed(QStringLiteral("a.txt"), false, 1, r), QStringLiteral("a (19).txt"));
        QCOMPARE(renamed(QStringLiteral("dir.v2"), true, 0, r), QStringLiteral("dir.v2 (9)"));
    }

    void letterCase()
    {
        RenameRule r;
        r.mode = RenameRule::Mode::Case;
        r.letterCase = RenameRule::Case::Upper;
        QCOMPARE(renamed(QStringLiteral("readme.md"), false, 0, r), QStringLiteral("README.md"));
        r.letterCase = RenameRule::Case::Title;
        QCOMPARE(renamed(QStringLiteral("my holiday-photos.JPG"), false, 0, r), QStringLiteral("My Holiday-Photos.JPG"));
        r.letterCase = RenameRule::Case::Lower;
        r.includeExtension = true;
        QCOMPARE(renamed(QStringLiteral("IMG.JPG"), false, 0, r), QStringLiteral("img.jpg"));
    }

    void planChecks()
    {
        QTemporaryDir d;
        for (const char *n : {"a.txt", "b.txt", "c.txt", "keep.txt", "x-a.txt"})
            touch(d.filePath(QString::fromLatin1(n)));
        const QStringList three{d.filePath(QStringLiteral("a.txt")), d.filePath(QStringLiteral("b.txt")), d.filePath(QStringLiteral("c.txt"))};

        // a taken name (x-a.txt is not in the batch) blocks; the others are fine
        RenamePlan p = planRenames(three, replace(QStringLiteral("^"), QStringLiteral("x-"), true));
        QCOMPARE(p.rows.at(0).status, RenameRow::Status::Exists);
        QCOMPARE(p.rows.at(1).status, RenameRow::Status::Ok);
        QCOMPARE(p.rows.at(1).newName, QStringLiteral("x-b.txt"));
        QVERIFY(p.blocked && !p.runnable());

        // two items to one name
        RenameRule same;
        same.mode = RenameRule::Mode::Number;
        same.pattern = QStringLiteral("same");
        p = planRenames(three, same);
        QCOMPARE(p.rows.at(0).status, RenameRow::Status::Duplicate);
        QVERIFY(p.blocked);

        // a name already used by an item that keeps its name
        p = planRenames({d.filePath(QStringLiteral("a.txt")), d.filePath(QStringLiteral("keep.txt"))},
                        replace(QStringLiteral("a"), QStringLiteral("keep")));
        QCOMPARE(p.rows.at(0).status, RenameRow::Status::Duplicate);
        QCOMPARE(p.rows.at(1).status, RenameRow::Status::Unchanged);

        // empty and "/" are invalid
        p = planRenames({d.filePath(QStringLiteral("a.txt"))}, replace(QStringLiteral("a"), QStringLiteral("x/y")));
        QCOMPARE(p.rows.at(0).status, RenameRow::Status::Invalid);
        RenameRule empty = replace(QStringLiteral("a.txt"), QString());
        empty.includeExtension = true;
        QCOMPARE(planRenames({d.filePath(QStringLiteral("a.txt"))}, empty).rows.at(0).status, RenameRow::Status::Invalid);

        // a shift within the batch (a->b, b->c, c->d) is fine: each old name comes free
        RenameRule shift;
        shift.mode = RenameRule::Mode::Number;
        shift.pattern = QStringLiteral("#");
        QStringList nums;
        for (int i = 1; i <= 3; ++i) {
            touch(d.filePath(QString::number(i) + QStringLiteral(".txt")));
            nums << d.filePath(QString::number(i) + QStringLiteral(".txt"));
        }
        shift.start = 2;
        p = planRenames(nums, shift);
        QVERIFY(p.runnable());
        QCOMPARE(p.changed, 3);
        QCOMPARE(p.targets().constLast(), d.filePath(QStringLiteral("4.txt")));
        QCOMPARE(p.sources(), nums);
    }
};

QTEST_GUILESS_MAIN(TstBatchRename)
#include "tst_batchrename.moc"
