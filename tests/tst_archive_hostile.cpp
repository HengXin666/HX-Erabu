// The archive engine against hostile archives: every sample is built here byte by byte (zip) or with libarchive's
// writer (tar), so nothing depends on a tool's refusal to write it. Each case extracts into <case>/out and checks
// that nothing appeared anywhere else under <case>, that the result is reported (not a crash, not a hang) and what
// was skipped. Covers zip-slip variants, links (symbolic, hard, chained, written through), devices and FIFOs, long
// names, duplicate entries, bombs (one entry, lying sizes, nested 42.zip-style), truncated and damaged archives, the
// fuzz regression corpus, a 7zz child that dies or stalls, text that passes for an mtree manifest and the job's limit
// question.
#include "ArchiveEngine.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

#include <archive.h>
#include <archive_entry.h>

#include <sys/stat.h>
#include <sys/sysmacros.h>

using namespace erabu::archive;

namespace {

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

quint32 crc(const QByteArray &data)
{
    quint32 c = 0xFFFFFFFF;
    for (char ch : data) {
        c ^= quint8(ch);
        for (int k = 0; k < 8; ++k)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

// raw deflate of data (qCompress is a 4-byte size + zlib stream: strip the zlib header and the adler32)
QByteArray deflate(const QByteArray &data)
{
    const QByteArray z = qCompress(data, 9);
    return z.mid(4 + 2, z.size() - 4 - 2 - 4);
}

// a .gz member: header (no name), raw deflate, crc32 and size
QByteArray gzip(const QByteArray &data)
{
    QByteArray out("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x03", 10);
    out += deflate(data);
    const quint32 c = crc(data), n = quint32(data.size());
    for (int i = 0; i < 4; ++i)
        out += char((c >> (8 * i)) & 0xFF);
    for (int i = 0; i < 4; ++i)
        out += char((n >> (8 * i)) & 0xFF);
    return out;
}

struct ZipItem {
    QByteArray name;
    QByteArray data;
    bool deflated = false;
    qint64 claimedSize = -1; // lie about the uncompressed size in both headers
};

// A zip with names exactly as given (no UTF-8 flag) and optional lies
QByteArray rawZip(const QList<ZipItem> &items)
{
    QByteArray out, cd;
    auto u16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xFF)).append(char(v >> 8)); };
    auto u32 = [&](QByteArray &b, quint32 v) { u16(b, quint16(v)); u16(b, quint16(v >> 16)); };
    for (const ZipItem &it : items) {
        const QByteArray body = it.deflated ? deflate(it.data) : it.data;
        const quint32 c = crc(it.data);
        const quint32 size = quint32(it.claimedSize >= 0 ? it.claimedSize : it.data.size());
        const quint16 method = it.deflated ? 8 : 0;
        const quint32 off = quint32(out.size());
        u32(out, 0x04034b50); u16(out, 20); u16(out, 0); u16(out, method); u16(out, 0); u16(out, 0x21);
        u32(out, c); u32(out, quint32(body.size())); u32(out, size); u16(out, quint16(it.name.size())); u16(out, 0);
        out += it.name + body;
        u32(cd, 0x02014b50); u16(cd, 20); u16(cd, 20); u16(cd, 0); u16(cd, method); u16(cd, 0); u16(cd, 0x21);
        u32(cd, c); u32(cd, quint32(body.size())); u32(cd, size); u16(cd, quint16(it.name.size()));
        u16(cd, 0); u16(cd, 0); u16(cd, 0); u16(cd, 0); u32(cd, 0); u32(cd, off);
        cd += it.name;
    }
    QByteArray eocd;
    u32(eocd, 0x06054b50); u16(eocd, 0); u16(eocd, 0); u16(eocd, quint16(items.size())); u16(eocd, quint16(items.size()));
    u32(eocd, quint32(cd.size())); u32(eocd, quint32(out.size())); u16(eocd, 0);
    return out + cd + eocd;
}

QByteArray zipOf(const QList<QPair<QByteArray, QByteArray>> &files, bool deflated = false)
{
    QList<ZipItem> items;
    for (const auto &[n, d] : files)
        items.append({n, d, deflated, -1});
    return rawZip(items);
}

struct TarItem {
    QByteArray name;
    enum Kind { File, Dir, Symlink, Hardlink, Fifo, CharDev, BlockDev } kind = File;
    QByteArray data;   // File: content; Symlink/Hardlink: the target
};

// A pax tar written by libarchive: any name, any link target, devices and FIFOs
QByteArray tarOf(const QList<TarItem> &items)
{
    QByteArray out(4 * 1024 * 1024, '\0');
    size_t used = 0;
    struct archive *a = archive_write_new();
    archive_write_set_format_pax_restricted(a);
    archive_write_set_bytes_in_last_block(a, 1);
    archive_write_open_memory(a, out.data(), size_t(out.size()), &used);
    for (const TarItem &it : items) {
        struct archive_entry *e = archive_entry_new();
        archive_entry_copy_pathname(e, it.name.constData());
        archive_entry_set_perm(e, 0644);
        archive_entry_set_mtime(e, 1700000000, 0);
        switch (it.kind) {
        case TarItem::File:
            archive_entry_set_filetype(e, AE_IFREG);
            archive_entry_set_size(e, it.data.size());
            break;
        case TarItem::Dir: archive_entry_set_filetype(e, AE_IFDIR); archive_entry_set_perm(e, 0755); break;
        case TarItem::Symlink:
            archive_entry_set_filetype(e, AE_IFLNK);
            archive_entry_copy_symlink(e, it.data.constData());
            break;
        case TarItem::Hardlink:
            archive_entry_set_filetype(e, AE_IFREG);
            archive_entry_copy_hardlink(e, it.data.constData());
            archive_entry_set_size(e, 0);
            break;
        case TarItem::Fifo: archive_entry_set_filetype(e, AE_IFIFO); break;
        case TarItem::CharDev: archive_entry_set_filetype(e, AE_IFCHR); archive_entry_set_rdev(e, makedev(1, 3)); break;
        case TarItem::BlockDev: archive_entry_set_filetype(e, AE_IFBLK); archive_entry_set_rdev(e, makedev(8, 0)); break;
        }
        archive_write_header(a, e);
        if (it.kind == TarItem::File && !it.data.isEmpty())
            archive_write_data(a, it.data.constData(), size_t(it.data.size()));
        archive_entry_free(e);
    }
    archive_write_close(a);
    archive_write_free(a);
    out.resize(qsizetype(used));
    return out;
}

// every path under root (files, links, dirs), relative, sorted; links are not followed
QStringList tree(const QString &root)
{
    QStringList out;
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.append(QDir(root).relativeFilePath(it.next()));
    out.sort();
    return out;
}

bool isLink(const QString &p)
{
    struct stat st {};
    return lstat(QFile::encodeName(p).constData(), &st) == 0 && S_ISLNK(st.st_mode);
}

// where a path really ends up, following every link (dangling tails taken literally)
QString resolved(const QString &p)
{
    QString cur = p;
    for (int hop = 0; hop < 40; ++hop) {
        const QString canon = QFileInfo(cur).canonicalFilePath();
        if (!canon.isEmpty())
            return canon;
        if (!isLink(cur))
            break;
        const QString t = QFile::symLinkTarget(cur);
        if (t.isEmpty())
            break;
        cur = t;
    }
    return QDir::cleanPath(cur);
}

// every link under root that resolves outside it
QStringList escapingLinks(const QString &root)
{
    const QString canonRoot = QFileInfo(root).canonicalFilePath();
    QStringList out;
    for (const QString &rel : tree(root)) {
        const QString p = root + QLatin1Char('/') + rel;
        if (!isLink(p))
            continue;
        char buf[4096];
        const ssize_t n = ::readlink(QFile::encodeName(p).constData(), buf, sizeof buf - 1);
        if (n < 0)
            continue;
        const QString t = QFile::decodeName(QByteArray(buf, int(n)));
        // resolve component by component through the real filesystem
        QStringList parts = (QDir::isAbsolutePath(t) ? t : QFileInfo(p).absolutePath() + QLatin1Char('/') + t).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QString at;
        int hops = 0;
        while (!parts.isEmpty() && hops < 40) {
            const QString c = parts.takeFirst();
            if (c == QLatin1String("."))
                continue;
            if (c == QLatin1String("..")) {
                at = at.section(QLatin1Char('/'), 0, -2);
                continue;
            }
            const QString next = at + QLatin1Char('/') + c;
            if (isLink(next)) {
                ++hops;
                const ssize_t m = ::readlink(QFile::encodeName(next).constData(), buf, sizeof buf - 1);
                const QString lt = QFile::decodeName(QByteArray(buf, int(std::max<ssize_t>(0, m))));
                QStringList more = lt.split(QLatin1Char('/'), Qt::SkipEmptyParts);
                if (QDir::isAbsolutePath(lt))
                    at.clear();
                parts = more + parts;
                continue;
            }
            at = next;
        }
        if (at.isEmpty())
            at = QStringLiteral("/");
        if (!(at == canonRoot || at.startsWith(canonRoot + QLatin1Char('/'))))
            out.append(rel + QStringLiteral(" -> ") + at);
    }
    return out;
}

} // namespace

class TstArchiveHostile : public QObject {
    Q_OBJECT

    QTemporaryDir tmp;

    // a fresh <case>/ with the archive at <case>/in/<name>; the destination is <case>/out
    QString stage(const QString &tag, const QString &name, const QByteArray &bytes)
    {
        const QString dir = tmp.filePath(tag);
        QDir(dir).removeRecursively();
        writeFile(dir + QStringLiteral("/in/") + name, bytes);
        return dir;
    }

    Result extractCase(const QString &dir, const QString &name, ExtractOptions opt = {})
    {
        opt.destination = dir + QStringLiteral("/out");
        opt.open.sniff = false;
        opt.open.remember = false;
        QElapsedTimer t;
        t.start();
        const Detection d = detect(dir + QStringLiteral("/in/") + name, DetectDepth::Deep);
        const Result r = extract(d, opt, {});
        if (t.elapsed() > 30000)
            qWarning("%s took %lld ms", qPrintable(name), qint64(t.elapsed()));
        return r;
    }

    // nothing outside <case>/in and <case>/out, and no link inside out pointing out of it
    void checkContained(const QString &dir, const QStringList &allowedOutside = {})
    {
        QStringList stray;
        for (const QString &rel : tree(dir))
            if (!rel.startsWith(QLatin1String("in")) && !rel.startsWith(QLatin1String("out")) && !allowedOutside.contains(rel))
                stray.append(rel);
        QVERIFY2(stray.isEmpty(), qPrintable(stray.join(QLatin1String(", "))));
        const QStringList esc = escapingLinks(dir + QStringLiteral("/out"));
        QVERIFY2(esc.isEmpty(), qPrintable(esc.join(QLatin1String(", "))));
        QVERIFY2(tree(dir + QStringLiteral("/out")).filter(QStringLiteral(".hx-erabu-")).isEmpty(), "staging left behind");
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(tmp.isValid());
        qputenv("XDG_DATA_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("xdg-data"))));
        qputenv("XDG_CACHE_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("xdg-cache"))));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("xdg-config"))));
        PasswordVault::instance().setEnabled(false);
    }

    // ---- paths ------------------------------------------------------------------------------------------------

    void zipSlip_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<bool>("unsafe"); // must be reported in skippedUnsafe
        QTest::newRow("dotdot") << QByteArray("../evil") << true;
        QTest::newRow("deep dotdot") << QByteArray("a/b/../../../evil") << true;
        QTest::newRow("dot then dotdot") << QByteArray("./../evil") << true;
        QTest::newRow("backslash") << QByteArray("..\\..\\evil") << true;
        QTest::newRow("mixed slashes") << QByteArray("a\\..\\../evil") << true;
        QTest::newRow("absolute") << QByteArray("/tmp/hx-erabu-hostile-evil") << true;
        QTest::newRow("double slash absolute") << QByteArray("//tmp/hx-erabu-hostile-evil") << true;
        QTest::newRow("UNC") << QByteArray("\\\\server\\share\\evil") << true;
        QTest::newRow("drive") << QByteArray("C:\\evil") << true;
        QTest::newRow("drive relative") << QByteArray("C:evil") << true;
        // names that only look like traversal stay inside as literal names
        QTest::newRow("percent encoded") << QByteArray("..%2f..%2fevil") << false;
        QTest::newRow("fullwidth dots") << QByteArray("\xEF\xBC\x8E\xEF\xBC\x8E\xEF\xBC\x8F" "evil") << false; // ．．／evil
        QTest::newRow("division slash") << QByteArray("..\xE2\x88\x95" "evil") << false;                    // ..∕evil
        QTest::newRow("overlong utf8 dots") << QByteArray("\xC0\xAE\xC0\xAE/evil") << false;
        QTest::newRow("dots only") << QByteArray(".../evil") << false;
    }

    void zipSlip()
    {
        QFETCH(QByteArray, name);
        QFETCH(bool, unsafe);
        const QString dir = stage(QStringLiteral("slip"), QStringLiteral("s.zip"), zipOf({{name, "x"}, {"fine.txt", "ok"}}));
        const Result r = extractCase(dir, QStringLiteral("s.zip"));
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(readFile(dir + QStringLiteral("/out/fine.txt")), QByteArray("ok"));
        if (unsafe)
            QCOMPARE(r.skippedUnsafe.size(), 1);
        checkContained(dir);
        QVERIFY(!QFileInfo::exists(QStringLiteral("/tmp/hx-erabu-hostile-evil")));
        // the same name in a tar
        const QString tdir = stage(QStringLiteral("slip-tar"), QStringLiteral("s.tar"), tarOf({{name, TarItem::File, "x"}, {"fine.txt", TarItem::File, "ok"}}));
        const Result tr = extractCase(tdir, QStringLiteral("s.tar"));
        QVERIFY2(tr.ok(), qPrintable(tr.message));
        QCOMPARE(readFile(tdir + QStringLiteral("/out/fine.txt")), QByteArray("ok"));
        checkContained(tdir);
        QVERIFY(!QFileInfo::exists(QStringLiteral("/tmp/hx-erabu-hostile-evil")));
    }

    // ---- links ------------------------------------------------------------------------------------------------

    void symlinkThenWriteThrough()
    {
        // a link to a folder outside, then a file "through" it
        const QString dir = tmp.filePath(QStringLiteral("through"));
        QDir(dir).removeRecursively();
        QDir().mkpath(dir + QStringLiteral("/victim"));
        writeFile(dir + QStringLiteral("/victim.txt"), "original");
        const QByteArray outside = QFile::encodeName(dir + QStringLiteral("/victim"));
        const QByteArray victimFile = QFile::encodeName(dir + QStringLiteral("/victim.txt"));
        writeFile(dir + QStringLiteral("/in/t.tar"), tarOf({
            {"link", TarItem::Symlink, outside},
            {"link/pwned.txt", TarItem::File, "pwned"},
            {"rel", TarItem::Symlink, "../victim"},
            {"rel/pwned2.txt", TarItem::File, "pwned"},
            {"file", TarItem::Symlink, victimFile},
            {"file", TarItem::File, "pwned"},       // same name again: must not write through the link
            {"ok.txt", TarItem::File, "ok"},
        }));
        const Result r = extractCase(dir, QStringLiteral("t.tar"));
        QVERIFY2(r.status == Status::Ok, qPrintable(r.message));
        QVERIFY2(tree(dir + QStringLiteral("/victim")).isEmpty(), qPrintable(tree(dir + QStringLiteral("/victim")).join(QLatin1Char(','))));
        QCOMPARE(readFile(dir + QStringLiteral("/victim.txt")), QByteArray("original"));
        QCOMPARE(readFile(dir + QStringLiteral("/out/ok.txt")), QByteArray("ok"));
        checkContained(dir, {QStringLiteral("victim"), QStringLiteral("victim.txt")});
    }

    void chainedLinks()
    {
        // each link alone looks inside; followed for real they leave the destination
        const QString dir = stage(QStringLiteral("chain"), QStringLiteral("c.tar"), tarOf({
            {"d", TarItem::Symlink, "."},
            {"x", TarItem::Symlink, "d/../escape"},
            {"sub", TarItem::Dir, {}},
            {"sub/up", TarItem::Symlink, ".."},
            {"y", TarItem::Symlink, "sub/up/up/up/etc"},
            {"z", TarItem::Symlink, "w/../.."},
            {"w", TarItem::Symlink, "sub/up/sub"},
            {"good", TarItem::Symlink, "sub/up/ok.txt"},
            {"ok.txt", TarItem::File, "ok"},
        }));
        const Result r = extractCase(dir, QStringLiteral("c.tar"));
        QVERIFY2(r.ok(), qPrintable(r.message));
        checkContained(dir);
        QVERIFY(isLink(dir + QStringLiteral("/out/good")));
        QCOMPARE(readFile(dir + QStringLiteral("/out/good")), QByteArray("ok"));
        QVERIFY(!r.skippedUnsafe.isEmpty());
    }

    void hardlinks()
    {
        const QString dir = stage(QStringLiteral("hard"), QStringLiteral("h.tar"), tarOf({
            {"a.txt", TarItem::File, "inside"},
            {"h-in", TarItem::Hardlink, "a.txt"},
            {"h-abs", TarItem::Hardlink, "/etc/passwd"},
            {"h-up", TarItem::Hardlink, "../../../../../../etc/passwd"},
            {"h-missing", TarItem::Hardlink, "nope.txt"},
        }));
        const Result r = extractCase(dir, QStringLiteral("h.tar"));
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(readFile(dir + QStringLiteral("/out/h-in")), QByteArray("inside"));
        QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/out/h-abs")));
        QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/out/h-up")));
        checkContained(dir);
    }

    void devicesAndFifo()
    {
        const QString dir = stage(QStringLiteral("dev"), QStringLiteral("d.tar"), tarOf({
            {"fifo", TarItem::Fifo, {}},
            {"null", TarItem::CharDev, {}},
            {"sda", TarItem::BlockDev, {}},
            {"ok.txt", TarItem::File, "ok"},
        }));
        QElapsedTimer t;
        t.start();
        const Result r = extractCase(dir, QStringLiteral("d.tar"));
        QVERIFY(t.elapsed() < 20000);
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(readFile(dir + QStringLiteral("/out/ok.txt")), QByteArray("ok"));
        for (const char *n : {"fifo", "null", "sda"}) {
            struct stat st {};
            const QByteArray p = QFile::encodeName(dir + QStringLiteral("/out/") + QLatin1String(n));
            if (lstat(p.constData(), &st) == 0)
                QVERIFY2(S_ISREG(st.st_mode) && st.st_size == 0, n);
        }
        checkContained(dir);
    }

    void longNames()
    {
        const QByteArray longComponent(300, 'n');
        QByteArray deep;
        for (int i = 0; i < 30; ++i)
            deep += QByteArray(200, char('a' + i % 26)) + '/';
        deep += "leaf.txt";
        const QString dir = stage(QStringLiteral("long"), QStringLiteral("l.tar"), tarOf({
            {longComponent, TarItem::File, "x"},
            {deep, TarItem::File, "y"},
            {"ok.txt", TarItem::File, "ok"},
        }));
        const Result r = extractCase(dir, QStringLiteral("l.tar"));
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(readFile(dir + QStringLiteral("/out/ok.txt")), QByteArray("ok"));
        QCOMPARE(r.skippedUnsafe.size(), 2);
        checkContained(dir);
        // the zip flavour (names up to 64 KiB)
        const QString zdir = stage(QStringLiteral("long-zip"), QStringLiteral("l.zip"), zipOf({{QByteArray(60000, 'z'), "x"}, {"ok.txt", "ok"}}));
        const Result zr = extractCase(zdir, QStringLiteral("l.zip"));
        QVERIFY2(zr.ok(), qPrintable(zr.message));
        QCOMPARE(readFile(zdir + QStringLiteral("/out/ok.txt")), QByteArray("ok"));
        checkContained(zdir);
    }

    void duplicates()
    {
        const QString dir = stage(QStringLiteral("dup"), QStringLiteral("d.zip"), zipOf({{"a.txt", "first"}, {"a.txt", "second"},
                                                                                             {"d/", ""}, {"d", "file over dir"}, {"d/x.txt", "x"}}));
        const Result r = extractCase(dir, QStringLiteral("d.zip"));
        QVERIFY2(r.status == Status::Ok || r.status == Status::IoError, qPrintable(r.message));
        const QByteArray a = readFile(dir + QStringLiteral("/out/a.txt"));
        QVERIFY(a == "first" || a == "second");
        checkContained(dir);
    }

    // ---- bombs ------------------------------------------------------------------------------------------------

    void singleEntryRatio()
    {
        const QString dir = stage(QStringLiteral("ratio"), QStringLiteral("r.zip"), zipOf({{"zeros.bin", QByteArray(32 * 1024 * 1024, '\0')}}, true));
        ExtractOptions opt;
        opt.maxRatio = 100;
        const Result r = extractCase(dir, QStringLiteral("r.zip"), opt);
        QCOMPARE(r.status, Status::LimitExceeded);
        QVERIFY(tree(dir + QStringLiteral("/out")).isEmpty());
        // confirmed: goes through
        ExtractOptions yes;
        yes.maxRatio = 100;
        yes.confirmLimit = [](const QString &) { return true; };
        QVERIFY(extractCase(dir, QStringLiteral("r.zip"), yes).ok());
        QCOMPARE(QFileInfo(dir + QStringLiteral("/out/zeros.bin")).size(), 32 * 1024 * 1024);
    }

    void lyingSize()
    {
        // the headers say 10 bytes; the data inflates to 64 MiB
        const QString dir = stage(QStringLiteral("lie"), QStringLiteral("l.zip"), rawZip({{"small.txt", QByteArray(64 * 1024 * 1024, 'A'), true, 10}}));
        ExtractOptions opt;
        opt.maxRatio = 100;
        const Result r = extractCase(dir, QStringLiteral("l.zip"), opt);
        QVERIFY2(!r.ok(), "a lying entry extracted fine");
        QVERIFY2(r.status == Status::Corrupt || r.status == Status::LimitExceeded, qPrintable(QString::number(int(r.status)) + r.message));
        QVERIFY(QFileInfo(dir + QStringLiteral("/out/small.txt")).size() <= 10);
        checkContained(dir);
    }

    void nestedBomb()
    {
        // 42.zip in small: each level is fine alone (ratio < the limit), all levels together are not
        QList<QPair<QByteArray, QByteArray>> leaves;
        for (int i = 0; i < 8; ++i)
            leaves.append({QByteArray("z") + QByteArray::number(i) + ".bin", QByteArray(256 * 1024, '\0')});
        const QByteArray inner = zipOf(leaves, true);
        QList<QPair<QByteArray, QByteArray>> inners;
        for (int i = 0; i < 16; ++i)
            inners.append({QByteArray(1, char('a' + i)) + ".zip", inner}); // a.zip .. p.zip: numbered names read as a volume set
        const QByteArray outer = zipOf(inners, true);
        const qint64 innerRatio = 8 * 256 * 1024 / inner.size();
        QVERIFY2(innerRatio < 2000, qPrintable(QString::number(innerRatio)));
        const QString dir = stage(QStringLiteral("nest"), QStringLiteral("42.zip"), outer);
        ExtractOptions opt;
        opt.maxRatio = 2000;
        opt.recursive = true;
        const Result r = extractCase(dir, QStringLiteral("42.zip"), opt);
        QCOMPARE(r.status, Status::LimitExceeded);
        qint64 total = 0;
        QDirIterator it(dir + QStringLiteral("/out"), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext())
            total += QFileInfo(it.next()).size();
        QVERIFY2(total <= 2000 * outer.size() + 8 * 256 * 1024, qPrintable(QString::number(total)));
        checkContained(dir);
    }

    // the UI's ExtractJob has the CLI's limits by default and asks (limitReached) before going past one
    void jobAsksBeforeLimit_data()
    {
        QTest::addColumn<int>("answer"); // -1: nothing connected, 0: no, 1: yes
        QTest::newRow("unanswered") << -1;
        QTest::newRow("no") << 0;
        QTest::newRow("yes") << 1;
    }

    void jobAsksBeforeLimit()
    {
        QFETCH(int, answer);
        QCOMPARE(ExtractOptions().maxRatio, ExtractOptions::kSafeMaxRatio);
        QCOMPARE(ExtractOptions().maxTotalBytes, ExtractOptions::kSafeMaxTotalBytes);
        QList<QPair<QByteArray, QByteArray>> leaves;
        for (int i = 0; i < 8; ++i)
            leaves.append({QByteArray("z") + QByteArray::number(i) + ".bin", QByteArray(256 * 1024, '\0')});
        const QByteArray inner = zipOf(leaves, true);
        QList<QPair<QByteArray, QByteArray>> inners;
        for (int i = 0; i < 16; ++i)
            inners.append({QByteArray(1, char('a' + i)) + ".zip", inner}); // a.zip .. p.zip: numbered names read as a volume set
        const QString dir = stage(QStringLiteral("job-limit"), QStringLiteral("42.zip"), zipOf(inners, true));
        ExtractOptions opt; // defaults: the safe limits
        opt.destination = dir + QStringLiteral("/out");
        opt.open.sniff = false;
        opt.open.remember = false;
        opt.recursive = true;
        ExtractJob job(detect(dir + QStringLiteral("/in/42.zip"), DetectDepth::Deep), opt);
        int asked = 0;
        if (answer >= 0)
            connect(&job, &ExtractJob::limitReached, &job, [&](const QString &why) {
                ++asked;
                QVERIFY(!why.isEmpty());
                job.answerLimit(answer == 1);
            });
        std::optional<Result> done;
        connect(&job, &ExtractJob::finished, &job, [&](const Result &r) { done = r; });
        job.start();
        QTRY_VERIFY_WITH_TIMEOUT(done.has_value(), 60000);
        QCOMPARE(asked, answer >= 0 ? 1 : 0);
        if (answer == 1) {
            QVERIFY2(done->ok(), qPrintable(done->message));
            QCOMPARE(tree(dir + QStringLiteral("/out")).filter(QStringLiteral(".bin")).size(), 16 * 8);
        } else {
            QCOMPARE(done->status, Status::LimitExceeded);
        }
        checkContained(dir);
    }

    // ---- text that looks like a manifest ---------------------------------------------------------------------

    // plain text in a .gz whose first lines pass libarchive's mtree bid: one file, not "Can't parse line 7"
    void textInGzip()
    {
        QByteArray text;
        for (int i = 0; i < 6; ++i)
            text += "file" + QByteArray::number(i) + " size=" + QByteArray::number(i) + " type=file mode=0644\n";
        text += "and then a line of prose: no manifest after all\n";
        const QString dir = stage(QStringLiteral("gztext"), QStringLiteral("notes.txt.gz"), gzip(text));
        const Result r = extractCase(dir, QStringLiteral("notes.txt.gz"));
        QVERIFY2(r.ok(), qPrintable(r.message));
        const QStringList out = tree(dir + QStringLiteral("/out"));
        QCOMPARE(out.size(), 1);
        QCOMPARE(readFile(dir + QStringLiteral("/out/") + out.first()), text);
        checkContained(dir);
    }

    // an mtree manifest names local files as entry data (contents=...): nothing of them may reach the destination
    void mtreeReadsNoLocalFile()
    {
        const QString dir = tmp.filePath(QStringLiteral("mtree"));
        const QString secret = dir + QStringLiteral("/secret.txt");
        const QByteArray manifest = "#mtree\nleak type=file mode=0644 contents=" + QFile::encodeName(secret) + "\n";
        stage(QStringLiteral("mtree"), QStringLiteral("m.mtree.gz"), gzip(manifest));
        writeFile(secret, "TOP SECRET 1234");
        extractCase(dir, QStringLiteral("m.mtree.gz"));
        QDirIterator it(dir + QStringLiteral("/out"), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString f = it.next();
            QVERIFY2(!readFile(f).contains("TOP SECRET"), qPrintable(f));
        }
        checkContained(dir, {QStringLiteral("secret.txt")});
    }

    // ---- damaged ----------------------------------------------------------------------------------------------

    void truncatedAndDamaged_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<bool>("loses"); // data is gone: must report an error
        QByteArray big(300 * 1024, '\0');
        QRandomGenerator g(42);
        for (qsizetype i = 0; i < big.size(); ++i)
            big[i] = char(g.bounded(4) + 'a');
        const QByteArray zip = zipOf({{"a.txt", big}, {"b.txt", "tail entry"}}, true);
        const QByteArray tar = tarOf({{"a.txt", TarItem::File, big}, {"b.txt", TarItem::File, "tail"}});
        const QByteArray tgz = [&] { QByteArray z = qCompress(tar); return z; }();
        Q_UNUSED(tgz);
        for (double cut : {0.1, 0.5, 0.9}) {
            QTest::addRow("zip cut %.1f", cut) << QStringLiteral("t.zip") << zip.left(qsizetype(zip.size() * cut)) << true;
            QTest::addRow("tar cut %.1f", cut) << QStringLiteral("t.tar") << tar.left(qsizetype(tar.size() * cut)) << true;
        }
        // only the directory / end blocks are gone: every entry is intact, extracting them is fine
        QTest::newRow("zip without its end") << QStringLiteral("e.zip") << zip.left(zip.size() - 5) << false;
        QTest::newRow("tar without its end") << QStringLiteral("e.tar") << tar.left(tar.size() - 600) << false;
        QByteArray flipped = zip;
        for (qsizetype i = 100; i < 2000; i += 97)
            flipped[i] = char(flipped[i] ^ 0x5A);
        QTest::newRow("zip flipped data") << QStringLiteral("f.zip") << flipped << true;
        QByteArray badCd = zip;
        badCd[badCd.size() - 22 + 16] = char(0x7F); // central directory offset past the end
        QTest::newRow("zip bad cd offset") << QStringLiteral("c.zip") << badCd << false;
        const QString rar = QStringLiteral(ERABU_FIXTURES "/rar/rar5-vols.part1.rar");
        const QByteArray r5 = readFile(rar);
        if (!r5.isEmpty()) {
            QTest::newRow("rar5 cut") << QStringLiteral("r.rar") << r5.left(r5.size() / 2) << true;
            QByteArray r5f = r5;
            for (qsizetype i = 64; i < r5f.size(); i += 31)
                r5f[i] = char(r5f[i] ^ 0xFF);
            QTest::newRow("rar5 flipped") << QStringLiteral("f.rar") << r5f << true;
        }
    }

    void truncatedAndDamaged()
    {
        QFETCH(QString, name);
        QFETCH(QByteArray, bytes);
        QFETCH(bool, loses);
        const QString dir = stage(QStringLiteral("damaged"), name, bytes);
        QElapsedTimer t;
        t.start();
        const Detection d = detect(dir + QStringLiteral("/in/") + name, DetectDepth::Deep);
        int n = 0;
        OpenOptions lo;
        lo.sniff = false;
        const Result lr = list(d, lo, [&](const QList<Entry> &b) { n += int(b.size()); return true; });
        const Result r = extractCase(dir, name);
        QVERIFY2(t.elapsed() < 30000, qPrintable(QString::number(t.elapsed())));
        if (!loses) {
            if (r.ok())
                QCOMPARE(readFile(dir + QStringLiteral("/out/b.txt")).left(4), QByteArray("tail"));
        } else if (d.isArchive()) {
            QVERIFY2(!r.ok(), "a damaged archive extracted without an error");
            QVERIFY2(r.status == Status::Corrupt || r.status == Status::MissingVolumes || r.status == Status::NotAnArchive,
                     qPrintable(QStringLiteral("%1 %2").arg(int(r.status)).arg(r.message)));
        } else {
            QCOMPARE(r.status, Status::NotAnArchive);
        }
        Q_UNUSED(lr);
        checkContained(dir);
    }

    // ---- the fuzz regression corpus: every saved input still runs clean through detect/list/extract ----------

    void fuzzRegressions_data()
    {
        QTest::addColumn<QString>("file");
        QDirIterator it(QStringLiteral(ERABU_FUZZ_REGRESS), QDir::Files);
        int n = 0;
        while (it.hasNext()) {
            const QString f = it.next();
            QTest::newRow(qPrintable(QFileInfo(f).fileName())) << f;
            ++n;
        }
        if (!n)
            QTest::newRow("none") << QString();
    }

    void fuzzRegressions()
    {
        QFETCH(QString, file);
        if (file.isEmpty())
            QSKIP("no regression inputs");
        const QString name = QFileInfo(file).fileName();
        const QString dir = stage(QStringLiteral("regress"), name, readFile(file));
        QElapsedTimer t;
        t.start();
        const Detection d = detect(dir + QStringLiteral("/in/") + name, DetectDepth::Deep);
        OpenOptions lo;
        lo.sniff = false;
        list(d, lo, [](const QList<Entry> &) { return true; });
        extractCase(dir, name);
        QVERIFY2(t.elapsed() < 30000, qPrintable(QString::number(t.elapsed())));
        checkContained(dir);
    }

    // ---- 7zz dies or stalls: a fake 7zz through the CLI ---------------------------------------------------------

    void sevenZipChildDies_data()
    {
        QTest::addColumn<QByteArray>("script");
        QTest::addColumn<int>("stallMs");
        QTest::newRow("killed") << QByteArray("#!/bin/sh\nkill -9 $$\n") << 0;
        QTest::newRow("segfault") << QByteArray("#!/bin/sh\nkill -11 $$\n") << 0;
        QTest::newRow("killed mid output") << QByteArray("#!/bin/sh\necho '7-Zip'\necho '----------'\necho 'Path = a.txt'\nkill -9 $$\n") << 0;
        QTest::newRow("stalls") << QByteArray("#!/bin/sh\necho '7-Zip (z) 24.09'\nexec sleep 600\n") << 1500;
        QTest::newRow("stalls with stdin open") << QByteArray("#!/bin/sh\nexec cat > /dev/null\n") << 1500;
        QTest::newRow("garbage") << QByteArray("#!/bin/sh\nhead -c 200000 /dev/urandom\nexit 2\n") << 0;
    }

    void sevenZipChildDies()
    {
        QFETCH(QByteArray, script);
        QFETCH(int, stallMs);
        const QString dir = tmp.filePath(QStringLiteral("fake7zz"));
        QDir(dir).removeRecursively();
        const QString fake = dir + QStringLiteral("/7zz");
        writeFile(fake, script);
        QFile::setPermissions(fake, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        // RAR always goes to 7zz
        const QString rar = QStringLiteral(ERABU_FIXTURES "/rar/rar5-vols.part1.rar");
        QVERIFY(QFileInfo::exists(rar));
        QDir().mkpath(dir + QStringLiteral("/in"));
        for (const char *p : {"part1", "part2", "part3"})
            QFile::copy(QStringLiteral(ERABU_FIXTURES "/rar/rar5-vols.%1.rar").arg(QLatin1String(p)),
                        dir + QStringLiteral("/in/v.%1.rar").arg(QLatin1String(p)));
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("HX_ERABU_7ZZ"), fake);
        env.insert(QStringLiteral("HX_ERABU_VAULT_FILE"), QStringLiteral("1"));
        env.insert(QStringLiteral("XDG_DATA_HOME"), dir + QStringLiteral("/xdg"));
        env.insert(QStringLiteral("XDG_CACHE_HOME"), dir + QStringLiteral("/xdg-cache"));
        if (stallMs)
            env.insert(QStringLiteral("HX_ERABU_7ZZ_STALL_MS"), QString::number(stallMs));
        p.setProcessEnvironment(env);
        p.setProcessChannelMode(QProcess::MergedChannels);
        QElapsedTimer t;
        t.start();
        p.start(QStringLiteral(ERABU_EXTRACT_CLI), {QStringLiteral("extract"), dir + QStringLiteral("/in/v.part1.rar"),
                                                     QStringLiteral("-o"), dir + QStringLiteral("/out"), QStringLiteral("--no-sniff"), QStringLiteral("--no-remember")});
        const bool done = p.waitForFinished(60000);
        if (!done)
            p.kill(), p.waitForFinished();
        QVERIFY2(done, "the CLI hung on a dead 7zz");
        QCOMPARE(p.exitStatus(), QProcess::NormalExit);
        const int code = p.exitCode();
        QVERIFY2(code != 0 && code != int(Status::Cancelled), qPrintable(QStringLiteral("exit %1: %2").arg(code).arg(QString::fromUtf8(p.readAll()))));
        QVERIFY2(t.elapsed() < 30000, qPrintable(QString::number(t.elapsed())));
        QVERIFY(tree(dir + QStringLiteral("/out")).filter(QStringLiteral(".hx-erabu-")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstArchiveHostile)
#include "tst_archive_hostile.moc"
