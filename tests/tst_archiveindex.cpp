// Browsing inside an archive: paths through an archive file, folders from flat entry paths, re-decoding names
#include "ArchiveIndex.h"
#include "FolderModel.h"
#include "NaturalSort.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

archive::Entry entry(int index, const QString &path, bool dir = false, QByteArray raw = {})
{
    archive::Entry e;
    e.index = index;
    e.path = path;
    e.isDir = dir;
    e.size = dir ? 0 : 100;
    e.rawPath = std::move(raw);
    return e;
}

QStringList names(const QList<archive::Entry> &entries)
{
    QStringList out;
    for (const archive::Entry &e : entries)
        out.append(e.path + (e.isDir ? QStringLiteral("/") : QString()));
    return out;
}

} // namespace

class TstArchiveIndex : public QObject
{
    Q_OBJECT
private slots:
    void splitPaths()
    {
        QTemporaryDir d;
        QDir().mkpath(d.filePath(QStringLiteral("dl")));
        for (const char *n : {"dl/game.7z", "dl/notes.txt"}) {
            QFile f(d.filePath(QString::fromLatin1(n)));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        const auto isArchive = [](const QString &p) { return p.endsWith(QLatin1String(".7z")); };
        const QString game = d.filePath(QStringLiteral("dl/game.7z"));

        auto root = splitArchivePath(game, isArchive);
        QVERIFY(root);
        QCOMPARE(root->archive, game);
        QCOMPARE(root->inner, QString());

        auto inner = splitArchivePath(game + QStringLiteral("/CG/日本語/"), isArchive);
        QVERIFY(inner);
        QCOMPARE(inner->archive, game);
        QCOMPARE(inner->inner, QStringLiteral("CG/日本語"));

        QVERIFY(!splitArchivePath(d.filePath(QStringLiteral("dl")), isArchive));
        QVERIFY(!splitArchivePath(d.filePath(QStringLiteral("dl/notes.txt/x")), isArchive));
        QVERIFY(!splitArchivePath(d.filePath(QStringLiteral("dl/missing/x")), isArchive));
    }

    void foldersFromFlatPaths()
    {
        ArchiveIndex idx;
        // streamed in two batches, no entry for "CG" or "CG/sub", "bgm" listed after its child
        idx.add({entry(0, QStringLiteral("CG/sub/a.png")), entry(1, QStringLiteral("readme.txt"))});
        QCOMPARE(names(idx.children({})), (QStringList{QStringLiteral("CG/"), QStringLiteral("readme.txt")}));
        idx.add({entry(2, QStringLiteral("bgm/01.ogg")), entry(3, QStringLiteral("bgm/"), true), entry(4, QStringLiteral("CG/b.png"))});
        QCOMPARE(names(idx.children({})), (QStringList{QStringLiteral("CG/"), QStringLiteral("readme.txt"), QStringLiteral("bgm/")}));
        QCOMPARE(names(idx.children(QStringLiteral("CG"))), (QStringList{QStringLiteral("CG/sub/"), QStringLiteral("CG/b.png")}));
        QCOMPARE(names(idx.children(QStringLiteral("/CG/sub/"))), QStringList{QStringLiteral("CG/sub/a.png")});
        QCOMPARE(idx.file(QStringLiteral("bgm"))->index, 3); // the real entry replaced the made-up folder
        QCOMPARE(idx.file(QStringLiteral("CG"))->index, -1);
        QVERIFY(idx.isDir(QStringLiteral("CG/sub")));
        QVERIFY(idx.isDir({}));
        QVERIFY(!idx.isDir(QStringLiteral("readme.txt")));
        QCOMPARE(idx.file(QStringLiteral("CG/b.png"))->index, 4);
        QVERIFY(!idx.file(QStringLiteral("nope")));
    }

    void escapingPathsAreNotShown()
    {
        ArchiveIndex idx;
        idx.add({entry(0, QStringLiteral("../evil.sh")), entry(1, QStringLiteral("/abs/ok.txt")), entry(2, QStringLiteral("."))});
        QCOMPARE(names(idx.children({})), QStringList{QStringLiteral("abs/")});
        QCOMPARE(names(idx.children(QStringLiteral("abs"))), QStringList{QStringLiteral("abs/ok.txt")});
    }

    void redecodeKeepsIndexes()
    {
        ArchiveIndex idx;
        idx.add({entry(0, QStringLiteral("ÉQ/a.txt"), false, QByteArray("\x83\x51/a.txt")), entry(1, QStringLiteral("plain.txt"))});
        QVERIFY(idx.anyRaw());
        idx.redecode([](const QByteArray &raw) { return raw == "\x83\x51/a.txt" ? QStringLiteral("ゲ/a.txt") : QString::fromUtf8(raw); });
        QCOMPARE(names(idx.children({})), (QStringList{QStringLiteral("ゲ/"), QStringLiteral("plain.txt")}));
        QCOMPARE(idx.file(QStringLiteral("ゲ/a.txt"))->index, 0);
        QVERIFY(!idx.file(QStringLiteral("ÉQ/a.txt")));
    }

    void folderModelShowsAnArchiveFolder()
    {
        FolderModel m;
        QSignalSpy listed(&m, &FolderModel::listed);
        auto make = [](const QString &name, bool dir, bool locked) {
            Entry e;
            e.name = name;
            e.key = naturalSortKey(name);
            e.isDir = dir;
            e.size = dir ? 0 : 200;
            e.packed = dir ? -1 : 50;
            e.statted = true;
            e.locked = locked;
            return e;
        };
        m.showEntries(QStringLiteral("/nonexistent/game.7z/CG"), {make(QStringLiteral("b.png"), false, true)}, true);
        QCOMPARE(m.folder(), QStringLiteral("/nonexistent/game.7z/CG"));
        QTRY_COMPARE(m.rowCount(), 1);
        QVERIFY(m.loading());
        QCOMPARE(listed.count(), 0);

        m.showEntries(QStringLiteral("/nonexistent/game.7z/CG"),
                      {make(QStringLiteral("b.png"), false, true), make(QStringLiteral("sub"), true, false)}, false);
        QTRY_COMPARE(m.rowCount(), 2);
        QTRY_VERIFY(!m.loading());
        QCOMPARE(listed.count(), 1);
        QCOMPARE(m.get(0).value(QStringLiteral("name")).toString(), QStringLiteral("sub")); // folders first
        QCOMPARE(m.get(1).value(QStringLiteral("path")).toString(), QStringLiteral("/nonexistent/game.7z/CG/b.png"));
        QCOMPARE(m.get(1).value(QStringLiteral("ratioText")).toString(), QStringLiteral("25%"));
        QVERIFY(!m.get(1).value(QStringLiteral("packedText")).toString().isEmpty());
        QVERIFY(m.get(1).value(QStringLiteral("locked")).toBool());
        QVERIFY(m.get(1).value(QStringLiteral("icon")).toString().endsWith(QLatin1String("object-locked")));
        QCOMPARE(m.get(1).value(QStringLiteral("mime")).toString(), QStringLiteral("image/png"));
        QVERIFY(m.get(1).value(QStringLiteral("compact")).toBool()); // no thumbnail from a path that is not on disk

        // the lock comes off in place: a data change, no reset
        QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&m, &QAbstractItemModel::dataChanged);
        m.showEntries(QStringLiteral("/nonexistent/game.7z/CG"),
                      {make(QStringLiteral("b.png"), false, false), make(QStringLiteral("sub"), true, false)}, false);
        QTRY_VERIFY(changed.count() > 0);
        QCOMPARE(reset.count(), 0);
        QVERIFY(!m.get(1).value(QStringLiteral("locked")).toBool());

        m.setFilterText(QStringLiteral("b."));
        QTRY_COMPARE(m.rowCount(), 1);

        // back on disk: a real listing again
        QTemporaryDir d;
        QFile f(d.filePath(QStringLiteral("x.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        m.setFolder(d.path());
        QTRY_COMPARE(m.rowCount(), 1);
        QTRY_VERIFY(!m.loading());
        QCOMPARE(m.get(0).value(QStringLiteral("name")).toString(), QStringLiteral("x.txt"));
    }
};

QTEST_GUILESS_MAIN(TstArchiveIndex)
#include "tst_archiveindex.moc"
