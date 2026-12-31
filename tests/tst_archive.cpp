// The archive engine against real archives: fixtures are made here with 7zz, zip and ffmpeg (each test skips when
// its tool is missing); the RAR samples are rarfile's (fixtures/rar/README). Covers encryption (ZipCrypto, AES,
// 7z header encryption, RAR5/RAR4 incl. -hp), volumes, every disguise (renamed, appended to a playable mp4/jpg,
// Apate, MP4 box / Matroska attachment, 7zz -t#), name encodings, nesting, zip-slip and links, cancel/pause, the
// password vault and parallel sniffing, and the CLI's exit codes.
#include "ArchiveEngine.h"
#include "Internal.h" // white-box: the crypto known answers and the KDF cache counters

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <fcntl.h>
#include <functional>
#include <thread>
#include <unistd.h>

using namespace erabu::archive;

namespace {

// fixture keys of throwaway test archives
QString key(const char *s) { return QString::fromLatin1(s); }

QString tool(const char *name) { return QStandardPaths::findExecutable(QString::fromLatin1(name)); }

bool run(const QString &program, const QStringList &args, const QString &dir = {}, QByteArray *out = nullptr)
{
    QProcess p;
    if (!dir.isEmpty())
        p.setWorkingDirectory(dir);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    if (!p.waitForFinished(120000))
        return false;
    if (out)
        *out = p.readAll();
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QByteArray randomBytes(int n, quint32 seed)
{
    QByteArray b(n, Qt::Uninitialized);
    QRandomGenerator g(seed);
    for (int i = 0; i < n; ++i)
        b[i] = char(g.bounded(256));
    return b;
}

// a stored zip with names exactly as given (no UTF-8 flag): what old Japanese/Chinese Windows tools write
QByteArray rawZip(const QList<QPair<QByteArray, QByteArray>> &items)
{
    QByteArray out, cd;
    auto u16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xFF)).append(char(v >> 8)); };
    auto u32 = [&](QByteArray &b, quint32 v) { u16(b, quint16(v)); u16(b, quint16(v >> 16)); };
    for (const auto &[name, data] : items) {
        QByteArray tmp = data;
        quint32 c = 0xFFFFFFFF;
        for (char ch : tmp) {
            c ^= quint8(ch);
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        }
        c = ~c;
        const quint32 off = quint32(out.size());
        u32(out, 0x04034b50); u16(out, 20); u16(out, 0); u16(out, 0); u16(out, 0); u16(out, 0x21);
        u32(out, c); u32(out, quint32(data.size())); u32(out, quint32(data.size())); u16(out, quint16(name.size())); u16(out, 0);
        out += name + data;
        u32(cd, 0x02014b50); u16(cd, 20); u16(cd, 20); u16(cd, 0); u16(cd, 0); u16(cd, 0); u16(cd, 0x21);
        u32(cd, c); u32(cd, quint32(data.size())); u32(cd, quint32(data.size())); u16(cd, quint16(name.size()));
        u16(cd, 0); u16(cd, 0); u16(cd, 0); u16(cd, 0); u32(cd, 0); u32(cd, off);
        cd += name;
    }
    QByteArray eocd;
    u32(eocd, 0x06054b50); u16(eocd, 0); u16(eocd, 0); u16(eocd, quint16(items.size())); u16(eocd, quint16(items.size()));
    u32(eocd, quint32(cd.size())); u32(eocd, quint32(out.size())); u16(eocd, 0);
    return out + cd + eocd;
}

// rippod/apate one-click: the whole mask over the head, the original head reversed at the end, then the mask size
// (an original shorter than the mask: [mask][original reversed][mask size])
QByteArray apate(const QByteArray &original, const QByteArray &mask)
{
    QByteArray head = original.left(mask.size());
    std::reverse(head.begin(), head.end());
    QByteArray len(4, 0);
    qToLittleEndian<qint32>(qint32(mask.size()), len.data());
    return mask + original.mid(mask.size()) + head + len;
}

quint32 crc32Of(const QByteArray &data)
{
    quint32 c = 0xFFFFFFFF;
    for (char ch : data) {
        c ^= quint8(ch);
        for (int k = 0; k < 8; ++k)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

// offset of the first top-level mp4 box of this type, -1 when absent
qint64 boxAt(const QByteArray &mp4, const char *type)
{
    for (qint64 pos = 0; pos + 8 <= mp4.size();) {
        const quint32 size = qFromBigEndian<quint32>(mp4.constData() + pos);
        if (mp4.mid(pos + 4, 4) == type)
            return pos;
        if (size < 8)
            return -1;
        pos += size;
    }
    return -1;
}

// add delta to every stco/co64 chunk offset in moov (what a tool must do after inserting bytes before the media)
bool shiftChunkOffsets(QByteArray &mp4, qint64 delta)
{
    int changed = 0;
    std::function<void(qint64, qint64)> walk = [&](qint64 from, qint64 to) {
        for (qint64 pos = from; pos + 8 <= to;) {
            const quint32 size = qFromBigEndian<quint32>(mp4.constData() + pos);
            const QByteArray type = mp4.mid(pos + 4, 4);
            if (size < 8 || pos + size > to)
                return;
            if (type == "moov" || type == "trak" || type == "mdia" || type == "minf" || type == "stbl") {
                walk(pos + 8, pos + size);
            } else if (type == "stco" || type == "co64") {
                const quint32 n = qFromBigEndian<quint32>(mp4.constData() + pos + 12);
                const int w = type == "stco" ? 4 : 8;
                for (quint32 i = 0; i < n; ++i) {
                    char *e = mp4.data() + pos + 16 + qint64(i) * w;
                    if (w == 4)
                        qToBigEndian<quint32>(quint32(qFromBigEndian<quint32>(e) + delta), e);
                    else
                        qToBigEndian<quint64>(quint64(qFromBigEndian<quint64>(e) + delta), e);
                }
                ++changed;
            }
            pos += size;
        }
    };
    walk(0, mp4.size());
    return changed > 0;
}

QStringList files(const QString &root)
{
    QStringList out;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.append(QDir(root).relativeFilePath(it.next()));
    out.sort();
    return out;
}

// bytes this process has read through read()/pread() so far (/proc/self/io rchar)
qint64 bytesRead()
{
    QFile io(QStringLiteral("/proc/self/io"));
    if (!io.open(QIODevice::ReadOnly))
        return -1;
    for (const QByteArray &line : io.readAll().split('\n'))
        if (line.startsWith("rchar:"))
            return line.mid(6).trimmed().toLongLong();
    return -1;
}

QList<Entry> listAll(const Detection &d, const OpenOptions &opt, Result *res = nullptr)
{
    QList<Entry> all;
    const Result r = list(d, opt, [&](const QList<Entry> &b) {
        all += b;
        return true;
    });
    if (res)
        *res = r;
    return all;
}

} // namespace

class TstArchive : public QObject {
    Q_OBJECT

    QTemporaryDir tmp;
    QString sz;       // 7zz
    QString zipTool;  // zip
    QString ffmpeg;
    QString payload;  // a folder with a.txt and sub/b.bin
    QString mp4;      // a real, playable mp4 (ffmpeg testsrc)
    bool rarDecode = false;

    QString path(const QString &name) const { return tmp.filePath(name); }

    // a fresh 7z/zip of `payload` made by 7zz; extra args before the archive name
    QString make(const QString &name, const QStringList &extra)
    {
        if (sz.isEmpty())
            return {};
        QFile::remove(path(name));
        QStringList args{QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-bsp0")};
        args += extra;
        args << path(name) << QStringLiteral("a.txt") << QStringLiteral("sub");
        if (!run(sz, args, payload))
            return {};
        return path(name);
    }

    // a 7z of the payload (plus 230 KiB of noise) split into `volume`-sized parts: name.7z.001 ...
    QStringList split7z(const QString &dir, const QString &volume, const QString &password)
    {
        QDir(dir).removeRecursively();
        QDir().mkpath(dir);
        writeFile(payload + QStringLiteral("/sub/noise.bin"), randomBytes(230 * 1024, 17));
        const bool ok = run(sz, {QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-bsp0"), QStringLiteral("-mx0"), QStringLiteral("-v") + volume,
                                 QStringLiteral("-p") + password, dir + QStringLiteral("/game.7z"), QStringLiteral("a.txt"), QStringLiteral("sub")}, payload);
        QFile::remove(payload + QStringLiteral("/sub/noise.bin"));
        if (!ok)
            return {};
        QStringList out;
        for (const QString &n : QDir(dir).entryList({QStringLiteral("game.7z.*")}, QDir::Files, QDir::Name))
            out.append(dir + QLatin1Char('/') + n);
        return out;
    }

    bool playable(const QString &file)
    {
        return run(ffmpeg, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"), file, QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")});
    }

    // extract to a fresh dir and compare with the payload
    void extractsPayload(const Detection &d, const QString &password, const QString &tag, bool recursive = false)
    {
        ExtractOptions opt;
        if (!password.isEmpty())
            opt.open.password = password;
        opt.destination = path(QStringLiteral("out-") + tag);
        opt.recursive = recursive;
        QDir(opt.destination).removeRecursively();
        const Result r = extract(d, opt, {});
        QVERIFY2(r.ok(), qPrintable(QStringLiteral("%1: %2 %3").arg(tag).arg(int(r.status)).arg(r.message)));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/a.txt")), QByteArray("hello archive\n"));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/sub/b.bin")), readFile(payload + QStringLiteral("/sub/b.bin")));
        QVERIFY(!QDir(opt.destination).entryList({QStringLiteral(".hx-erabu-*")}, QDir::AllEntries | QDir::Hidden).size());
    }

    // a right password from the sniff extracts the same bytes 7zz would
    void extractsNothingWrong(const Detection &d)
    {
        ExtractOptions opt;
        opt.open.password = key("right-7z");
        opt.destination = path(QStringLiteral("out-inproc"));
        // 200000 identical lines pack ~4000x, past the default bomb ratio (2000); this checks decoding, not the limit
        opt.maxRatio = 0;
        QDir(opt.destination).removeRecursively();
        const Result r = extract(d, opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/b-small.txt")), QByteArray("small\n"));
        QCOMPARE(QFileInfo(opt.destination + QStringLiteral("/a-big.txt")).size(), qint64(17 * 200000));
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(tmp.isValid());
        qputenv("XDG_DATA_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("xdg-data"))));
        qputenv("XDG_CACHE_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("xdg-cache"))));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("xdg-config"))));
        sz = sevenZipPath();
        zipTool = tool("zip");
        ffmpeg = tool("ffmpeg");
        payload = path(QStringLiteral("payload"));
        writeFile(payload + QStringLiteral("/a.txt"), "hello archive\n");
        writeFile(payload + QStringLiteral("/sub/b.bin"), randomBytes(5000, 7));
        if (!ffmpeg.isEmpty()) {
            mp4 = path(QStringLiteral("clip.mp4"));
            run(ffmpeg, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                         QStringLiteral("testsrc=duration=1:size=64x48:rate=10"), QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                         QStringLiteral("sine=duration=1"), QStringLiteral("-shortest"), QStringLiteral("-c:v"), QStringLiteral("mpeg4"),
                         QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-y"), mp4});
            if (!QFileInfo::exists(mp4))
                mp4.clear();
        }
        if (!sz.isEmpty()) {
            QByteArray out;
            run(sz, {QStringLiteral("i")}, {}, &out);
            rarDecode = out.contains("Rar5");
        }
        qInfo("7zz: %s (RAR: %s), zip: %s, ffmpeg: %s", qPrintable(sz.isEmpty() ? QStringLiteral("-") : sz), rarDecode ? "yes" : "no",
              qPrintable(zipTool.isEmpty() ? QStringLiteral("-") : zipTool), qPrintable(ffmpeg.isEmpty() ? QStringLiteral("-") : ffmpeg));
    }

    // ---- encryption -------------------------------------------------------------------------------------------

    void zipCrypto()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const QString f = make(QStringLiteral("crypto.zip"), {QStringLiteral("-tzip"), QStringLiteral("-pPW-zip")});
        const Detection d = detect(f);
        QCOMPARE(d.format, Format::Zip);
        QCOMPARE(probeEncryption(d)->data, true);
        QCOMPARE(probeEncryption(d)->headers, false);
        extractsPayload(d, QStringLiteral("PW-zip"), QStringLiteral("zipcrypto"));
        ExtractOptions wrong;
        wrong.open.password = key("nope");
        wrong.open.sniff = false;
        wrong.destination = path(QStringLiteral("out-zipcrypto-wrong"));
        QCOMPARE(extract(d, wrong, {}).status, Status::WrongPassword);
    }

    void zipAes()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const QString f = make(QStringLiteral("aes.zip"), {QStringLiteral("-tzip"), QStringLiteral("-mem=AES256"), QStringLiteral("-pPW-aes")});
        extractsPayload(detect(f), QStringLiteral("PW-aes"), QStringLiteral("zipaes"));
    }

    void sevenZipHeaderEncryption()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const QString f = make(QStringLiteral("he.7z"), {QStringLiteral("-t7z"), QStringLiteral("-mhe=on"), QStringLiteral("-pPW-7z")});
        const Detection d = detect(f);
        QCOMPARE(d.format, Format::SevenZip);
        QCOMPARE(probeEncryption(d)->headers, true);
        OpenOptions none;
        none.sniff = false;
        Result r;
        QVERIFY(listAll(d, none, &r).isEmpty());
        QCOMPARE(r.status, Status::NeedPassword);
        OpenOptions pw;
        pw.password = key("PW-7z");
        const QList<Entry> all = listAll(d, pw, &r);
        QVERIFY2(r.ok(), qPrintable(r.message));
        QVERIFY(std::any_of(all.cbegin(), all.cend(), [](const Entry &e) { return e.path == QLatin1String("sub/b.bin") && e.encrypted; }));
        extractsPayload(d, QStringLiteral("PW-7z"), QStringLiteral("7zhe"));
    }

    void rarEncrypted_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<bool>("headers");
        QTest::newRow("rar5") << QStringLiteral("rar5-psw.rar") << false;
        QTest::newRow("rar5 -hp") << QStringLiteral("rar5-hpsw.rar") << true;
        QTest::newRow("rar3") << QStringLiteral("rar3-comment-psw.rar") << false;
        QTest::newRow("rar3 -hp") << QStringLiteral("rar3-comment-hpsw.rar") << true;
    }
    void rarEncrypted()
    {
        QFETCH(QString, file);
        QFETCH(bool, headers);
        if (!rarDecode)
            QSKIP("7zz without RAR support");
        const Detection d = detect(QStringLiteral(ERABU_FIXTURES "/rar/") + file);
        QVERIFY(d.format == Format::Rar5 || d.format == Format::Rar4);
        QCOMPARE(probeEncryption(d)->headers, headers);
        ExtractOptions opt;
        opt.open.password = key("password");
        opt.destination = path(QStringLiteral("out-") + file);
        const Result r = extract(d, opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QVERIFY(files(opt.destination).size() >= 2);
        opt.open.password = key("wrong");
        opt.open.sniff = false;
        opt.destination = path(QStringLiteral("out-wrong-") + file);
        QCOMPARE(extract(d, opt, {}).status, Status::WrongPassword);
    }

    // ---- volumes ----------------------------------------------------------------------------------------------

    void sevenZipVolumes()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const QString dir = path(QStringLiteral("vol7z"));
        QDir().mkpath(dir);
        QVERIFY(run(sz, {QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-mx0"), QStringLiteral("-v2k"), QStringLiteral("-pPW-vol"),
                         dir + QStringLiteral("/game.7z"), QStringLiteral("a.txt"), QStringLiteral("sub")}, payload));
        const Detection d = detect(dir + QStringLiteral("/game.7z.002")); // any volume
        QCOMPARE(d.volumes.scheme, VolumeScheme::Numbered);
        QVERIFY(d.volumes.volumes.size() >= 3);
        QVERIFY(d.volumes.volumes.constFirst().endsWith(QLatin1String("game.7z.001")));
        QCOMPARE(d.format, Format::SevenZip);
        extractsPayload(d, QStringLiteral("PW-vol"), QStringLiteral("vol7z"));
        QFile::rename(dir + QStringLiteral("/game.7z.002"), dir + QStringLiteral("/moved"));
        const Detection gap = detect(dir + QStringLiteral("/game.7z.001"));
        QCOMPARE(gap.volumes.missing, QStringList{QStringLiteral("game.7z.002")});
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-vol-gap"));
        const Result r = extract(gap, opt, {});
        QCOMPARE(r.status, Status::MissingVolumes);
        QVERIFY(r.message.contains(QLatin1String("game.7z.002")));
    }

    void rarParts()
    {
        if (!rarDecode)
            QSKIP("7zz without RAR support");
        const Detection d = detect(QStringLiteral(ERABU_FIXTURES "/rar/rar5-vols.part2.rar"));
        QCOMPARE(d.volumes.scheme, VolumeScheme::RarPart);
        QCOMPARE(d.volumes.volumes.size(), 3);
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-rarparts"));
        const Result r = extract(d, opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QVERIFY(files(opt.destination).contains(QStringLiteral("vols/bigfile.txt")));
    }

    // ---- disguises (every carrier is a real, playable video) ----------------------------------------------------

    void renamed()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const QString f = make(QStringLiteral("plain.7z"), {QStringLiteral("-t7z")});
        const QString disguised = path(QStringLiteral("movie.mp4"));
        QFile::copy(f, disguised);
        const Detection d = detect(disguised);
        QCOMPARE(d.format, Format::SevenZip);
        QCOMPARE(d.disguise, Disguise::Renamed);
        extractsPayload(d, {}, QStringLiteral("renamed"));
        const QString noExt = path(QStringLiteral("删除这段"));
        QFile::copy(make(QStringLiteral("plain.zip"), {QStringLiteral("-tzip")}), noExt);
        QCOMPARE(detect(noExt).disguise, Disguise::Renamed);
        extractsPayload(detect(noExt), {}, QStringLiteral("noext"));
    }

    void appended_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("carrier");
        QTest::newRow("zip after mp4") << QStringLiteral("zip") << QStringLiteral("mp4");
        QTest::newRow("7z after mp4") << QStringLiteral("7z") << QStringLiteral("mp4");
        QTest::newRow("7z after mkv") << QStringLiteral("7z") << QStringLiteral("mkv");
        QTest::newRow("zip after jpg") << QStringLiteral("zip") << QStringLiteral("jpg");
        QTest::newRow("7z after png") << QStringLiteral("7z") << QStringLiteral("png");
    }
    void appended()
    {
        QFETCH(QString, type);
        QFETCH(QString, carrier);
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        const QString archive = make(QStringLiteral("app.") + type, {QStringLiteral("-t") + type, QStringLiteral("-pPW-app")});
        QString media = mp4;
        if (carrier != QLatin1String("mp4")) {
            media = path(QStringLiteral("frame.") + carrier);
            QStringList args{QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"), mp4};
            if (carrier != QLatin1String("mkv"))
                args << QStringLiteral("-frames:v") << QStringLiteral("1");
            else
                args << QStringLiteral("-c") << QStringLiteral("copy");
            args << QStringLiteral("-y") << media;
            QVERIFY(run(ffmpeg, args));
        }
        const QString f = path(QStringLiteral("seed-%1-%2.%3").arg(type, carrier, carrier));
        writeFile(f, readFile(media) + readFile(archive));
        QVERIFY2(playable(f), "the carrier must still play/decode");
        const Detection d = detect(f);
        QVERIFY2(d.isArchive(), qPrintable(f));
        QCOMPARE(d.format, type == QLatin1String("zip") ? Format::Zip : Format::SevenZip);
        QCOMPARE(d.disguise, Disguise::Appended);
        QCOMPARE(d.payload.offset, QFileInfo(media).size());
        QVERIFY(d.description.contains(carrier == QLatin1String("mp4") || carrier == QLatin1String("mkv") ? QStringLiteral("视频") : QStringLiteral("图片")));
        extractsPayload(d, QStringLiteral("PW-app"), QStringLiteral("app-%1-%2").arg(type, carrier));
    }

    void apateMask_data()
    {
        QTest::addColumn<QString>("type");
        QTest::newRow("7z") << QStringLiteral("7z");
        QTest::newRow("zip") << QStringLiteral("zip");
    }
    void apateMask()
    {
        QFETCH(QString, type);
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        // a payload bigger than the mask, as with real games
        writeFile(payload + QStringLiteral("/sub/big.bin"), randomBytes(64 * 1024, 3));
        const QString archive = make(QStringLiteral("apate.") + type, {QStringLiteral("-t") + type, QStringLiteral("-mx0"), QStringLiteral("-pPW-apate")});
        QFile::remove(payload + QStringLiteral("/sub/big.bin"));
        const QByteArray original = readFile(archive);
        const QString f = path(QStringLiteral("apate-%1.mp4").arg(type));
        writeFile(f, apate(original, readFile(mp4)));
        QVERIFY2(playable(f), "Apate output plays as the mask video");
        const QByteArray before = QCryptographicHash::hash(readFile(f), QCryptographicHash::Sha256);
        const Detection d = detect(f);
        QCOMPARE(d.disguise, Disguise::Apate);
        QCOMPARE(d.format, type == QLatin1String("zip") ? Format::Zip : Format::SevenZip);
        QVERIFY(d.description.contains(QStringLiteral("Apate")));
        ExtractOptions opt;
        opt.open.password = key("PW-apate");
        opt.destination = path(QStringLiteral("out-apate-") + type);
        const Result r = extract(d, opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/a.txt")), QByteArray("hello archive\n"));
        QCOMPARE(QCryptographicHash::hash(readFile(f), QCryptographicHash::Sha256), before); // the file is untouched
    }

    void containerBox_data()
    {
        QTest::addColumn<QString>("how");
        QTest::newRow("mp4 free box") << QStringLiteral("free");
        QTest::newRow("mp4 uuid box") << QStringLiteral("uuid");
        QTest::newRow("mkv attachment") << QStringLiteral("mkv");
    }
    void containerBox()
    {
        QFETCH(QString, how);
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        const QString archive = make(QStringLiteral("box.7z"), {QStringLiteral("-t7z"), QStringLiteral("-pPW-box")});
        const QString f = path(QStringLiteral("box-%1.%2").arg(how, how == QLatin1String("mkv") ? QStringLiteral("mkv") : QStringLiteral("mp4")));
        if (how == QLatin1String("mkv")) {
            QVERIFY(run(ffmpeg, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"), mp4, QStringLiteral("-attach"), archive,
                                 QStringLiteral("-metadata:s:t"), QStringLiteral("mimetype=application/octet-stream"), QStringLiteral("-c"),
                                 QStringLiteral("copy"), QStringLiteral("-y"), f}));
        } else {
            // a box at the top level of the mp4: [size][type](uuid: 16 bytes)[archive], then the rest of the video
            const QByteArray video = readFile(mp4);
            const QByteArray data = readFile(archive);
            QByteArray box(4, 0);
            const QByteArray extra = how == QLatin1String("uuid") ? randomBytes(16, 9) : QByteArray();
            qToBigEndian<quint32>(quint32(8 + extra.size() + data.size()), box.data());
            box += how.toLatin1() + extra + data;
            const quint32 ftyp = qFromBigEndian<quint32>(video.constData());
            // after ftyp, so the box sits between real boxes (moov/mdat offsets in stco shift: put it at the end
            // instead when the file has its mdat after ftyp)
            writeFile(f, video + box);
            Q_UNUSED(ftyp);
        }
        QVERIFY2(playable(f), "the video still plays");
        const Detection d = detect(f);
        QCOMPARE(d.format, Format::SevenZip);
        QCOMPARE(d.disguise, Disguise::ContainerBox);
        QVERIFY(d.description.contains(QStringLiteral("视频")));
        extractsPayload(d, QStringLiteral("PW-box"), QStringLiteral("box-") + how);
    }

    void deepScanAndParser()
    {
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        // a 7z in the middle of junk inside an mdat-less, unknown carrier: no structure explains it
        const QString archive = make(QStringLiteral("mid.7z"), {QStringLiteral("-t7z")});
        const QString f = path(QStringLiteral("mid.dat"));
        writeFile(f, randomBytes(3 * 1024 * 1024, 11) + readFile(archive) + randomBytes(4096, 12));
        QVERIFY(!detect(f, DetectDepth::Quick).isArchive());
        const Detection d = detect(f, DetectDepth::Deep);
        QCOMPARE(d.disguise, Disguise::Embedded);
        QCOMPARE(d.payload.offset, 3 * 1024 * 1024);
        extractsPayload(d, {}, QStringLiteral("mid"));
        // 7zz -t# finds formats the scan does not look for (an xz stream after junk)
        const QString xz = path(QStringLiteral("p.xz"));
        QVERIFY(run(sz, {QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-txz"), xz, QStringLiteral("a.txt")}, payload));
        const QString g = path(QStringLiteral("xz-after.bin"));
        writeFile(g, randomBytes(100000, 13) + readFile(xz));
        const Detection dx = detect(g, DetectDepth::Deep);
        QCOMPARE(dx.format, Format::Xz);
        QCOMPARE(dx.payload.offset, 100000);
    }

    // ---- volume sets that wear a disguise (#29) ------------------------------------------------------------------

    void disguisedVolumes_data()
    {
        QTest::addColumn<QString>("how");
        QTest::newRow("renamed a.mp4 + a.mp4.002") << QStringLiteral("renamed");
        QTest::newRow("tail scribbled x.7z.001删") << QStringLiteral("scribbled");
        QTest::newRow("each part after a video") << QStringLiteral("appended");
        QTest::newRow("each part Apate") << QStringLiteral("apate");
    }
    void disguisedVolumes()
    {
        QFETCH(QString, how);
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        const QString dir = path(QStringLiteral("dv-") + how);
        const QStringList vols = split7z(dir, QStringLiteral("64k"), QStringLiteral("PW-dv"));
        QVERIFY(vols.size() >= 3);
        QStringList names;
        for (int i = 0; i < vols.size(); ++i) {
            QString name;
            QByteArray bytes = readFile(vols[i]);
            if (how == QLatin1String("renamed")) {
                name = i == 0 ? QStringLiteral("a.mp4") : QStringLiteral("a.mp4.%1").arg(i + 1, 3, 10, QLatin1Char('0'));
            } else if (how == QLatin1String("scribbled")) {
                name = QFileInfo(vols[i]).fileName() + QStringLiteral("删");
            } else if (how == QLatin1String("appended")) {
                name = QStringLiteral("clip.part%1.mp4").arg(i + 1);
                bytes = readFile(mp4) + bytes;
            } else {
                name = QStringLiteral("clip.part%1.mp4").arg(i + 1);
                bytes = apate(bytes, readFile(mp4));
            }
            QFile::remove(vols[i]);
            writeFile(dir + QLatin1Char('/') + name, bytes);
            names.append(dir + QLatin1Char('/') + name);
            if (how == QLatin1String("appended") || how == QLatin1String("apate"))
                QVERIFY2(playable(names.last()), "every part plays as the video");
        }
        for (const QString &from : {names.constFirst(), names.constLast()}) { // any part finds the whole set
            const Detection d = detect(from);
            QVERIFY2(d.isArchive(), qPrintable(from + QStringLiteral(": ") + d.description));
            QCOMPARE(d.format, Format::SevenZip);
            QCOMPARE(d.volumes.volumes, names);
            QVERIFY(d.volumes.complete());
            QVERIFY(d.volumes.renamedParts);
            extractsPayload(d, QStringLiteral("PW-dv"), QStringLiteral("dv-%1-%2").arg(how).arg(from == names.constFirst()));
        }
        // a part in the middle is gone: reported by name
        QVERIFY(QFile::rename(names[1], dir + QStringLiteral("/moved")));
        const Detection gap = detect(names.constFirst());
        QCOMPARE(gap.volumes.missing, QStringList{QFileInfo(names[1]).fileName()});
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-dv-gap-") + how);
        QCOMPARE(extract(gap, opt, {}).status, Status::MissingVolumes);
        QVERIFY(QFile::rename(dir + QStringLiteral("/moved"), names[1]));
        // the last part is gone: the 7z length says one more is needed
        QVERIFY(QFile::rename(names.constLast(), dir + QStringLiteral("/moved")));
        const Detection shortSet = detect(names.constFirst());
        QCOMPARE(shortSet.volumes.missing, QStringList{QFileInfo(names.constLast()).fileName()});
        QVERIFY(QFile::rename(dir + QStringLiteral("/moved"), names.constLast()));
    }

    // independent whole archives with numbers in their names are no volume set (i0.zip, i1.zip, i10.zip .. i15.zip)
    void standaloneNumbered_data()
    {
        QTest::addColumn<QString>("ext");
        QTest::newRow("zip") << QStringLiteral("zip");
        QTest::newRow("7z") << QStringLiteral("7z");
    }
    void standaloneNumbered()
    {
        QFETCH(QString, ext);
        const QString one = make(QStringLiteral("standalone.") + ext, {QStringLiteral("-t") + ext});
        if (one.isEmpty())
            QSKIP("no 7zz");
        const QString dir = path(QStringLiteral("standalone-") + ext);
        QDir(dir).removeRecursively();
        const QByteArray bytes = readFile(one);
        for (int i = 0; i <= 15; ++i)
            writeFile(dir + QStringLiteral("/i%1.").arg(i) + ext, bytes);
        auto alone = [&](const QString &name) {
            const Detection d = detect(dir + QLatin1Char('/') + name);
            QVERIFY2(d.isArchive(), qPrintable(name + QStringLiteral(": ") + d.description));
            QVERIFY2(d.volumes.missing.isEmpty(), qPrintable(name + QStringLiteral(" missing: ") + d.volumes.missing.join(QLatin1Char(' '))));
            QVERIFY2(d.volumes.volumes.size() <= 1, qPrintable(name + QStringLiteral(" grouped: ") + d.volumes.volumes.join(QLatin1Char(' '))));
            extractsPayload(d, {}, QStringLiteral("standalone-%1-%2").arg(ext, name));
        };
        for (const QString &n : {QStringLiteral("i10."), QStringLiteral("i1."), QStringLiteral("i0."), QStringLiteral("i15.")})
            alone(n + ext);
        // only the two-digit ones left: a padded reading (i01 .. i09 missing) is still refused by the bytes
        for (int i = 0; i <= 9; ++i)
            QVERIFY(QFile::remove(dir + QStringLiteral("/i%1.").arg(i) + ext));
        alone(QStringLiteral("i10.") + ext);
        alone(QStringLiteral("i12.") + ext);
    }

    void rarVolumesApate()
    {
        if (!rarDecode || mp4.isEmpty())
            QSKIP("needs 7zz with RAR and ffmpeg");
        const QString dir = path(QStringLiteral("rar-apate"));
        QStringList names;
        for (int i = 1; i <= 3; ++i) {
            const QByteArray part = readFile(QStringLiteral(ERABU_FIXTURES "/rar/rar5-vols.part%1.rar").arg(i));
            names.append(dir + QStringLiteral("/vols.part%1.mp4").arg(i));
            writeFile(names.last(), apate(part, readFile(mp4)));
            QVERIFY(playable(names.last()));
        }
        const Detection d = detect(names[1]);
        QCOMPARE(d.format, Format::Rar5);
        QCOMPARE(d.disguise, Disguise::Apate);
        QCOMPARE(d.volumes.volumes, names);
        QCOMPARE(d.volumes.parts.size(), 3);
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-rar-apate"));
        const Result r = extract(d, opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QVERIFY(files(opt.destination).contains(QStringLiteral("vols/bigfile.txt")));
        QVERIFY(QDir(opt.destination).entryList({QStringLiteral(".hx-erabu-*")}, QDir::AllEntries | QDir::Hidden).isEmpty());
    }

    // ---- byte obfuscation and repaired heads ---------------------------------------------------------------------

    void obfuscation_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("how");
        QTest::addColumn<int>("limit");
        QTest::newRow("7z reversed") << QStringLiteral("7z") << QStringLiteral("reverse") << -1;
        QTest::newRow("7z NOT 60 B (Header Flipper)") << QStringLiteral("7z") << QStringLiteral("ff") << 60;
        QTest::newRow("7z XOR 5A 1 MiB (文件破坏器)") << QStringLiteral("7z") << QStringLiteral("5a") << 1024 * 1024;
        QTest::newRow("7z XOR 12 34 whole") << QStringLiteral("7z") << QStringLiteral("1234") << -1;
        QTest::newRow("7z +3 whole") << QStringLiteral("7z") << QStringLiteral("add3") << -1;
        QTest::newRow("zip NOT whole") << QStringLiteral("zip") << QStringLiteral("ff") << -1;
        QTest::newRow("zip XOR 5A 1 MiB") << QStringLiteral("zip") << QStringLiteral("5a") << 1024 * 1024;
        QTest::newRow("zip NOT 60 B") << QStringLiteral("zip") << QStringLiteral("ff") << 60;
        QTest::newRow("zip reversed") << QStringLiteral("zip") << QStringLiteral("reverse") << -1;
        QTest::newRow("rar5 NOT 60 B") << QStringLiteral("rar5") << QStringLiteral("ff") << 60;
        QTest::newRow("rar5 XOR 5A whole") << QStringLiteral("rar5") << QStringLiteral("5a") << -1;
    }
    void obfuscation()
    {
        QFETCH(QString, type);
        QFETCH(QString, how);
        QFETCH(int, limit);
        if (sz.isEmpty() || (type == QLatin1String("rar5") && !rarDecode))
            QSKIP("needs 7zz (with RAR)");
        QByteArray original;
        if (type == QLatin1String("rar5")) {
            original = readFile(QStringLiteral(ERABU_FIXTURES "/rar/rar5-psw.rar"));
        } else {
            // bigger than 1 MiB and several entries, so the obfuscated range is proven by the structure
            writeFile(payload + QStringLiteral("/sub/big.bin"), randomBytes(1536 * 1024, 5));
            original = readFile(make(QStringLiteral("obf.") + type, {QStringLiteral("-t") + type, QStringLiteral("-mx0"), QStringLiteral("-pPW-obf")}));
            QFile::remove(payload + QStringLiteral("/sub/big.bin"));
        }
        QByteArray bytes = original;
        const qint64 n = limit < 0 ? bytes.size() : std::min<qint64>(limit, bytes.size());
        if (how == QLatin1String("reverse")) {
            std::reverse(bytes.begin(), bytes.end());
        } else if (how == QLatin1String("add3")) {
            for (qint64 i = 0; i < n; ++i)
                bytes[i] = char(quint8(bytes[i]) + 3);
        } else {
            const QByteArray k = QByteArray::fromHex(how.toLatin1());
            for (qint64 i = 0; i < n; ++i)
                bytes[i] = char(bytes[i] ^ k[i % k.size()]);
        }
        const QString f = path(QStringLiteral("obf-%1-%2-%3.bin").arg(type, how).arg(limit));
        writeFile(f, bytes);
        const Detection d = detect(f);
        QVERIFY2(d.isArchive(), qPrintable(f));
        QCOMPARE(d.disguise, Disguise::Obfuscated);
        QCOMPARE(d.payload.obfuscation.limit, how == QLatin1String("reverse") ? qint64(-1) : qint64(limit));
        if (type == QLatin1String("rar5")) {
            QCOMPARE(d.format, Format::Rar5);
            ExtractOptions opt;
            opt.open.password = key("password");
            opt.destination = path(QStringLiteral("out-obf-rar-") + how);
            const Result r = extract(d, opt, {});
            QVERIFY2(r.ok(), qPrintable(r.message));
            QCOMPARE(files(opt.destination), (QStringList{QStringLiteral("stest1.txt"), QStringLiteral("stest2.txt")}));
        } else {
            QCOMPARE(d.format, type == QLatin1String("zip") ? Format::Zip : Format::SevenZip);
            extractsPayload(d, QStringLiteral("PW-obf"), QStringLiteral("obf-%1-%2-%3").arg(type, how).arg(limit));
        }
    }

    void wipedHeader_data()
    {
        QTest::addColumn<QString>("type");
        QTest::newRow("7z signature zeroed") << QStringLiteral("7z");
        QTest::newRow("zip local header wiped") << QStringLiteral("zip");
        QTest::newRow("zip signature changed") << QStringLiteral("zipsig");
        QTest::newRow("rar5 signature zeroed") << QStringLiteral("rar5");
        QTest::newRow("rar4 signature changed") << QStringLiteral("rar4");
    }
    void wipedHeader()
    {
        QFETCH(QString, type);
        if (sz.isEmpty() || (type.startsWith(QLatin1String("rar")) && !rarDecode))
            QSKIP("needs 7zz (with RAR)");
        QByteArray bytes;
        if (type == QLatin1String("rar5")) {
            bytes = readFile(QStringLiteral(ERABU_FIXTURES "/rar/rar5-psw.rar"));
            bytes.replace(0, 8, QByteArray(8, '\0'));
        } else if (type == QLatin1String("rar4")) {
            bytes = readFile(QStringLiteral(ERABU_FIXTURES "/rar/rar3-comment-psw.rar"));
            bytes.replace(0, 7, QByteArray("RAR!\x1A\x07\x00", 7).toLower());
        } else {
            const bool zip = type.startsWith(QLatin1String("zip"));
            bytes = readFile(make(QStringLiteral("wiped.") + (zip ? QStringLiteral("zip") : QStringLiteral("7z")),
                                  {zip ? QStringLiteral("-tzip") : QStringLiteral("-t7z"), QStringLiteral("-pPW-wipe")}));
            if (type == QLatin1String("zip")) // the whole first local header incl. its name
                bytes.replace(0, 30 + qFromLittleEndian<quint16>(bytes.constData() + 26), QByteArray(30 + qFromLittleEndian<quint16>(bytes.constData() + 26), '\0'));
            else
                bytes.replace(0, zip ? 4 : 6, zip ? QByteArray("ZIP!") : QByteArray(6, '\0'));
        }
        const QString f = path(QStringLiteral("wiped-") + type);
        writeFile(f, bytes);
        const Detection d = detect(f);
        QVERIFY2(d.isArchive(), qPrintable(f));
        QCOMPARE(d.disguise, Disguise::Repaired);
        ExtractOptions opt;
        opt.open.password = type.startsWith(QLatin1String("rar")) ? key("password") : key("PW-wipe");
        opt.destination = path(QStringLiteral("out-wiped-") + type);
        const Result r = extract(d, opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        if (type.startsWith(QLatin1String("rar")))
            QVERIFY(files(opt.destination).size() >= 2);
        else
            QCOMPARE(readFile(opt.destination + QStringLiteral("/a.txt")), QByteArray("hello archive\n"));
    }

    void zipPseudoEncryption_data()
    {
        QTest::addColumn<QString>("method");
        QTest::newRow("deflate") << QStringLiteral("-mm=Deflate");
        QTest::newRow("stored") << QStringLiteral("-mx0");
    }
    void zipPseudoEncryption()
    {
        QFETCH(QString, method);
        if (sz.isEmpty())
            QSKIP("no 7zz");
        QByteArray bytes = readFile(make(QStringLiteral("pseudo.zip"), {QStringLiteral("-tzip"), method}));
        // set the encryption bit in every local header and directory entry (坏坏包 "加密标记切换", CTF 伪加密)
        for (qsizetype i = 0; (i = bytes.indexOf(QByteArray("PK\x03\x04", 4), i)) >= 0; i += 4)
            bytes[i + 6] = char(bytes[i + 6] | 1);
        for (qsizetype i = 0; (i = bytes.indexOf(QByteArray("PK\x01\x02", 4), i)) >= 0; i += 4)
            bytes[i + 8] = char(bytes[i + 8] | 1);
        const QString f = path(QStringLiteral("pseudo.zip"));
        writeFile(f, bytes);
        const Detection d = detect(f);
        QCOMPARE(d.format, Format::Zip);
        QCOMPARE(d.disguise, Disguise::Repaired);
        QVERIFY(d.description.contains(QStringLiteral("伪加密")));
        QCOMPARE(probeEncryption(d)->data, false);
        extractsPayload(d, {}, QStringLiteral("pseudo") + method);
    }

    // ---- archives inside the carrier's structure ----------------------------------------------------------------

    void insideMp4_data()
    {
        QTest::addColumn<QString>("how");
        QTest::newRow("mdat tail after the media") << QStringLiteral("mdattail");
        QTest::newRow("mdat head, chunk offsets shifted") << QStringLiteral("mdathead");
        QTest::newRow("隐写者 mp4: free box after the video") << QStringLiteral("steg-mp4");
        QTest::newRow("隐写者 zarchiver: free box after ftyp, offsets shifted") << QStringLiteral("steg-zarchiver");
        QTest::newRow("隐写者 mkv: zip + random attachment") << QStringLiteral("steg-mkv");
    }
    void insideMp4()
    {
        QFETCH(QString, how);
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        const bool zip = how.startsWith(QLatin1String("steg"));
        const QString archive = make(QStringLiteral("inside.") + (zip ? QStringLiteral("zip") : QStringLiteral("7z")),
                                     {zip ? QStringLiteral("-tzip") : QStringLiteral("-t7z"), QStringLiteral("-pPW-in")});
        const QByteArray data = readFile(archive);
        QByteArray video = readFile(mp4);
        const QString f = path(QStringLiteral("inside-") + how + (how == QLatin1String("steg-mkv") ? QStringLiteral(".mkv") : QStringLiteral(".mp4")));
        const qint64 mdat = boxAt(video, "mdat");
        QVERIFY(mdat > 0 && boxAt(video, "moov") > mdat); // ffmpeg's default layout: ftyp free mdat moov
        const quint32 mdatSize = qFromBigEndian<quint32>(video.constData() + mdat);
        auto box = [](const char *type, const QByteArray &body) {
            QByteArray b(4, 0);
            qToBigEndian<quint32>(quint32(8 + body.size()), b.data());
            return b + QByteArray(type) + body;
        };
        if (how == QLatin1String("mdattail")) {
            video.insert(mdat + mdatSize, data);
            qToBigEndian<quint32>(mdatSize + quint32(data.size()), video.data() + mdat);
        } else if (how == QLatin1String("mdathead")) {
            video.insert(mdat + 8, data);
            qToBigEndian<quint32>(mdatSize + quint32(data.size()), video.data() + mdat);
            QVERIFY(shiftChunkOffsets(video, data.size()));
        } else if (how == QLatin1String("steg-mp4")) {
            video += box("free", randomBytes(200, 21) + data);
        } else if (how == QLatin1String("steg-zarchiver")) {
            const QByteArray free = box("free", randomBytes(100, 22) + data);
            const qint64 ftypEnd = qFromBigEndian<quint32>(video.constData());
            video.insert(ftypEnd, free);
            QVERIFY(shiftChunkOffsets(video, free.size()));
        }
        if (how == QLatin1String("steg-mkv")) {
            const QString junk = path(QStringLiteral("junk.bin"));
            writeFile(junk, randomBytes(8192, 23));
            QVERIFY(run(ffmpeg, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"), mp4, QStringLiteral("-attach"), archive,
                                 QStringLiteral("-attach"), junk, QStringLiteral("-metadata:s:t:0"), QStringLiteral("mimetype=application/zip"),
                                 QStringLiteral("-metadata:s:t:1"), QStringLiteral("mimetype=application/octet-stream"), QStringLiteral("-c"),
                                 QStringLiteral("copy"), QStringLiteral("-y"), f}));
        } else {
            writeFile(f, video);
        }
        QVERIFY2(playable(f), "the video still plays");
        const Detection d = detect(f);
        QVERIFY2(d.isArchive(), qPrintable(f));
        QCOMPARE(d.format, zip ? Format::Zip : Format::SevenZip);
        QVERIFY(d.disguise == Disguise::ContainerBox || d.disguise == Disguise::Appended);
        if (how.startsWith(QLatin1String("mdat")))
            QVERIFY2(d.description.contains(QStringLiteral("mdat")), qPrintable(d.description));
        extractsPayload(d, QStringLiteral("PW-in"), QStringLiteral("inside-") + how);
    }

    void insideImage_data()
    {
        QTest::addColumn<QString>("how");
        QTest::newRow("png private chunk") << QStringLiteral("png");
        QTest::newRow("jpeg COM segment") << QStringLiteral("jpg");
    }
    void insideImage()
    {
        QFETCH(QString, how);
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        const QString image = path(QStringLiteral("still.") + how);
        QVERIFY(run(ffmpeg, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"), mp4, QStringLiteral("-frames:v"), QStringLiteral("1"),
                             QStringLiteral("-y"), image}));
        QByteArray bytes = readFile(image);
        const QByteArray data = readFile(make(QStringLiteral("img.zip"), {QStringLiteral("-tzip"), QStringLiteral("-pPW-img")}));
        if (how == QLatin1String("png")) {
            QByteArray chunk(4, 0);
            qToBigEndian<quint32>(quint32(data.size()), chunk.data());
            const QByteArray typed = QByteArray("prVt") + data;
            QByteArray crc(4, 0);
            qToBigEndian<quint32>(crc32Of(typed), crc.data());
            bytes.insert(33, chunk + typed + crc); // after IHDR (8 + 25)
        } else {
            QVERIFY(data.size() < 65000);
            QByteArray seg("\xFF\xFE", 2);
            seg.append(char((data.size() + 2) >> 8)).append(char((data.size() + 2) & 0xFF));
            bytes.insert(2, seg + data);
        }
        const QString f = path(QStringLiteral("inside.") + how);
        writeFile(f, bytes);
        QVERIFY2(playable(f), "the image still decodes");
        const Detection d = detect(f);
        QVERIFY2(d.isArchive(), qPrintable(f));
        QCOMPARE(d.disguise, Disguise::ContainerBox);
        QVERIFY2(d.description.contains(how == QLatin1String("png") ? QStringLiteral("png prVt") : QStringLiteral("jpeg COM")), qPrintable(d.description));
        extractsPayload(d, QStringLiteral("PW-img"), QStringLiteral("img-") + how);
    }

    void apateWithJunk()
    {
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        writeFile(payload + QStringLiteral("/sub/big.bin"), randomBytes(64 * 1024, 4));
        const QByteArray original = readFile(make(QStringLiteral("junk.7z"), {QStringLiteral("-t7z"), QStringLiteral("-mx0")}));
        QFile::remove(payload + QStringLiteral("/sub/big.bin"));
        const QString f = path(QStringLiteral("apate-junk.mp4"));
        writeFile(f, apate(original, readFile(mp4)) + randomBytes(37, 8)); // AntiHash / "echo 0 >>" after Apate
        QVERIFY(playable(f));
        const Detection d = detect(f);
        QCOMPARE(d.disguise, Disguise::Apate);
        QVERIFY(d.description.contains(QStringLiteral("37")));
        extractsPayload(d, {}, QStringLiteral("apate-junk"));
        // the mask longer than the archive: [mask][archive reversed][length]
        const QByteArray small = readFile(make(QStringLiteral("small.zip"), {QStringLiteral("-tzip")}));
        QVERIFY(small.size() < readFile(mp4).size());
        QByteArray rev = small;
        std::reverse(rev.begin(), rev.end());
        QByteArray len(4, 0);
        qToLittleEndian<qint32>(qint32(readFile(mp4).size()), len.data());
        const QString g = path(QStringLiteral("apate-small.mp4"));
        writeFile(g, readFile(mp4) + rev + len);
        QVERIFY(playable(g));
        const Detection ds = detect(g);
        QCOMPARE(ds.disguise, Disguise::Apate);
        extractsPayload(ds, {}, QStringLiteral("apate-small"));
    }

    // ---- background detection and the folder marker --------------------------------------------------------------

    void detectJob()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        // found by the full scan, with progress
        const QString archive = make(QStringLiteral("job.7z"), {QStringLiteral("-t7z")});
        const QString f = path(QStringLiteral("job.dat"));
        writeFile(f, randomBytes(20 * 1024 * 1024, 31) + readFile(archive) + randomBytes(1000, 32));
        {
            DetectJob job(f);
            QSignalSpy done(&job, &DetectJob::finished);
            QSignalSpy prog(&job, &DetectJob::progress);
            job.start();
            QVERIFY(done.wait(60000));
            const auto d = done.first().first().value<Detection>();
            QCOMPARE(d.disguise, Disguise::Embedded);
            QCOMPARE(d.payload.offset, 20 * 1024 * 1024);
            QVERIFY(!prog.isEmpty());
        }
        // cancelled: finished with scanEnd short of the size; a resumed scan can pick up there
        const QString big = path(QStringLiteral("sparse.bin"));
        {
            QFile s(big);
            QVERIFY(s.open(QIODevice::WriteOnly));
            QVERIFY(s.resize(qint64(8) * 1024 * 1024 * 1024));
        }
        DetectJob job(big);
        QSignalSpy done(&job, &DetectJob::finished);
        connect(&job, &DetectJob::progress, &job, [&](qint64 doneBytes, qint64 total) {
            QVERIFY(total == QFileInfo(big).size());
            if (doneBytes > 0)
                job.cancel();
        });
        job.start();
        QVERIFY(done.wait(60000));
        const auto d = done.first().first().value<Detection>();
        QVERIFY(!d.isArchive());
        QVERIFY2(d.scanEnd >= 0 && d.scanEnd < QFileInfo(big).size(), qPrintable(QString::number(d.scanEnd)));
        QFile::remove(big);
        // a bounded Deep detection stops at scanLimit
        DetectOptions o;
        o.depth = DetectDepth::Deep;
        o.scanLimit = 4 * 1024 * 1024;
        QCOMPARE(detect(f, o).scanEnd, 4 * 1024 * 1024);
        o.scanFrom = 16 * 1024 * 1024;
        o.scanLimit = -1;
        QCOMPARE(detect(f, o).payload.offset, 20 * 1024 * 1024);
    }

    void archiveMarker()
    {
        if (sz.isEmpty() || mp4.isEmpty())
            QSKIP("needs 7zz and ffmpeg");
        const QString dir = path(QStringLiteral("marker"));
        const QString seed = dir + QStringLiteral("/seed.mp4");
        writeFile(seed, readFile(mp4) + readFile(make(QStringLiteral("mark.7z"), {QStringLiteral("-t7z")})));
        const QString plainVideo = dir + QStringLiteral("/plain.mp4");
        writeFile(plainVideo, readFile(mp4));
        const QString renamed = dir + QStringLiteral("/notes.txt");
        writeFile(renamed, readFile(make(QStringLiteral("mark.zip"), {QStringLiteral("-tzip")})));
        const QString named = dir + QStringLiteral("/real.7z");
        writeFile(named, readFile(path(QStringLiteral("mark.7z"))));
        const QString text = dir + QStringLiteral("/readme.md");
        writeFile(text, QByteArray(4096, 'x'));

        ArchiveMarker marker;
        QSignalSpy marked(&marker, &ArchiveMarker::marked);
        QSignalSpy idle(&marker, &ArchiveMarker::idle);
        marker.request({seed, plainVideo, renamed, named, text, dir});
        QTRY_VERIFY_WITH_TIMEOUT(!idle.isEmpty() && marker.pending() == 0, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!marked.isEmpty(), 5000);
        QHash<QString, ArchiveMark> got;
        for (const auto &args : marked)
            for (const ArchiveMark &m : args.first().value<QList<ArchiveMark>>())
                got.insert(m.path, m);
        QCOMPARE(got.size(), 2);
        QCOMPARE(got.value(seed).format, Format::SevenZip);
        QCOMPARE(got.value(seed).disguise, Disguise::Appended);
        QCOMPARE(got.value(seed).carrierMime, QStringLiteral("video/mp4"));
        QCOMPARE(got.value(renamed).disguise, Disguise::Renamed);
        QVERIFY(marker.cached(plainVideo).has_value());
        QCOMPARE(marker.cached(plainVideo)->format, Format::Unknown);
        QVERIFY(!marker.cached(named).has_value()); // the name already says so: not checked
        // again: from the cache
        marked.clear();
        idle.clear();
        QElapsedTimer t;
        t.start();
        marker.request({seed, plainVideo, renamed});
        QTRY_VERIFY_WITH_TIMEOUT(!idle.isEmpty(), 5000);
        QCOMPARE(marker.pending(), 0);
        int again = 0;
        for (const auto &args : marked)
            again += int(args.first().value<QList<ArchiveMark>>().size());
        QCOMPARE(again, 2);
        // a changed file is checked again
        writeFile(seed, readFile(mp4));
        QVERIFY(!marker.cached(seed).has_value() || marker.cached(seed)->format == Format::Unknown);
    }

    // ---- names ------------------------------------------------------------------------------------------------

    void nameEncodings()
    {
        const QString jp = path(QStringLiteral("jp.zip"));
        const QString cn = path(QStringLiteral("cn.zip"));
        const QString tw = path(QStringLiteral("tw.zip"));
        // raw bytes: テスト/日本語ファイル.txt (CP932), 中文目录/简体文件名.txt (GBK), 繁體中文/檔案說明.txt (Big5)
        writeFile(jp, rawZip({{QByteArray::fromHex("8365835883672f93fa967b8cea837483408343838b2e747874"), "jp"},
                              {QByteArray::fromHex("8351815b83802f835a815b83758366815b835e2e646174"), "x"}}));
        writeFile(cn, rawZip({{QByteArray::fromHex("d6d0cec4c4bfc2bc2fbcf2cce5cec4bcfec3fb2e747874"), "cn"},
                              {QByteArray::fromHex("d3cecfb72fb4e6b5b5cafdbedd2e646174"), "x"}}));
        writeFile(tw, rawZip({{QByteArray::fromHex("c163c5e9a4a4a4e52fc0c9aed7bba1a9fa2e747874"), "tw"}}));
        auto names = [&](const QString &f, const QByteArray &enc = {}) {
            OpenOptions o;
            o.encoding = enc;
            QStringList out;
            for (const Entry &e : listAll(detect(f), o))
                out.append(e.path);
            return out;
        };
        QVERIFY2(names(jp).contains(QStringLiteral("テスト/日本語ファイル.txt")), qPrintable(names(jp).join(u',')));
        QVERIFY2(names(cn).contains(QStringLiteral("中文目录/简体文件名.txt")), qPrintable(names(cn).join(u',')));
        QVERIFY2(names(tw).contains(QStringLiteral("繁體中文/檔案說明.txt")), qPrintable(names(tw).join(u',')));
        // manual switch: the same raw bytes read as GBK are not the Japanese names; decodeName re-reads without a list
        QVERIFY(!names(jp, encodings::Gbk).contains(QStringLiteral("テスト/日本語ファイル.txt")));
        const Entry first = listAll(detect(jp), {}).constFirst();
        QCOMPARE(decodeName(first.rawPath, encodings::ShiftJis), QStringLiteral("テスト/日本語ファイル.txt"));
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-jp"));
        QVERIFY(extract(detect(jp), opt, {}).ok());
        QCOMPARE(readFile(opt.destination + QStringLiteral("/テスト/日本語ファイル.txt")), QByteArray("jp"));
    }

    // ---- nesting and safety -----------------------------------------------------------------------------------

    void nestedAllTheWay()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        // outer zip without a password → inner 7z with one (from the vault) → payload
        const QString inner = make(QStringLiteral("inner.7z"), {QStringLiteral("-t7z"), QStringLiteral("-mhe=on"), QStringLiteral("-pPW-inner")});
        const QString nestDir = path(QStringLiteral("nest"));
        QDir().mkpath(nestDir);
        QFile::copy(inner, nestDir + QStringLiteral("/inner.7z"));
        const QString outer = path(QStringLiteral("outer.zip"));
        QVERIFY(run(sz, {QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-tzip"), outer, QStringLiteral("inner.7z")}, nestDir));
        PasswordVault::instance().add(QStringLiteral("PW-inner"), QStringLiteral("test"));
        ExtractOptions opt;
        opt.recursive = true;
        opt.destination = path(QStringLiteral("out-nest"));
        const Result r = extract(detect(outer), opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        // the inner archive has two top-level entries, so it lands in a folder named after it, and is removed
        QCOMPARE(files(opt.destination), (QStringList{QStringLiteral("inner/a.txt"), QStringLiteral("inner/sub/b.bin")}));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/inner/a.txt")), QByteArray("hello archive\n"));
        PasswordVault::instance().remove(QStringLiteral("PW-inner"));
    }

    void nestedEncryptedInnerSniffed()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        // outer 7z (headers encrypted) → an encrypted zip and a data-encrypted 7z, each with its own password; all
        // three passwords are only in the vault
        PasswordVault &vault = PasswordVault::instance();
        vault.add(QStringLiteral("PW-outer"));
        vault.add(QStringLiteral("PW-zip-in"));
        vault.add(QStringLiteral("PW-7z-in"));
        const QString dir = path(QStringLiteral("nest2"));
        QDir().mkpath(dir);
        QFile::rename(make(QStringLiteral("n-in.zip"), {QStringLiteral("-tzip"), QStringLiteral("-pPW-zip-in")}), dir + QStringLiteral("/one.zip"));
        QFile::rename(make(QStringLiteral("n-in.7z"), {QStringLiteral("-t7z"), QStringLiteral("-pPW-7z-in")}), dir + QStringLiteral("/two.7z"));
        const QString outer = path(QStringLiteral("nest2.7z"));
        QVERIFY(run(sz, {QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-mhe=on"), QStringLiteral("-pPW-outer"), outer,
                         QStringLiteral("one.zip"), QStringLiteral("two.7z")}, dir));
        int asked = 0;
        ExtractOptions opt;
        opt.recursive = true;
        opt.open.askPassword = [&](const PasswordPrompt &) -> std::optional<QString> {
            ++asked;
            return std::nullopt;
        };
        opt.destination = path(QStringLiteral("out-nest2"));
        const Result r = extract(detect(outer), opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(asked, 0);
        QCOMPARE(files(opt.destination), (QStringList{QStringLiteral("one/a.txt"), QStringLiteral("one/sub/b.bin"), QStringLiteral("two/a.txt"),
                                                      QStringLiteral("two/sub/b.bin")}));

        // an inner archive whose password nobody knows is asked about once, then left as it is
        const QString dir3 = path(QStringLiteral("nest3"));
        QDir().mkpath(dir3);
        QFile::rename(make(QStringLiteral("n-unknown.7z"), {QStringLiteral("-t7z"), QStringLiteral("-mhe=on"), QStringLiteral("-pnobody-knows")}),
                      dir3 + QStringLiteral("/locked.7z"));
        const QString outer3 = path(QStringLiteral("nest3.zip"));
        QVERIFY(run(sz, {QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-tzip"), outer3, QStringLiteral("locked.7z")}, dir3));
        opt.destination = path(QStringLiteral("out-nest3"));
        const Result r3 = extract(detect(outer3), opt, {});
        QCOMPARE(asked, 1);
        QVERIFY(r3.message.contains(QStringLiteral("locked.7z")));
        QCOMPARE(files(opt.destination), QStringList{QStringLiteral("locked.7z")});
        vault.remove(QStringLiteral("PW-outer"));
        vault.remove(QStringLiteral("PW-zip-in"));
        vault.remove(QStringLiteral("PW-7z-in"));
    }

    void zipSlipAndLinks()
    {
        const QString slip = path(QStringLiteral("slip.zip"));
        writeFile(slip, rawZip({{"../evil.txt", "x"}, {"/abs.txt", "y"}, {"ok/../../up.txt", "z"}, {"fine.txt", "ok"}}));
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("slip/out"));
        const Result r = extract(detect(slip), opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(r.skippedUnsafe.size(), 3);
        QCOMPARE(files(path(QStringLiteral("slip"))), QStringList{QStringLiteral("out/fine.txt")});
        // a link that points out of the destination is dropped; one inside stays
        const QString tarTool = tool("tar");
        if (tarTool.isEmpty())
            QSKIP("no tar");
        const QString src = path(QStringLiteral("links"));
        QDir().mkpath(src);
        writeFile(src + QStringLiteral("/real.txt"), "r");
        QFile::link(QStringLiteral("/etc/passwd"), src + QStringLiteral("/out-link"));
        QFile::link(QStringLiteral("real.txt"), src + QStringLiteral("/in-link"));
        const QString tar = path(QStringLiteral("links.tar"));
        QVERIFY(run(tarTool, {QStringLiteral("-cf"), tar, QStringLiteral("real.txt"), QStringLiteral("out-link"), QStringLiteral("in-link")}, src));
        ExtractOptions lo;
        lo.destination = path(QStringLiteral("out-links"));
        const Result lr = extract(detect(tar), lo, {});
        QVERIFY2(lr.ok(), qPrintable(lr.message));
        QVERIFY(lr.skippedUnsafe.contains(QStringLiteral("out-link")));
        QVERIFY(!QFileInfo(lo.destination + QStringLiteral("/out-link")).isSymLink());
        QVERIFY(QFileInfo(lo.destination + QStringLiteral("/in-link")).isSymLink());
        if (rarDecode) {
            ExtractOptions ro;
            ro.destination = path(QStringLiteral("out-evil-rar"));
            const Result rr = extract(detect(QStringLiteral(ERABU_FIXTURES "/rar/rar5-evil-symlink-traversal.rar")), ro, {});
            QVERIFY2(rr.ok(), qPrintable(rr.message));
            QVERIFY(!rr.skippedUnsafe.isEmpty());
            QVERIFY(!QFileInfo::exists(path(QStringLiteral("pwned.txt"))));
        }
    }

    void conflicts()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const Detection d = detect(make(QStringLiteral("c.zip"), {QStringLiteral("-tzip")}));
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-conflict"));
        writeFile(opt.destination + QStringLiteral("/a.txt"), "mine");
        QVERIFY(extract(d, opt, {}).ok()); // KeepBoth
        QCOMPARE(readFile(opt.destination + QStringLiteral("/a.txt")), QByteArray("mine"));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/a (2).txt")), QByteArray("hello archive\n"));
        opt.conflicts = ConflictPolicy::Skip;
        QVERIFY(extract(d, opt, {}).ok());
        QVERIFY(!QFileInfo::exists(opt.destination + QStringLiteral("/a (3).txt")));
        opt.conflicts = ConflictPolicy::Overwrite;
        QVERIFY(extract(d, opt, {}).ok());
        QCOMPARE(readFile(opt.destination + QStringLiteral("/a.txt")), QByteArray("hello archive\n"));

        // Ask: the question carries the entry and both sides' size and time
        writeFile(opt.destination + QStringLiteral("/a.txt"), "mine");
        QFile::remove(opt.destination + QStringLiteral("/sub/b.bin"));
        writeFile(opt.destination + QStringLiteral("/sub/b.bin"), "x");
        const QDateTime old = QDateTime::currentDateTime().addDays(-3);
        {
            QFile f(opt.destination + QStringLiteral("/a.txt"));
            QVERIFY(f.open(QIODevice::Append));
            QVERIFY(f.setFileTime(old, QFileDevice::FileModificationTime));
        }
        QList<Conflict> asked;
        opt.conflicts = ConflictPolicy::Ask;
        opt.resolve = [&](const Conflict &c) {
            asked.append(c);
            return ConflictAnswer::Skip;
        };
        QVERIFY(extract(d, opt, {}).ok());
        QCOMPARE(asked.size(), 2);
        std::sort(asked.begin(), asked.end(), [](const Conflict &a, const Conflict &b) { return a.entryPath < b.entryPath; });
        QCOMPARE(asked[0].entryPath, QStringLiteral("a.txt"));
        QCOMPARE(asked[0].target, QDir(opt.destination).canonicalPath() + QStringLiteral("/a.txt"));
        QCOMPARE(asked[0].incomingSize, qint64(14));
        QCOMPARE(asked[0].existingSize, qint64(4));
        QVERIFY(qAbs(asked[0].existingModified.secsTo(old)) < 3);
        QVERIFY(asked[0].incomingModified.isValid());
        QVERIFY(!asked[0].incomingIsDir && !asked[0].existingIsDir);
        QCOMPARE(asked[1].entryPath, QStringLiteral("sub/b.bin"));
        QCOMPARE(asked[1].incomingSize, qint64(5000));
        QCOMPARE(asked[1].existingSize, qint64(1));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/a.txt")), QByteArray("mine")); // skipped

        // the job hands the same Conflict to the UI thread and waits for answerConflict()
        ExtractOptions jo = opt;
        jo.resolve = {};
        ExtractJob job(d, jo);
        QSignalSpy conflict(&job, &ExtractJob::conflict);
        QSignalSpy done(&job, &ExtractJob::finished);
        connect(&job, &ExtractJob::conflict, &job, [&](const Conflict &c) {
            job.answerConflict(c.entryPath == QLatin1String("a.txt") ? ConflictAnswer::Overwrite : ConflictAnswer::Skip);
        });
        job.start();
        QVERIFY(done.wait(20000));
        QCOMPARE(conflict.size(), 2);
        QVERIFY(done.at(0).at(0).value<Result>().ok());
        QCOMPARE(readFile(opt.destination + QStringLiteral("/a.txt")), QByteArray("hello archive\n"));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/sub/b.bin")), QByteArray("x"));
    }

    // ---- stream-only formats are read once ---------------------------------------------------------------------

    void streamSinglePass()
    {
        const QString tarTool = tool("tar");
        if (tarTool.isEmpty())
            QSKIP("no tar");
        // 8 MiB that do not compress: a second read of the .tar.gz would show as another ~8 MiB read
        const QString src = path(QStringLiteral("stream-src"));
        writeFile(src + QStringLiteral("/big.bin"), randomBytes(8 << 20, 11));
        writeFile(src + QStringLiteral("/note.txt"), "stream\n");
        // a CP932 name, as old Japanese tools write it
        const QByteArray sjis("\x83\x65\x83\x58\x83\x67.txt"); // テスト.txt
        {
            const int fd = ::open(QFile::encodeName(src).constData(), O_RDONLY);
            QVERIFY(fd >= 0);
            const int f = ::openat(fd, sjis.constData(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            QVERIFY(f >= 0);
            QCOMPARE(::write(f, "jp", 2), ssize_t(2));
            ::close(f);
            ::close(fd);
        }
        const QString tgz = path(QStringLiteral("stream.tar.gz"));
        QVERIFY(run(tarTool, {QStringLiteral("-czf"), tgz, QStringLiteral(".")}, src));
        const Detection d = detect(tgz);
        QCOMPARE(d.format, Format::Gzip);
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-stream"));
        QList<Progress> seen;
        const qint64 before = bytesRead();
        const Result r = extract(d, opt, [&](const Progress &p) { seen.append(p); });
        const qint64 read = bytesRead() - before;
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/big.bin")), readFile(src + QStringLiteral("/big.bin")));
        QCOMPARE(readFile(opt.destination + QStringLiteral("/テスト.txt")), QByteArray("jp"));
        const qint64 size = QFileInfo(tgz).size();
        QVERIFY2(read < size + size / 2, qPrintable(QStringLiteral("read %1 bytes of a %2-byte archive").arg(read).arg(size)));
        qInfo("STREAM read %lld bytes for a %lld-byte tar.gz", read, size);
        // progress: compressed bytes read of the archive's size; the file count is not known in one pass
        QVERIFY(!seen.isEmpty());
        QCOMPARE(seen.constLast().totalBytes, size);
        QVERIFY(seen.constLast().doneBytes > size / 2);
        QCOMPARE(seen.constLast().totalFiles, -1);

        // the bomb and unsafe checks still hold while writing: 64 MiB of zeros in a small .tar.gz
        writeFile(src + QStringLiteral("/zeros.bin"), QByteArray(64 << 20, '\0'));
        const QString bomb = path(QStringLiteral("bomb.tar.gz"));
        QVERIFY(run(tarTool, {QStringLiteral("-czf"), bomb, QStringLiteral("zeros.bin")}, src));
        ExtractOptions bo;
        bo.destination = path(QStringLiteral("out-bomb"));
        bo.maxRatio = 100;
        QString why;
        bo.confirmLimit = [&](const QString &w) {
            why = w;
            return false;
        };
        const Result br = extract(detect(bomb), bo, {});
        QCOMPARE(br.status, Status::LimitExceeded);
        QVERIFY(why.contains(QStringLiteral("倍")));
        QVERIFY(QDir(bo.destination).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
        bo.confirmLimit = [](const QString &) { return true; };
        QVERIFY(extract(detect(bomb), bo, {}).ok());
        QCOMPARE(QFileInfo(bo.destination + QStringLiteral("/zeros.bin")).size(), qint64(64 << 20));

        const QString slip = path(QStringLiteral("slip.tar.gz"));
        QVERIFY(run(tarTool, {QStringLiteral("-P"), QStringLiteral("--transform"), QStringLiteral("s,^note,../note,"), QStringLiteral("-czf"), slip,
                              QStringLiteral("note.txt")}, src));
        ExtractOptions so;
        so.destination = path(QStringLiteral("slip-stream/out"));
        const Result sr = extract(detect(slip), so, {});
        QVERIFY2(sr.ok(), qPrintable(sr.message));
        QCOMPARE(sr.skippedUnsafe, QStringList{QStringLiteral("../note.txt")});
        QVERIFY(!QFileInfo::exists(path(QStringLiteral("slip-stream/note.txt"))));
    }

    void cancelAndPause()
    {
        // a stored zip big enough to take a while; libarchive in process
        const QString big = path(QStringLiteral("big.zip"));
        QList<QPair<QByteArray, QByteArray>> items;
        for (int i = 0; i < 40; ++i)
            items.append({QByteArray("f") + QByteArray::number(i) + ".bin", randomBytes(2 * 1024 * 1024, quint32(i))});
        writeFile(big, rawZip(items));
        const Detection d = detect(big);
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-cancel"));
        Control control;
        std::atomic<qint64> seen{0};
        std::atomic<bool> cancelNext{false};
        Result r;
        // pause from inside the first progress report and cancel from the first one after resume, so the result
        // does not depend on how fast the machine is
        std::thread worker([&] {
            r = extract(d, opt, [&](const Progress &p) {
                if (seen.load() == 0)
                    control.pause();
                seen = p.doneBytes;
                if (cancelNext.load())
                    control.cancel();
            }, &control);
        });
        QTRY_VERIFY_WITH_TIMEOUT(seen.load() > 0, 10000);
        QTest::qWait(200);
        const qint64 atPause = seen.load();
        QTest::qWait(300);
        QCOMPARE(seen.load(), atPause); // nothing moves while paused
        cancelNext = true;
        control.resume();
        worker.join();
        QVERIFY(seen.load() > atPause);
        QCOMPARE(r.status, Status::Cancelled);
        // nothing half-written is left behind
        QVERIFY(QDir(opt.destination).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }

    // ---- passwords: vault, sniffing, hints ---------------------------------------------------------------------

    void sniffPosition_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<int>("at");
        QTest::newRow("zipcrypto, 1st") << QStringLiteral("zip") << 0;
        QTest::newRow("zipcrypto, 37th") << QStringLiteral("zip") << 36;
        QTest::newRow("zip aes, 80th") << QStringLiteral("zipaes") << 79;
        QTest::newRow("7z, 20th") << QStringLiteral("7z") << 19;
        QTest::newRow("7z -mhe, 50th") << QStringLiteral("7zhe") << 49;
        QTest::newRow("rar5, 60th") << QStringLiteral("rar5") << 59;
        QTest::newRow("rar5 -hp, 100th") << QStringLiteral("rar5hp") << 99;
    }
    void sniffPosition()
    {
        QFETCH(QString, type);
        QFETCH(int, at);
        Detection d;
        QString right;
        if (type.startsWith(QLatin1String("rar5"))) {
            if (!rarDecode)
                QSKIP("7zz without RAR support");
            d = detect(QStringLiteral(ERABU_FIXTURES "/rar/") + (type == QLatin1String("rar5") ? QStringLiteral("rar5-psw.rar") : QStringLiteral("rar5-hpsw.rar")));
            right = key("password");
        } else {
            if (sz.isEmpty())
                QSKIP("no 7zz");
            QStringList args;
            if (type == QLatin1String("zip")) args = {QStringLiteral("-tzip")};
            if (type == QLatin1String("zipaes")) args = {QStringLiteral("-tzip"), QStringLiteral("-mem=AES256")};
            if (type == QLatin1String("7z")) args = {QStringLiteral("-t7z")};
            if (type == QLatin1String("7zhe")) args = {QStringLiteral("-t7z"), QStringLiteral("-mhe=on")};
            right = QStringLiteral("right-") + type;
            d = detect(make(QStringLiteral("sniff-") + type + (type.startsWith(QLatin1String("zip")) ? QStringLiteral(".zip") : QStringLiteral(".7z")),
                            args << QStringLiteral("-p") + right));
        }
        QList<Candidate> cands;
        for (int i = 0; i < 100; ++i)
            cands.append({i == at ? right : QStringLiteral("wrong-%1").arg(i), QStringLiteral("密码库")});
        const SniffResult r = sniff(d, cands);
        QCOMPARE(r.status, Status::Ok);
        QCOMPARE(r.password, right);
        // all wrong
        cands[at].password = key("still-wrong");
        QElapsedTimer t;
        t.start();
        const SniffResult none = sniff(d, cands);
        QCOMPARE(none.status, Status::NeedPassword);
        QCOMPARE(none.tried, 100);
        qInfo("SNIFF %-7s 100 wrong candidates took %lld ms, %d dropped by the cheap check", qPrintable(type), qint64(t.elapsed()), none.cheapRejected);
    }

    void cryptoKnownAnswers()
    {
        using namespace erabu::archive::detail;
        // SHA-256 (SHA-NI or portable, whichever this CPU/environment picks) against Qt's
        for (const int n : {0, 3, 55, 56, 63, 64, 65, 1000, 1 << 20}) {
            const QByteArray data = randomBytes(n, quint32(n));
            QCOMPARE(sha256(data).toHex(), QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
        }
        // AES-256-CBC, NIST SP 800-38A F.2.6, decrypted in two calls to check the chaining across calls
        QByteArray ct = QByteArray::fromHex("f58c4c04d6e5f1ba779eabfb5f7bfbd69cfc4e967edb808d679f777bc6702c7d"
                                            "39f23369a9d9bacfa530e26304231461b2eb05e2c39be9fcda6c19078c6a9d1b");
        Aes256Cbc aes(QByteArray::fromHex("603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4"),
                      QByteArray::fromHex("000102030405060708090a0b0c0d0e0f"));
        aes.decrypt(ct.data(), 16);
        aes.decrypt(ct.data() + 16, 48);
        QCOMPARE(ct.toHex(), QByteArray("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
                                        "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710"));
    }

    void sevenZipInProcess_data()
    {
        QTest::addColumn<QStringList>("args");
        QTest::addColumn<bool>("inProcess");
        QTest::newRow("lzma2") << QStringList{} << true;
        QTest::newRow("lzma2 -mhe") << QStringList{QStringLiteral("-mhe=on")} << true;
        QTest::newRow("lzma") << QStringList{QStringLiteral("-m0=LZMA")} << true;
        QTest::newRow("copy") << QStringList{QStringLiteral("-mx0")} << true;
        QTest::newRow("bcj+lzma2") << QStringList{QStringLiteral("-m0=BCJ"), QStringLiteral("-m1=LZMA2")} << true;
        QTest::newRow("delta+lzma2") << QStringList{QStringLiteral("-m0=Delta:4"), QStringLiteral("-m1=LZMA2")} << true;
        QTest::newRow("not solid") << QStringList{QStringLiteral("-ms=off")} << true;
        QTest::newRow("ppmd (7zz)") << QStringList{QStringLiteral("-m0=PPMd")} << false;
        QTest::newRow("ppmd -mhe (header still in process)") << QStringList{QStringLiteral("-m0=PPMd"), QStringLiteral("-mhe=on")} << true;
    }
    void sevenZipInProcess()
    {
        QFETCH(QStringList, args);
        QFETCH(bool, inProcess);
        if (sz.isEmpty())
            QSKIP("no 7zz");
        using namespace erabu::archive::detail;
        // the smallest file sits behind a bigger one in the solid block: only the bytes up to it are decoded
        const QString dir = path(QStringLiteral("inproc"));
        writeFile(dir + QStringLiteral("/a-big.txt"), QByteArray("game script line\n").repeated(200000));
        writeFile(dir + QStringLiteral("/b-small.txt"), "small\n");
        writeFile(dir + QStringLiteral("/c-empty.txt"), "");
        const QString f = path(QStringLiteral("inproc-%1.7z").arg(QString::fromLatin1(QTest::currentDataTag()).replace(QLatin1Char(' '), QLatin1Char('_'))));
        QFile::remove(f);
        QVERIFY(run(sz, QStringList{QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-t7z"), QStringLiteral("-pright-7z")} + args
                            + QStringList{f, QStringLiteral("a-big.txt"), QStringLiteral("b-small.txt"), QStringLiteral("c-empty.txt")}, dir));
        const Detection d = detect(f);
        QVERIFY(probeEncryption(d)->data);
        QList<Candidate> cands;
        for (int i = 0; i < 24; ++i)
            cands.append({i == 17 ? QStringLiteral("right-7z") : QStringLiteral("wrong-%1").arg(i), QStringLiteral("密码库")});
        clearKdfCache();
        const SniffResult r = sniff(d, cands);
        QCOMPARE(r.status, Status::Ok);
        QCOMPARE(r.password, QStringLiteral("right-7z"));
        // in process = through the KDF cache; 7zz derives its own keys and never touches it
        QCOMPARE(kdfStats().misses > 0, inProcess);
        cands[17].password = QStringLiteral("still-wrong");
        const SniffResult none = sniff(d, cands);
        QCOMPARE(none.status, Status::NeedPassword);
        QCOMPARE(none.tried, 24);
        if (inProcess) {
            // the second round derives nothing again: every wrong candidate's key comes from the cache
            const KdfStats before = kdfStats();
            const SniffResult again = sniff(d, cands);
            QCOMPARE(again.status, Status::NeedPassword);
            QCOMPARE(kdfStats().misses, before.misses);
            QVERIFY(kdfStats().hits >= before.hits + 23);
        }
        extractsNothingWrong(d);
    }

    // a first file past the in-process limit in a solid block: the file list names it, survivors of the first-block
    // check go to 7zz for that one file, and a name 7zz does not match is never taken as a pass
    void sevenZipBigFirstFile()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        using namespace erabu::archive::detail;
        const QString dir = path(QStringLiteral("bigfirst"));
        QByteArray big;
        big.reserve(20 << 20);
        for (int i = 0; big.size() < (20 << 20); ++i)
            big += "scenario line " + QByteArray::number(qint64(i) * 7919 % 100003) + '\n';
        writeFile(dir + QStringLiteral("/目录/a-first.bin"), big);
        writeFile(dir + QStringLiteral("/目录/z-small.txt"), "small\n"); // after the big one in the solid block
        writeFile(dir + QStringLiteral("/c-empty.txt"), "");
        const QString f = path(QStringLiteral("bigfirst.7z"));
        QFile::remove(f);
        QVERIFY(run(sz, {QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-t7z"), QStringLiteral("-pright-big"), f,
                         QStringLiteral("c-empty.txt"), QStringLiteral("目录")}, dir));
        const Detection d = detect(f);
        View v(d);
        QVERIFY(v.open());
        const SevenZipCheck check = SevenZipCheck::prepare(v);
        QCOMPARE(check.state, SevenZipCheck::Data);
        QVERIFY(check.canVerify());
        QVERIFY(check.decodeBytes() > 16u << 20);
        QCOMPARE(check.targetName(), QStringLiteral("目录/a-first.bin"));
        QCOMPARE(check.verify(v, QStringLiteral("right-big"), nullptr, 16u << 20), 3);
        QCOMPARE(check.verify(v, QStringLiteral("right-big"), nullptr), 0);
        QCOMPARE(sz::verify(f, QStringLiteral("right-big"), QStringLiteral("目录/a-first.bin"), nullptr), 0);
        QCOMPARE(sz::verify(f, QStringLiteral("wrong-big"), QStringLiteral("目录/a-first.bin"), nullptr), 1);
        QCOMPARE(sz::verify(f, QStringLiteral("right-big"), QStringLiteral("no/such-file"), nullptr), 2);
        QList<Candidate> cands;
        for (int i = 0; i < 24; ++i)
            cands.append({i == 11 ? QStringLiteral("right-big") : QStringLiteral("wrong-%1").arg(i), QStringLiteral("密码库")});
        const SniffResult r = sniff(d, cands);
        QCOMPARE(r.status, Status::Ok);
        QCOMPARE(r.password, QStringLiteral("right-big"));
        cands[11].password = QStringLiteral("still-wrong");
        const SniffResult none = sniff(d, cands);
        QCOMPARE(none.status, Status::NeedPassword);
        QCOMPARE(none.tried, 24);
    }

    void sniffCancelAndSwitch()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const Detection d = detect(make(QStringLiteral("cancel.7z"), {QStringLiteral("-t7z"), QStringLiteral("-mhe=on"), QStringLiteral("-pPW-c")}));
        QList<Candidate> cands;
        for (int i = 0; i < 400; ++i)
            cands.append({QStringLiteral("wrong-%1").arg(i), QStringLiteral("密码库")});
        Control control;
        SniffResult r;
        QElapsedTimer t;
        t.start();
        std::thread worker([&] { r = sniff(d, cands, &control, 2); });
        QTest::qWait(300);
        control.cancel();
        worker.join();
        QCOMPARE(r.status, Status::Cancelled);
        QVERIFY(r.tried < 400);
        QVERIFY(t.elapsed() < 5000);

        // the switch: off = nothing recorded, nothing sniffed
        PasswordVault &vault = PasswordVault::instance();
        vault.add(QStringLiteral("PW-c"));
        QVERIFY(!vault.candidates(d).isEmpty());
        vault.setEnabled(false);
        QCOMPARE(vault.candidates(d).size(), 0);
        QCOMPARE(vault.candidates(d, {}, {QStringLiteral("typed")}).size(), 1);
        SniffJob job(d);
        QSignalSpy found(&job, &SniffJob::found);
        QSignalSpy done(&job, &SniffJob::finished);
        job.start();
        QVERIFY(done.wait(10000));
        QCOMPARE(found.size(), 0);
        vault.setEnabled(true);
        SniffJob job2(d);
        QSignalSpy found2(&job2, &SniffJob::found);
        QSignalSpy done2(&job2, &SniffJob::finished);
        job2.start();
        QVERIFY(done2.wait(20000));
        QCOMPARE(found2.size(), 1);
        QCOMPARE(found2.at(0).at(0).toString(), QStringLiteral("PW-c"));
        // the success is remembered for this archive: next time it comes first as 本包记录
        QCOMPARE(vault.candidates(d).constFirst().reason, QStringLiteral("本包记录"));
        vault.remove(QStringLiteral("PW-c"));
    }

    void vaultOrderAndHints()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const QString dir = path(QStringLiteral("site"));
        QDir().mkpath(dir);
        PasswordVault &vault = PasswordVault::instance();
        // a password that opened something in this folder comes before the rest of the vault
        const QString a = make(QStringLiteral("a1.7z"), {QStringLiteral("-pfolder-pw")});
        QFile::rename(a, dir + QStringLiteral("/[某站] 游戏A.7z"));
        vault.add(QStringLiteral("unrelated"));
        vault.recordSuccess(QStringLiteral("folder-pw"), detect(dir + QStringLiteral("/[某站] 游戏A.7z")));
        const QString b = make(QStringLiteral("b1.7z"), {QStringLiteral("-pfolder-pw")});
        QFile::rename(b, dir + QStringLiteral("/[某站] 游戏B.7z"));
        const QList<Candidate> c = vault.candidates(detect(dir + QStringLiteral("/[某站] 游戏B.7z")));
        QCOMPARE(c.constFirst().password, QStringLiteral("folder-pw"));
        QCOMPARE(c.constFirst().reason, QStringLiteral("同目录"));
        // hints: the name, and 解压密码.txt beside the archive
        const QString hinted = make(QStringLiteral("h.7z"), {QStringLiteral("-pfromname")});
        QFile::rename(hinted, dir + QStringLiteral("/game [解压密码：fromname].7z"));
        writeFile(dir + QStringLiteral("/解压密码.txt"), QStringLiteral("解压密码: fromtxt\n").toUtf8());
        const QStringList hints = hintCandidates(detect(dir + QStringLiteral("/game [解压密码：fromname].7z")));
        QVERIFY2(hints.contains(QStringLiteral("fromname")) && hints.contains(QStringLiteral("fromtxt")), qPrintable(hints.join(u',')));
        ExtractOptions opt;
        opt.destination = path(QStringLiteral("out-hint"));
        const Result r = extract(detect(dir + QStringLiteral("/game [解压密码：fromname].7z")), opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(r.passwordSource, QStringLiteral("包内提示"));
        // export / import round trip (0600)
        const QString exported = path(QStringLiteral("vault.json"));
        QVERIFY(vault.exportTo(exported));
        QCOMPARE(QFile::permissions(exported) & (QFile::ReadOther | QFile::ReadGroup), QFileDevice::Permissions());
        vault.remove(QStringLiteral("folder-pw"));
        QCOMPARE(vault.importFrom(exported), 1);
        QVERIFY(std::any_of(vault.records().cbegin(), vault.records().cend(), [](const VaultRecord &r) { return r.password == QLatin1String("folder-pw") && r.successes >= 1; }));
    }

    // ---- the CLI ----------------------------------------------------------------------------------------------

    void cli()
    {
        if (sz.isEmpty())
            QSKIP("no 7zz");
        const QString cliPath = QStringLiteral(ERABU_EXTRACT_CLI);
        const QString f = make(QStringLiteral("cli.7z"), {QStringLiteral("-mhe=on"), QStringLiteral("-pPW-cli")});
        const QString disguised = path(QStringLiteral("cli.mp4"));
        QFile::rename(f, disguised);
        QProcess p;
        p.setProcessChannelMode(QProcess::SeparateChannels);
        p.start(cliPath, {QStringLiteral("extract"), disguised, QStringLiteral("-o"), path(QStringLiteral("out-cli")), QStringLiteral("--no-sniff")});
        p.closeWriteChannel();
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), int(Status::NeedPassword));
        const QString pwFile = path(QStringLiteral("pw.txt"));
        writeFile(pwFile, "PW-cli\n");
        p.start(cliPath, {QStringLiteral("extract"), disguised, QStringLiteral("-o"), path(QStringLiteral("out-cli")), QStringLiteral("--password-file"), pwFile});
        QVERIFY(p.waitForFinished(60000));
        const QByteArray err = p.readAllStandardError();
        QVERIFY2(p.exitCode() == 0, err.constData());
        QVERIFY(!err.contains("PW-cli")); // never printed
        QVERIFY(err.contains(QStringLiteral("改了扩展名").toUtf8()));
        QCOMPARE(readFile(path(QStringLiteral("out-cli/a.txt"))), QByteArray("hello archive\n"));
        writeFile(path(QStringLiteral("not.bin")), randomBytes(10000, 5));
        p.start(cliPath, {QStringLiteral("extract"), path(QStringLiteral("not.bin"))});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), int(Status::NotAnArchive));
    }
};

QTEST_GUILESS_MAIN(TstArchive)
#include "tst_archive.moc"
