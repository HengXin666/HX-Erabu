// Changing a zip in place (ZipEdit.h, Arke crates/core/src/archive/edit.rs) and the names compressing gives
// (ArchiveNames.h, Arke explorer/menu/archive.rs zip_stem_for_targets): each change is one rewrite that keeps what it
// does not touch, a file changed since it was listed is refused, what cannot be changed says why
#include "ArchiveNames.h"
#include "ZipEdit.h"
#include "archive/ArchiveEngine.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QStringList listing(const QString &zip)
{
    QProcess p;
    p.start(archive::sevenZipPath(), {QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-ba"), zip});
    p.waitForFinished(-1);
    QStringList out;
    for (const QString &line : QString::fromUtf8(p.readAllStandardOutput()).split(u'\n'))
        if (line.startsWith(QLatin1String("Path = ")))
            out.append(line.mid(7).trimmed());
    out.sort();
    return out;
}

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

} // namespace

class TstZipEdit : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_zip;

    void makeZip()
    {
        const QString src = m_dir.filePath(QStringLiteral("src"));
        QDir(src).removeRecursively();
        write(src + QStringLiteral("/a.txt"), "a");
        write(src + QStringLiteral("/d/b.txt"), "b");
        write(src + QStringLiteral("/d/e/c.txt"), "c");
        QFile::remove(m_zip);
        QProcess p;
        p.setWorkingDirectory(src);
        p.start(archive::sevenZipPath(), {QStringLiteral("a"), QStringLiteral("-tzip"), m_zip, QStringLiteral("a.txt"), QStringLiteral("d")});
        QVERIFY(p.waitForFinished(-1) && p.exitCode() == 0);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_zip = m_dir.filePath(QStringLiteral("t.zip"));
    }

    void namesForCompressing()
    {
        const QString dir = QStringLiteral("/home/u/trip");
        // one item: its own name, a file without its extension, a folder whole (a dot in it is no extension)
        QCOMPARE(zipStemForTargets(dir, {{dir + QStringLiteral("/report.docx"), false}}), QStringLiteral("report"));
        QCOMPARE(zipStemForTargets(dir, {{dir + QStringLiteral("/v1.2"), true}}), QStringLiteral("v1.2"));
        // several in the folder shown: the folder's name (#409)
        QCOMPARE(zipStemForTargets(dir, {{dir + QStringLiteral("/a.jpg"), false}, {dir + QStringLiteral("/b.jpg"), false}}),
                 QStringLiteral("trip"));
        // one name in several formats keeps it
        QCOMPARE(zipStemForTargets(dir, {{dir + QStringLiteral("/p.jpg"), false}, {dir + QStringLiteral("/P.raw"), false}}),
                 QStringLiteral("p"));
        // from other folders, or a root: the first item's name
        QCOMPARE(zipStemForTargets(dir, {{QStringLiteral("/x/a.txt"), false}, {dir + QStringLiteral("/b.txt"), false}}),
                 QStringLiteral("a"));
        QCOMPARE(zipStemForTargets(QStringLiteral("/"), {{QStringLiteral("/a.txt"), false}, {QStringLiteral("/b.txt"), false}}),
                 QStringLiteral("a"));
    }

    void whatCannotBeChanged()
    {
        using zipedit::Unchangeable;
        QCOMPARE(zipedit::byName(QStringLiteral("a.zip")), Unchangeable::None);
        QCOMPARE(zipedit::byName(QStringLiteral("a.7z")), Unchangeable::Format);
        QCOMPARE(zipedit::byName(QStringLiteral("a.zip.001")), Unchangeable::Split);
        QCOMPARE(zipedit::byName(QStringLiteral("a.z01")), Unchangeable::Split);
        QVERIFY(zipedit::reason(Unchangeable::Format).startsWith(QStringLiteral("只有 zip 文件可以更改")));
        QVERIFY(zipedit::reason(Unchangeable::None).isEmpty());
        // a zip under another name (the engine finds it by its bytes) is not changed in place
        if (archive::sevenZipPath().isEmpty())
            return;
        makeZip();
        const QString clip = m_dir.filePath(QStringLiteral("clip.mp4"));
        QFile::remove(clip);
        QVERIFY(QFile::copy(m_zip, clip));
        QCOMPARE(zipedit::of(archive::detect(m_zip)), Unchangeable::None);
        QCOMPARE(zipedit::of(archive::detect(clip)), Unchangeable::Program);
    }

    void changesInOneRewrite()
    {
        if (archive::sevenZipPath().isEmpty())
            QSKIP("no 7zz");
        makeZip();
        write(m_dir.filePath(QStringLiteral("in/new.txt")), "new");
        write(m_dir.filePath(QStringLiteral("in/tree/x.txt")), "x");
        QFile::link(m_dir.filePath(QStringLiteral("in/new.txt")), m_dir.filePath(QStringLiteral("in/tree/link")));
        const zipedit::Summary s = zipedit::change(
            m_zip,
            {zipedit::Change::remove(QStringLiteral("a.txt")), zipedit::Change::move(QStringLiteral("d"), QStringLiteral("dd")),
             zipedit::Change::newFolder(QStringLiteral("dd/empty")),
             zipedit::Change::add(m_dir.filePath(QStringLiteral("in/new.txt")), QStringLiteral("dd/new.txt")),
             zipedit::Change::add(m_dir.filePath(QStringLiteral("in/tree")), QStringLiteral("tree"))},
            zipedit::Stamp::of(m_zip));
        QVERIFY2(s.ok, qPrintable(s.error));
        QCOMPARE(listing(m_zip), (QStringList{QStringLiteral("dd"), QStringLiteral("dd/b.txt"), QStringLiteral("dd/e"),
                                              QStringLiteral("dd/e/c.txt"), QStringLiteral("dd/empty"), QStringLiteral("dd/new.txt"),
                                              QStringLiteral("tree"), QStringLiteral("tree/x.txt")}));
        // the link is left out, and said
        QCOMPARE(s.skipped, QStringList{m_dir.filePath(QStringLiteral("in/tree/link"))});
        // no copy or stage left beside it
        QCOMPARE(QDir(m_dir.path()).entryList(QDir::Hidden | QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).filter(QStringLiteral(".")).filter(QStringLiteral("hx-erabu")),
                 QStringList());
    }

    void refusesAChangedFile()
    {
        if (archive::sevenZipPath().isEmpty())
            QSKIP("no 7zz");
        makeZip();
        const zipedit::Stamp listed = zipedit::Stamp::of(m_zip);
        QTest::qWait(20);
        QFile f(m_zip);
        QVERIFY(f.open(QIODevice::Append));
        f.write("x");
        f.close();
        const QByteArray before = [this] { QFile g(m_zip); g.open(QIODevice::ReadOnly); return g.readAll(); }();
        const zipedit::Summary s = zipedit::change(m_zip, {zipedit::Change::remove(QStringLiteral("a.txt"))}, listed);
        QVERIFY(!s.ok);
        QVERIFY2(s.error.contains(QStringLiteral("在打开之后被更改过")), qPrintable(s.error));
        QFile g(m_zip);
        QVERIFY(g.open(QIODevice::ReadOnly));
        QCOMPARE(g.readAll(), before);
    }

    void aFailureLeavesTheOriginal()
    {
        if (archive::sevenZipPath().isEmpty())
            QSKIP("no 7zz");
        makeZip();
        const QStringList before = listing(m_zip);
        // the first change is fine, the second cannot be done: nothing changes
        const zipedit::Summary s = zipedit::change(m_zip,
                                                   {zipedit::Change::remove(QStringLiteral("a.txt")),
                                                    zipedit::Change::move(QStringLiteral("d"), QStringLiteral("d/inner"))},
                                                   zipedit::Stamp::of(m_zip));
        QVERIFY(!s.ok);
        QVERIFY2(s.error.contains(QStringLiteral("移到它自己里面")), qPrintable(s.error));
        QCOMPARE(listing(m_zip), before);
    }
    void clashes()
    {
        if (archive::sevenZipPath().isEmpty())
            QSKIP("no 7zz");
        // Arke edit.rs Clash: Fail changes nothing, Skip keeps the item there, Replace replaces files, folders merge
        makeZip();
        write(m_dir.filePath(QStringLiteral("cl/a.txt")), "new a");
        write(m_dir.filePath(QStringLiteral("cl/d/b.txt")), "new b");
        write(m_dir.filePath(QStringLiteral("cl/d/z.txt")), "z");
        const QStringList before = listing(m_zip);
        zipedit::Summary s = zipedit::change(m_zip, {zipedit::Change::add(m_dir.filePath(QStringLiteral("cl/a.txt")), QStringLiteral("A.txt"))},
                                             zipedit::Stamp::of(m_zip));
        QVERIFY(!s.ok);
        QVERIFY2(s.error.contains(QStringLiteral("已存在")), qPrintable(s.error));
        QCOMPARE(listing(m_zip), before);

        // Skip: d/b.txt stays, d/z.txt goes in beside it
        s = zipedit::change(m_zip, {zipedit::Change::add(m_dir.filePath(QStringLiteral("cl/d")), QStringLiteral("d"), zipedit::Clash::Skip)},
                            zipedit::Stamp::of(m_zip));
        QVERIFY2(s.ok, qPrintable(s.error));
        QCOMPARE(s.kept, QStringList{QStringLiteral("d/b.txt")});
        QVERIFY(listing(m_zip).contains(QStringLiteral("d/z.txt")));
        QCOMPARE(listing(m_zip).count(QStringLiteral("d/b.txt")), 1);

        // Replace: one a.txt, the new one
        s = zipedit::change(m_zip, {zipedit::Change::add(m_dir.filePath(QStringLiteral("cl/a.txt")), QStringLiteral("a.txt"), zipedit::Clash::Replace)},
                            zipedit::Stamp::of(m_zip));
        QVERIFY2(s.ok, qPrintable(s.error));
        QCOMPARE(listing(m_zip).count(QStringLiteral("a.txt")), 1);
        QProcess p;
        p.start(archive::sevenZipPath(), {QStringLiteral("e"), QStringLiteral("-so"), m_zip, QStringLiteral("a.txt")});
        p.waitForFinished(-1);
        QCOMPARE(p.readAllStandardOutput(), QByteArray("new a"));

        // a folder is never replaced by a file
        s = zipedit::change(m_zip, {zipedit::Change::add(m_dir.filePath(QStringLiteral("cl/a.txt")), QStringLiteral("d"), zipedit::Clash::Replace)},
                            zipedit::Stamp::of(m_zip));
        QVERIFY(!s.ok);

        // a move onto a file: Skip keeps both where they are, Replace takes its place
        s = zipedit::change(m_zip, {zipedit::Change::move(QStringLiteral("a.txt"), QStringLiteral("d/b.txt"), zipedit::Clash::Skip)},
                            zipedit::Stamp::of(m_zip));
        QVERIFY2(s.ok, qPrintable(s.error));
        QVERIFY(listing(m_zip).contains(QStringLiteral("a.txt")));
        s = zipedit::change(m_zip, {zipedit::Change::move(QStringLiteral("a.txt"), QStringLiteral("d/b.txt"), zipedit::Clash::Replace)},
                            zipedit::Stamp::of(m_zip));
        QVERIFY2(s.ok, qPrintable(s.error));
        QVERIFY(!listing(m_zip).contains(QStringLiteral("a.txt")));
        QCOMPARE(listing(m_zip).count(QStringLiteral("d/b.txt")), 1);
    }
};

QTEST_GUILESS_MAIN(TstZipEdit)
#include "tst_zipedit.moc"
