// detect(): what a file really is, whatever its name. Per file (locate): magic at the head, an Apate tail, a zip
// directory at the tail, a signature or local header that was changed or wiped (restored from the header CRC / the
// central directory), simple byte obfuscation (reversed, XOR, inverted, shifted), the structure of the carrier (mp4
// boxes incl. the bytes after the last media chunk in mdat, Matroska elements, png chunks, jpeg segments, the end of
// gif/webp/avi/bmp), then (Deep) a streaming signature scan of the whole file and 7zz's own signature parser. Every
// candidate is validated by its header CRC or directory before it is reported. Volume sets come from the names
// (name.7z.001, name.part1.rar, and foreign ones like a.mp4 + a.mp4.002 or x.part1.mp4) and are checked by bytes:
// each volume is located on its own, so every part of a set may wear its own disguise.
#include "Internal.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

#include <fcntl.h>
#include <zlib.h>

namespace erabu::archive {
using namespace detail;

namespace {

quint16 le16(const char *p) { return quint16(quint8(p[0]) | quint8(p[1]) << 8); }
quint32 le32(const char *p) { return quint32(le16(p)) | quint32(le16(p + 2)) << 16; }
quint64 le64(const char *p) { return quint64(le32(p)) | quint64(le32(p + 4)) << 32; }
quint32 be32(const char *p) { return quint32(quint8(p[0])) << 24 | quint32(quint8(p[1])) << 16 | quint32(quint8(p[2])) << 8 | quint8(p[3]); }
quint64 be64(const char *p) { return quint64(be32(p)) << 32 | be32(p + 4); }
void putLe16(char *p, quint16 v) { p[0] = char(v & 0xFF); p[1] = char(v >> 8); }
void putLe32(char *p, quint32 v) { putLe16(p, quint16(v)); putLe16(p + 2, quint16(v >> 16)); }

const QByteArray kSig7z("7z\xBC\xAF\x27\x1C", 6);
const QByteArray kSigRar5("Rar!\x1A\x07\x01\x00", 8);
const QByteArray kSigRar4("Rar!\x1A\x07\x00", 7);
const QByteArray kSigEocd("PK\x05\x06", 4);
const QByteArray kSigLocal("PK\x03\x04", 4);
const QByteArray kSigSpan("PK\x07\x08", 4);
const QByteArray kSigCentral("PK\x01\x02", 4);

constexpr qint64 kQuickRegion = 64 * 1024 * 1024; // Quick: bytes scanned per carrier region
constexpr qint64 kTailWindow = 256 * 1024;        // zip EOCD search: comment (64 KiB) + bytes appended after it
constexpr qint64 kChunk = 8 * 1024 * 1024;        // streaming scan buffer

bool startsWith(const QByteArray &b, qint64 at, const QByteArray &sig)
{
    return at >= 0 && b.size() >= at + sig.size() && std::memcmp(b.constData() + at, sig.constData(), size_t(sig.size())) == 0;
}

// ---- byte sources ----------------------------------------------------------------------------------------------

class Reader {
public:
    virtual ~Reader() = default;
    virtual bool ok() const = 0;
    virtual qint64 size() const = 0;
    virtual QByteArray at(qint64 pos, qint64 n) = 0;
};

class FileReader final : public Reader {
public:
    explicit FileReader(const QString &path) : f_(path)
    {
        ok_ = f_.open(QIODevice::ReadOnly);
        size_ = ok_ ? f_.size() : 0;
    }
    bool ok() const override { return ok_; }
    qint64 size() const override { return size_; }
    QByteArray at(qint64 pos, qint64 n) override
    {
        if (pos < 0 || pos >= size_ || n <= 0)
            return {};
        f_.seek(pos);
        return f_.read(std::min(n, size_ - pos));
    }
    int handle() const { return f_.handle(); }

private:
    QFile f_;
    bool ok_ = false;
    qint64 size_ = 0;
};

// A candidate payload read as if it were the archive file (de-obfuscated, head restored)
class ViewReader final : public Reader {
public:
    ViewReader(const QString &path, const Payload &p) : v_(path, p) { ok_ = v_.open(); }
    bool ok() const override { return ok_; }
    qint64 size() const override { return v_.size(); }
    QByteArray at(qint64 pos, qint64 n) override
    {
        if (pos < 0 || pos >= v_.size() || n <= 0)
            return {};
        return v_.readAt(pos, n);
    }

private:
    View v_;
    bool ok_ = false;
};

// Formats recognized at the very start of the bytes
Format magic(const QByteArray &h)
{
    auto at = [&](qint64 off, const char *s, int n) { return h.size() >= off + n && std::memcmp(h.constData() + off, s, size_t(n)) == 0; };
    if (at(0, "PK\x03\x04", 4) || at(0, "PK\x05\x06", 4) || at(0, "PK\x07\x08", 4))
        return Format::Zip;
    if (at(0, kSig7z.constData(), 6))
        return Format::SevenZip;
    if (at(0, kSigRar5.constData(), 8))
        return Format::Rar5;
    if (at(0, kSigRar4.constData(), 7))
        return Format::Rar4;
    if (at(0, "\x1F\x8B", 2))
        return Format::Gzip;
    if (at(0, "BZh", 3) && h.size() > 3 && h[3] >= '1' && h[3] <= '9')
        return Format::Bzip2;
    if (at(0, "\xFD" "7zXZ\x00", 6))
        return Format::Xz;
    if (at(0, "\x28\xB5\x2F\xFD", 4))
        return Format::Zstd;
    if (at(0, "LZIP", 4))
        return Format::Lzip;
    if (at(0, "\x04\x22\x4D\x18", 4))
        return Format::Lz4;
    if (at(257, "ustar", 5))
        return Format::Tar;
    if (at(0x8001, "CD001", 5) || at(0x9001, "CD001", 5))
        return Format::Iso;
    if (at(0, "070707", 6) || at(0, "070701", 6) || at(0, "070702", 6) || at(0, "\xC7\x71", 2))
        return Format::Cpio;
    if (at(0, "MSCF\0\0\0\0", 8))
        return Format::Cab;
    if (at(0, "\x60\xEA", 2))
        return Format::Arj;
    if (h.size() > 6 && at(2, "-lh", 3) && h[6] == '-')
        return Format::Lzh;
    if (at(0, "MSWIM\0\0\0", 8))
        return Format::Wim;
    if (at(0, "!<arch>\n", 8))
        return Format::Ar;
    if (at(0, "xar!", 4))
        return Format::Xar;
    return Format::Unknown;
}

QString carrierMime(const QByteArray &h)
{
    auto at = [&](qint64 off, const char *s, int n) { return h.size() >= off + n && std::memcmp(h.constData() + off, s, size_t(n)) == 0; };
    if (at(4, "ftyp", 4))
        return QStringLiteral("video/mp4");
    if (at(4, "moov", 4) || at(4, "mdat", 4) || at(4, "free", 4) || at(4, "wide", 4))
        return QStringLiteral("video/quicktime");
    if (at(0, "\x1A\x45\xDF\xA3", 4))
        return QStringLiteral("video/x-matroska");
    if (at(0, "\xFF\xD8\xFF", 3))
        return QStringLiteral("image/jpeg");
    if (at(0, "\x89PNG\r\n\x1A\n", 8))
        return QStringLiteral("image/png");
    if (at(0, "GIF8", 4))
        return QStringLiteral("image/gif");
    if (at(0, "RIFF", 4) && at(8, "WEBP", 4))
        return QStringLiteral("image/webp");
    if (at(0, "RIFF", 4) && at(8, "AVI ", 4))
        return QStringLiteral("video/x-msvideo");
    if (at(0, "BM", 2))
        return QStringLiteral("image/bmp");
    if (at(0, "MZ", 2))
        return QStringLiteral("application/x-executable");
    if (at(0, "\x7F" "ELF", 4))
        return QStringLiteral("application/x-executable");
    if (at(0, "%PDF", 4))
        return QStringLiteral("application/pdf");
    if (at(0, "ID3", 3) || at(0, "\xFF\xFB", 2))
        return QStringLiteral("audio/mpeg");
    if (at(0, "OggS", 4))
        return QStringLiteral("audio/ogg");
    return {};
}

QString carrierWord(const QString &mime)
{
    if (mime.startsWith(QLatin1String("video/")))
        return QStringLiteral("视频");
    if (mime.startsWith(QLatin1String("image/")))
        return QStringLiteral("图片");
    if (mime.startsWith(QLatin1String("audio/")))
        return QStringLiteral("音频");
    if (mime == QLatin1String("application/x-executable"))
        return QStringLiteral("程序");
    if (mime == QLatin1String("application/pdf"))
        return QStringLiteral("PDF");
    return QStringLiteral("文件");
}

// Extensions that name what the bytes are, per format (a match = Disguise::None)
bool extensionFits(const QString &fileName, Format f)
{
    const QString n = fileName.toLower();
    auto ends = [&](std::initializer_list<const char *> exts) {
        for (const char *e : exts)
            if (n.endsWith(QLatin1String(e)))
                return true;
        return false;
    };
    static const QRegularExpression split(QStringLiteral("\\.(\\d{3}|z\\d\\d|r\\d\\d|s\\d\\d)$"));
    if (split.match(n).hasMatch())
        return true;
    switch (f) {
    case Format::Zip: return ends({".zip", ".cbz", ".jar", ".apk", ".epub", ".xpi", ".docx", ".xlsx", ".pptx", ".odt", ".ipa", ".whl", ".zipx"});
    case Format::SevenZip: return ends({".7z", ".cb7"});
    case Format::Rar4:
    case Format::Rar5: return ends({".rar", ".cbr"});
    case Format::Tar: return ends({".tar"});
    case Format::Gzip: return ends({".gz", ".tgz", ".taz"});
    case Format::Bzip2: return ends({".bz2", ".tbz", ".tbz2", ".tb2"});
    case Format::Xz: return ends({".xz", ".txz"});
    case Format::Zstd: return ends({".zst", ".tzst"});
    case Format::Lzip: return ends({".lz", ".tlz"});
    case Format::Lz4: return ends({".lz4"});
    case Format::Iso: return ends({".iso"});
    case Format::Cpio: return ends({".cpio", ".rpm"});
    case Format::Cab: return ends({".cab"});
    case Format::Arj: return ends({".arj"});
    case Format::Lzh: return ends({".lzh", ".lha"});
    case Format::Wim: return ends({".wim", ".swm", ".esd"});
    case Format::Ar: return ends({".a", ".ar", ".deb"});
    case Format::Xar: return ends({".xar", ".pkg"});
    case Format::Unknown: return false;
    }
    return false;
}

QString displayFormat(Format f)
{
    switch (f) {
    case Format::Zip: return QStringLiteral("ZIP");
    case Format::SevenZip: return QStringLiteral("7z");
    case Format::Rar4: return QStringLiteral("RAR4");
    case Format::Rar5: return QStringLiteral("RAR5");
    case Format::Tar: return QStringLiteral("tar");
    case Format::Gzip: return QStringLiteral("gzip");
    case Format::Bzip2: return QStringLiteral("bzip2");
    case Format::Xz: return QStringLiteral("xz");
    case Format::Zstd: return QStringLiteral("zstd");
    case Format::Lzip: return QStringLiteral("lzip");
    case Format::Lz4: return QStringLiteral("lz4");
    case Format::Iso: return QStringLiteral("ISO");
    case Format::Cpio: return QStringLiteral("cpio");
    case Format::Cab: return QStringLiteral("CAB");
    case Format::Arj: return QStringLiteral("ARJ");
    case Format::Lzh: return QStringLiteral("LZH");
    case Format::Wim: return QStringLiteral("WIM");
    case Format::Ar: return QStringLiteral("ar");
    case Format::Xar: return QStringLiteral("xar");
    case Format::Unknown: break;
    }
    return QStringLiteral("未知");
}

// ---- candidate validation (offsets are in the reader) ----------------------------------------------------------

struct Hit {
    Format format = Format::Unknown;
    qint64 offset = 0;
    qint64 length = -1;
    QByteArray head;     // a repaired signature / local header laid over the start
    bool volume = false; // RAR: the volume flag; 7z: longer than the file (first part of a split); zip: spanned
};

// 7z: the start header CRC, the archive length; `deep` also checks the next header's CRC (it sits at the end, so a
// right answer proves the whole layout, e.g. that an obfuscation covers the whole file and not just its head)
std::optional<Hit> valid7z(Reader &r, qint64 p, bool allowSplit = false, bool deep = false)
{
    const QByteArray h = r.at(p, 32);
    if (h.size() < 32 || !startsWith(h, 0, kSig7z))
        return std::nullopt;
    if (crc32(h.constData() + 12, 20) != le32(h.constData() + 8))
        return std::nullopt;
    const quint64 nextOff = le64(h.constData() + 12), nextSize = le64(h.constData() + 20);
    if (nextSize == 0 || nextOff > quint64(1) << 50 || nextSize > quint64(1) << 40)
        return std::nullopt;
    const quint64 len = 32 + nextOff + nextSize;
    if (len > quint64(r.size() - p))
        return allowSplit ? std::optional<Hit>(Hit{Format::SevenZip, p, -1, {}, true}) : std::nullopt;
    if (deep && nextSize <= 64 * 1024 * 1024) {
        const QByteArray next = r.at(p + 32 + qint64(nextOff), qint64(nextSize));
        if (next.size() != qint64(nextSize) || crc32(next.constData(), next.size()) != le32(h.constData() + 28))
            return std::nullopt;
    }
    return Hit{Format::SevenZip, p, qint64(len), {}, false};
}

// the archive length a 7z start header announces (0 = not a 7z start header)
qint64 sevenZipLength(Reader &r, qint64 p)
{
    const QByteArray h = r.at(p, 32);
    if (h.size() < 32 || crc32(h.constData() + 12, 20) != le32(h.constData() + 8))
        return 0;
    return qint64(32 + le64(h.constData() + 12) + le64(h.constData() + 20));
}

bool readVint(const QByteArray &b, int &pos, quint64 &out)
{
    out = 0;
    for (int shift = 0; pos < b.size() && shift < 64; shift += 7) {
        const quint8 c = quint8(b[pos++]);
        out |= quint64(c & 0x7F) << shift;
        if (!(c & 0x80))
            return true;
    }
    return false;
}

// RAR5: the header CRC of each block from the main header on, until `walkTo` (or the end / the encrypted part)
std::optional<Hit> validRar5(Reader &r, qint64 p, qint64 walkTo = 0)
{
    if (!startsWith(r.at(p, 8), 0, kSigRar5))
        return std::nullopt;
    Hit hit{Format::Rar5, p, -1, {}, false};
    qint64 pos = p + 8;
    for (int block = 0; block < 100000; ++block) {
        const QByteArray pre = r.at(pos, 4 + 3);
        if (pre.size() < 5)
            return block > 0 ? std::optional<Hit>(hit) : std::nullopt;
        int vp = 4;
        quint64 size = 0;
        if (!readVint(pre, vp, size) || size == 0 || size > 2 * 1024 * 1024)
            return std::nullopt;
        const QByteArray blk = r.at(pos + 4, (vp - 4) + qint64(size));
        if (blk.size() != (vp - 4) + qint64(size) || crc32(blk.constData(), blk.size()) != le32(pre.constData()))
            return std::nullopt;
        int q = vp - 4;
        quint64 type = 0, flags = 0, extra = 0, data = 0;
        readVint(blk, q, type);
        readVint(blk, q, flags);
        if (flags & 1)
            readVint(blk, q, extra);
        if (flags & 2)
            readVint(blk, q, data);
        if (block == 0 && type == 1) {
            quint64 archiveFlags = 0;
            readVint(blk, q, archiveFlags);
            hit.volume = archiveFlags & 1;
        } else if (block == 0 && type != 4) {
            return std::nullopt; // a RAR5 archive starts with its main header or its encryption header
        }
        if (type == 4 || type == 5) // headers encrypted from here on / end of archive
            break;
        pos += 4 + blk.size() + qint64(data);
        if (pos >= walkTo || pos >= r.size())
            break;
    }
    return hit;
}

// RAR4: the main header (CRC16, type 0x73), then file headers until `walkTo`
std::optional<Hit> validRar4(Reader &r, qint64 p, qint64 walkTo = 0)
{
    if (!startsWith(r.at(p, 7), 0, kSigRar4))
        return std::nullopt;
    Hit hit{Format::Rar4, p, -1, {}, false};
    qint64 pos = p + 7;
    for (int block = 0; block < 100000; ++block) {
        const QByteArray m = r.at(pos, 11);
        if (m.size() < 7)
            return block > 0 ? std::optional<Hit>(hit) : std::nullopt;
        const quint8 type = quint8(m[2]);
        const quint16 flags = le16(m.constData() + 3), headSize = le16(m.constData() + 5);
        if (headSize < 7 || (block == 0 && (type != 0x73 || headSize > 1024)))
            return std::nullopt;
        if (type == 0x73 || type == 0x74) {
            const QByteArray hdr = r.at(pos + 2, headSize - 2);
            if (hdr.size() != headSize - 2 || (crc32(hdr.constData(), hdr.size()) & 0xFFFF) != le16(m.constData()))
                return std::nullopt;
        }
        if (block == 0) {
            hit.volume = flags & 0x0001;
            if (flags & 0x0080) // block headers encrypted
                break;
        }
        qint64 add = 0;
        if ((flags & 0x8000) || type == 0x74)
            add = m.size() >= 11 ? qint64(le32(m.constData() + 7)) : 0;
        if (type == 0x7B)
            break;
        pos += headSize + add;
        if (pos >= walkTo || pos >= r.size())
            break;
    }
    return hit;
}

// The first local header of a zip whose head was changed or wiped, rebuilt from its central directory entry. The
// name, when still there, decides the extra field length; else the data end (next local header) does.
QByteArray rebuildLocal(Reader &r, qint64 cdStart, qint64 cdEnd, qint64 start)
{
    const QByteArray c = r.at(cdStart, std::min<qint64>(cdEnd - cdStart, 3 * 65536 + 92));
    if (c.size() < 46 || !startsWith(c, 0, kSigCentral))
        return {};
    const char *e = c.constData();
    const quint16 flags = le16(e + 8);
    const quint32 csize = le32(e + 20), usize = le32(e + 24);
    const quint16 nlen = le16(e + 28), elen = le16(e + 30), clen = le16(e + 32);
    if (le32(e + 42) != 0 || csize == 0xFFFFFFFF || usize == 0xFFFFFFFF || c.size() < 46 + nlen + elen)
        return {};
    const QByteArray name = c.mid(46, nlen);
    qint64 next = cdStart - start;
    const qint64 second = 46 + nlen + elen + clen;
    if (c.size() >= second + 46 && startsWith(c, second, kSigCentral))
        next = le32(e + second + 42);
    const QByteArray local = r.at(start, 30 + nlen + 65535);
    qint64 extraLen = -1;
    QByteArray extra;
    if (local.size() >= 30 + nlen && local.mid(30, nlen) == name) {
        const qint64 l = le16(local.constData() + 28);
        if (30 + nlen + l + qint64(csize) <= next && local.size() >= 30 + nlen + l) {
            extraLen = l;
            extra = local.mid(30 + nlen, int(l));
        }
    }
    if (extraLen < 0) {
        const QList<qint64> descriptors = (flags & 8) ? QList<qint64>{16, 12, 0} : QList<qint64>{0};
        for (const qint64 desc : descriptors) {
            const qint64 l = next - 30 - nlen - qint64(csize) - desc;
            if (l < 0 || l > 65535 || l == 1 || l == 2 || l == 3)
                continue;
            if (desc == 16 && !startsWith(r.at(start + next - 16, 4), 0, kSigSpan))
                continue;
            extraLen = l;
            if (l == elen) {
                extra = c.mid(46 + nlen, elen);
            } else if (l > 0) {
                extra = QByteArray(int(l), '\0');
                putLe16(extra.data(), 0x6878); // an unknown extra id readers skip
                putLe16(extra.data() + 2, quint16(l - 4));
            }
            break;
        }
    }
    if (extraLen < 0)
        return {};
    QByteArray h(30, '\0');
    char *o = h.data();
    std::memcpy(o, kSigLocal.constData(), 4);
    putLe16(o + 4, le16(e + 6));  // version needed
    putLe16(o + 6, flags);
    putLe16(o + 8, le16(e + 10)); // method
    putLe16(o + 10, le16(e + 12));
    putLe16(o + 12, le16(e + 14));
    putLe32(o + 14, le32(e + 16));
    putLe32(o + 18, csize);
    putLe32(o + 22, usize);
    putLe16(o + 26, nlen);
    putLe16(o + 28, quint16(extraLen));
    return h + name + extra;
}

// A zip from its end of central directory record at e (and its zip64 locator before it). Offsets in the directory
// count from the zip's own start, which locates it inside any carrier; SFX-adjusted ones (from the file start)
// come out as start 0. A first local header that was changed or wiped is rebuilt (Hit::head).
std::optional<Hit> validZipEocd(Reader &r, qint64 e)
{
    const QByteArray h = r.at(e, 22);
    if (h.size() < 22 || !startsWith(h, 0, kSigEocd))
        return std::nullopt;
    const char *c = h.constData();
    if (le16(c + 4) != 0 && le16(c + 4) != 0xFFFF) // disk number: the last part of a spanned set, not on its own
        return std::nullopt;
    quint64 cdSize = le32(c + 12), cdOff = le32(c + 16);
    const quint16 commentLen = le16(c + 20);
    if (e + 22 + commentLen > r.size())
        return std::nullopt;
    qint64 cdEnd = e;
    if (cdSize == 0xFFFFFFFF || cdOff == 0xFFFFFFFF) {
        const QByteArray loc = r.at(e - 20, 20);
        if (loc.size() != 20 || !startsWith(loc, 0, QByteArray("PK\x06\x07", 4)))
            return std::nullopt;
        const qint64 z64 = e - 20 - 56; // the zip64 record right before its locator
        const QByteArray rec = r.at(z64, 56);
        if (rec.size() != 56 || !startsWith(rec, 0, QByteArray("PK\x06\x06", 4)))
            return std::nullopt;
        cdSize = le64(rec.constData() + 40);
        cdOff = le64(rec.constData() + 48);
        cdEnd = z64;
    }
    if (cdSize == 0 || qint64(cdSize) > cdEnd)
        return std::nullopt;
    const qint64 cdStart = cdEnd - qint64(cdSize);
    const qint64 start = cdStart - qint64(cdOff);
    if (start < 0)
        return std::nullopt;
    const QByteArray first = r.at(cdStart, 46);
    if (!startsWith(first, 0, kSigCentral))
        return std::nullopt;
    const qint64 firstLocal = start + qint64(le32(first.constData() + 42));
    Hit hit{Format::Zip, start, e + 22 + commentLen - start, {}, false};
    const QByteArray l = r.at(firstLocal, 4);
    if (startsWith(l, 0, kSigLocal) || startsWith(l, 0, kSigSpan))
        return hit;
    if (firstLocal != start)
        return std::nullopt;
    hit.head = rebuildLocal(r, cdStart, cdEnd, start);
    if (hit.head.isEmpty())
        return std::nullopt;
    return hit;
}

// The last EOCD within the tail window that validates
std::optional<Hit> zipAtTail(Reader &r)
{
    const qint64 from = std::max<qint64>(0, r.size() - kTailWindow);
    const QByteArray tail = r.at(from, r.size() - from);
    for (qint64 i = tail.size() - 22; i >= 0; --i) {
        const char *p = static_cast<const char *>(memrchr(tail.constData(), 'P', size_t(i + 1)));
        if (!p)
            break;
        i = p - tail.constData();
        if (startsWith(tail, i, kSigEocd))
            if (auto h = validZipEocd(r, from + i))
                return h;
    }
    return std::nullopt;
}

// An archive whose bytes start right at p (no scan), any format magic() knows
std::optional<Hit> archiveAt(Reader &r, qint64 p, bool allowSplit, qint64 walkTo = 0)
{
    const QByteArray h = r.at(p, 0x9010);
    switch (magic(h)) {
    case Format::Unknown: return std::nullopt;
    case Format::SevenZip: return valid7z(r, p, allowSplit, walkTo > 0);
    case Format::Rar5: return validRar5(r, p, walkTo);
    case Format::Rar4: return validRar4(r, p, walkTo);
    case Format::Zip: {
        // a zip that ends where the reader ends, or (in a set) the first part of a split zip
        if (auto z = zipAtTail(r); z && z->offset == p)
            return z;
        if (allowSplit)
            return Hit{Format::Zip, p, -1, {}, startsWith(h, 0, kSigSpan)};
        return std::nullopt;
    }
    default: return Hit{magic(h), p, -1, {}, false};
    }
}

// ---- streaming signature scan ----------------------------------------------------------------------------------

struct ScanHooks {
    Control *control = nullptr;
    std::function<void(qint64, qint64)> progress;
    qint64 total = 0;
};

// Validated archives starting in [from, to) of the reader, in order (a zip by its directory, wherever it starts).
// memchr on one rare byte of each signature, ~disk speed; `*end` = where the scan stopped.
QList<Hit> scan(Reader &r, qint64 from, qint64 to, int maxHits = 1, const ScanHooks *hooks = nullptr, qint64 *end = nullptr)
{
    QList<Hit> hits;
    to = std::min(to, r.size());
    qint64 base = std::max<qint64>(0, from);
    auto add = [&](std::optional<Hit> h) {
        if (!h || std::any_of(hits.cbegin(), hits.cend(), [&](const Hit &x) { return x.offset == h->offset; }))
            return;
        hits.append(*h);
    };
    QElapsedTimer tick;
    tick.start();
    for (; base < to && hits.size() < maxHits; base += kChunk) {
        if (hooks && hooks->control && !hooks->control->checkpoint())
            break;
        const qint64 stop = std::min(to, base + kChunk);
        const qint64 readFrom = std::max<qint64>(from, base - 8);
        const QByteArray b = r.at(readFrom, stop - readFrom + 8);
        const char *s = b.constData();
        const qint64 n = b.size();
        auto inChunk = [&](qint64 i) { return i >= 0 && readFrom + i >= base && readFrom + i < stop; };
        // 7z: 37 7A BC AF 27 1C, anchored on BC
        for (const char *q = s; q < s + n && (q = static_cast<const char *>(std::memchr(q, 0xBC, size_t(s + n - q)))); ++q) {
            const qint64 i = (q - s) - 2;
            if (inChunk(i) && i + 6 <= n && std::memcmp(s + i, kSig7z.constData(), 6) == 0)
                add(valid7z(r, readFrom + i));
        }
        // RAR: 52 61 72 21 1A 07 0x, anchored on 1A
        for (const char *q = s; q < s + n && (q = static_cast<const char *>(std::memchr(q, 0x1A, size_t(s + n - q)))); ++q) {
            const qint64 i = (q - s) - 4;
            if (!inChunk(i) || i + 8 > n || std::memcmp(s + i, "Rar!\x1A\x07", 6) != 0)
                continue;
            add(s[i + 6] == 0 ? validRar4(r, readFrom + i) : validRar5(r, readFrom + i));
        }
        // zip end of central directory: 50 4B 05 06, anchored on 05
        for (const char *q = s; q < s + n && (q = static_cast<const char *>(std::memchr(q, 0x05, size_t(s + n - q)))); ++q) {
            const qint64 i = (q - s) - 2;
            if (inChunk(i) && i + 4 <= n && s[i] == 'P' && s[i + 1] == 'K' && s[i + 3] == 0x06)
                add(validZipEocd(r, readFrom + i));
        }
        if (hooks && hooks->progress && (tick.elapsed() >= 100 || stop >= to)) {
            tick.restart();
            hooks->progress(stop, hooks->total);
        }
    }
    if (end)
        *end = std::min(base, to);
    std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.offset < b.offset; });
    return hits;
}


// ---- carrier structure ------------------------------------------------------------------------------------------

struct Region {
    qint64 from, to;
    QString what;       // "mp4 free 盒", "视频之后"
    bool after = false; // data after the carrier ends (Disguise::Appended), else inside it (ContainerBox)
};

struct Box {
    QByteArray type;
    qint64 start = 0, body = 0, end = 0; // box start, payload start, end
};

// Children of a box body held in memory, or top-level boxes of a file (`r` set)
QList<Box> boxes(const QByteArray &b, qint64 from, qint64 to)
{
    QList<Box> out;
    for (qint64 pos = from; pos + 8 <= to && out.size() < 100000;) {
        quint64 size = be32(b.constData() + pos);
        qint64 hdr = 8;
        if (size == 1) {
            if (pos + 16 > to)
                break;
            size = be64(b.constData() + pos + 8);
            hdr = 16;
        } else if (size == 0) {
            size = quint64(to - pos);
        }
        // compared unsigned: a 64-bit largesize of 2^63 or more is negative as qint64 and would pass
        if (size < quint64(hdr) || size > quint64(to - pos))
            break;
        out.append({b.mid(int(pos) + 4, 4), pos, pos + hdr, pos + qint64(size)});
        pos += qint64(size);
    }
    return out;
}

const Box *child(const QList<Box> &list, const char *type)
{
    for (const Box &b : list)
        if (b.type == type)
            return &b;
    return nullptr;
}

// Where the media chunks of a moov's tracks lie (file offsets): the first chunk and the end of the last one, from
// stco/co64 + stsc + stsz. Bytes in mdat outside [first, end) belong to no track: that is where tools hide archives
// (appended inside mdat, or inserted before the media with every chunk offset shifted).
struct MediaSpan {
    qint64 first = -1, end = -1;
};
// Offsets, sample counts and sizes read from the tables are hostile: each is kept at or below kSpanCap (far past any
// real file) so the sums below cannot overflow; an offset past it is no offset in this file.
constexpr qint64 kSpanCap = qint64(1) << 60;
qint64 capped(quint64 v) { return qint64(std::min<quint64>(v, quint64(kSpanCap))); }
qint64 cappedAdd(qint64 a, quint64 b) { return b >= quint64(kSpanCap) ? kSpanCap : capped(quint64(a) + b); } // a in [0, cap]
MediaSpan mediaSpan(const QByteArray &moov)
{
    MediaSpan span;
    for (const Box &trak : boxes(moov, 0, moov.size())) {
        if (trak.type != "trak")
            continue;
        const QList<Box> tk = boxes(moov, trak.body, trak.end);
        const Box *mdia = child(tk, "mdia");
        if (!mdia)
            continue;
        const QList<Box> md = boxes(moov, mdia->body, mdia->end);
        const Box *minf = child(md, "minf");
        if (!minf)
            continue;
        const QList<Box> mi = boxes(moov, minf->body, minf->end);
        const Box *stbl = child(mi, "stbl");
        if (!stbl)
            continue;
        const QList<Box> st = boxes(moov, stbl->body, stbl->end);
        const char *m = moov.constData();
        // chunk offsets
        QList<qint64> chunks;
        if (const Box *co = child(st, "stco"); co && co->body + 8 <= co->end) {
            const quint32 n = be32(m + co->body + 4);
            for (quint32 i = 0; i < n && co->body + 8 + 4 * qint64(i) + 4 <= co->end; ++i)
                chunks.append(be32(m + co->body + 8 + 4 * i));
        } else if (const Box *c64 = child(st, "co64"); c64 && c64->body + 8 <= c64->end) {
            const quint32 n = be32(m + c64->body + 4);
            for (quint32 i = 0; i < n && c64->body + 8 + 8 * qint64(i) + 8 <= c64->end; ++i)
                if (const quint64 off = be64(m + c64->body + 8 + 8 * qint64(i)); off < quint64(kSpanCap))
                    chunks.append(qint64(off));
        }
        if (chunks.isEmpty())
            continue;
        const auto [minIt, maxIt] = std::minmax_element(chunks.cbegin(), chunks.cend());
        const qint64 last = maxIt - chunks.cbegin(); // 0-based index of the highest chunk
        span.first = span.first < 0 ? *minIt : std::min(span.first, *minIt);
        // samples per chunk (stsc runs) → index of the last chunk's first sample and its sample count
        const Box *stsc = child(st, "stsc");
        const Box *stsz = child(st, "stsz");
        qint64 size = -1;
        if (stsc && stsz && stsc->body + 8 <= stsc->end && stsz->body + 12 <= stsz->end) {
            const quint32 runs = be32(m + stsc->body + 4);
            qint64 sample = 0, spcLast = 0;
            for (quint32 i = 0; i < runs && stsc->body + 8 + 12 * qint64(i) + 12 <= stsc->end; ++i) {
                const qint64 firstChunk = be32(m + stsc->body + 8 + 12 * i) - 1;
                const qint64 spc = be32(m + stsc->body + 8 + 12 * i + 4);
                const qint64 nextFirst = i + 1 < runs && stsc->body + 8 + 12 * qint64(i + 1) + 12 <= stsc->end
                                             ? be32(m + stsc->body + 8 + 12 * (i + 1)) - 1 : qint64(chunks.size());
                if (last >= firstChunk && last < nextFirst) {
                    sample = cappedAdd(sample, quint64(last - firstChunk) * quint64(spc));
                    spcLast = spc;
                    break;
                }
                // both factors are at most 2^32, so the product fits in quint64; sample stays at or below kSpanCap
                sample = cappedAdd(sample, quint64(std::max<qint64>(0, nextFirst - firstChunk)) * quint64(spc));
            }
            const quint32 uniform = be32(m + stsz->body + 4), count = be32(m + stsz->body + 8);
            if (spcLast > 0 && sample + spcLast <= count) {
                if (uniform) {
                    size = capped(quint64(spcLast) * uniform);
                } else if (stsz->body + 12 + 4 * (sample + spcLast) <= stsz->end) {
                    size = 0;
                    for (qint64 s = sample; s < sample + spcLast; ++s)
                        size += be32(m + stsz->body + 12 + 4 * s);
                }
            }
        }
        const qint64 end = *maxIt + std::max<qint64>(0, size);
        span.end = std::max(span.end, end);
    }
    return span;
}

// MP4/QuickTime: top-level non-media boxes, boxes inside moov that carry no media, the parts of mdat no track uses,
// and whatever follows the last box
QList<Region> mp4Regions(Reader &r)
{
    QList<Region> out;
    static const QSet<QByteArray> media = {"ftyp", "moov", "mdat", "moof", "mfra", "sidx", "styp", "emsg", "prft", "pdin", "meco", "ssix"};
    struct Top {
        QByteArray type;
        qint64 start, body, end;
    };
    QList<Top> top;
    qint64 pos = 0;
    for (int guard = 0; pos + 8 <= r.size() && guard < 100000; ++guard) {
        const QByteArray h = r.at(pos, 16);
        if (h.size() < 8)
            break;
        quint64 size = be32(h.constData());
        const QByteArray type = h.mid(4, 4);
        qint64 hdr = 8;
        if (size == 1) {
            if (h.size() < 16)
                break;
            size = be64(h.constData() + 8);
            hdr = 16;
        } else if (size == 0) {
            size = quint64(r.size() - pos);
        }
        const bool printable = std::all_of(type.cbegin(), type.cend(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '\xA9'; });
        // compared unsigned: a 64-bit largesize of 2^63 or more is negative as qint64 and would pass
        if (!printable || size < quint64(hdr) || size > quint64(r.size() - pos))
            break; // garbage where a box should be: data appended
        top.append({type, pos, pos + hdr, pos + qint64(size)});
        pos += qint64(size);
    }
    MediaSpan span;
    for (const Top &t : top) {
        if (t.type == "moov" && t.end - t.body <= 64 * 1024 * 1024) {
            const QByteArray moov = r.at(t.body, t.end - t.body);
            span = mediaSpan(moov);
            for (const Box &b : boxes(moov, 0, moov.size()))
                if (b.type == "udta" || b.type == "uuid" || b.type == "free" || b.type == "skip" || b.type == "meta")
                    out.append({t.body + b.body, t.body + b.end, QStringLiteral("mp4 moov/%1 盒").arg(QString::fromLatin1(b.type))});
        }
    }
    for (const Top &t : top) {
        if (!media.contains(t.type)) {
            out.append({t.body, t.end, QStringLiteral("mp4 %1 盒").arg(QString::fromLatin1(t.type).trimmed())});
        } else if (t.type == "mdat" && span.first >= 0) {
            if (span.end >= t.body && span.end + 8 <= t.end)
                out.append({span.end, t.end, QStringLiteral("mp4 mdat 末尾 (媒体数据之后)")});
            if (span.first > t.body + 32 && span.first <= t.end)
                out.append({t.body, span.first, QStringLiteral("mp4 mdat 开头 (媒体偏移已平移)")});
        }
    }
    if (pos < r.size())
        out.append({pos, r.size(), QStringLiteral("视频之后"), true});
    return out;
}

bool ebmlVint(Reader &r, qint64 &pos, quint64 &value, bool keepMarker)
{
    const QByteArray b = r.at(pos, 8);
    if (b.isEmpty())
        return false;
    const quint8 first = quint8(b[0]);
    int len = 1;
    while (len <= 8 && !(first & (0x80 >> (len - 1))))
        ++len;
    if (len > 8 || b.size() < len)
        return false;
    value = keepMarker ? first : (first & (0xFF >> len));
    for (int i = 1; i < len; ++i)
        value = (value << 8) | quint8(b[i]);
    pos += len;
    return true;
}

// Matroska/WebM: Segment children that are not media (attachments, unknown ids) and data after the Segment
QList<Region> mkvRegions(Reader &r)
{
    QList<Region> out;
    static const QSet<quint64> known = {0x114D9B74, 0x1549A966, 0x1F43B675, 0x1654AE6B, 0x1C53BB6B, 0x1043A770,
                                        0x1254C367, 0xEC /* Void */, 0xBF /* CRC-32 */};
    qint64 pos = 0;
    for (int top = 0; pos < r.size() && top < 64; ++top) {
        quint64 id = 0, size = 0;
        const qint64 start = pos;
        if (!ebmlVint(r, pos, id, true) || !ebmlVint(r, pos, size, false))
            break;
        const bool unknownSize = size == (quint64(1) << (7 * 8)) - 1 || size >= quint64(r.size());
        const qint64 end = unknownSize ? r.size() : std::min<qint64>(r.size(), pos + qint64(size));
        if (id == 0x18538067) { // Segment
            qint64 c = pos;
            for (int g = 0; c < end && g < 100000; ++g) {
                quint64 cid = 0, csize = 0;
                const qint64 cstart = c;
                if (!ebmlVint(r, c, cid, true) || !ebmlVint(r, c, csize, false))
                    break;
                const qint64 cend = std::min<qint64>(end, c + qint64(csize));
                if (cid == 0x1941A469)
                    out.append({c, cend, QStringLiteral("mkv 附件")});
                else if (!known.contains(cid))
                    out.append({cstart, cend, QStringLiteral("mkv 未知元素")});
                if (csize >= quint64(r.size()))
                    break;
                c = cend;
            }
        } else if (id != 0x1A45DFA3 && start > 0) {
            out.append({start, r.size(), QStringLiteral("视频之后"), true});
            return out;
        }
        pos = end;
    }
    if (pos < r.size())
        out.append({pos, r.size(), QStringLiteral("视频之后"), true});
    return out;
}

// Images: private chunks/segments (png ancillary chunks, jpeg APPn/COM) and whatever follows the image's end
QList<Region> imageRegions(Reader &r, const QString &mime)
{
    QList<Region> out;
    if (mime == QLatin1String("image/png")) {
        static const QSet<QByteArray> common = {"IHDR", "PLTE", "IDAT", "IEND", "tRNS", "gAMA", "cHRM", "sRGB", "iCCP",
                                                "pHYs", "bKGD", "hIST", "sBIT", "sPLT", "tIME", "acTL", "fcTL", "fdAT"};
        qint64 pos = 8;
        for (int g = 0; pos + 12 <= r.size() && g < 100000; ++g) {
            const QByteArray h = r.at(pos, 8);
            const qint64 len = be32(h.constData());
            const QByteArray type = h.mid(4, 4);
            if (len > r.size() - pos - 12)
                break;
            if (!common.contains(type) && len >= 32)
                out.append({pos + 8, pos + 8 + len, QStringLiteral("png %1 块").arg(QString::fromLatin1(type))});
            pos += 12 + len;
            if (type == "IEND") {
                if (pos < r.size())
                    out.append({pos, r.size(), QStringLiteral("图片之后"), true});
                return out;
            }
        }
        return out;
    }
    if (mime == QLatin1String("image/jpeg")) {
        qint64 pos = 2;
        for (int g = 0; pos + 4 <= r.size() && g < 10000; ++g) {
            const QByteArray h = r.at(pos, 4);
            if (quint8(h[0]) != 0xFF)
                break;
            const quint8 marker = quint8(h[1]);
            if (marker == 0xDA || marker == 0xD9) // start of scan: entropy data follows
                break;
            const qint64 len = quint8(h[2]) << 8 | quint8(h[3]);
            if ((marker >= 0xE1 && marker <= 0xEF) || marker == 0xFE)
                if (len >= 32)
                    out.append({pos + 4, pos + 2 + len, QStringLiteral("jpeg %1 段").arg(marker == 0xFE ? QStringLiteral("COM") : QStringLiteral("APP%1").arg(marker - 0xE0))});
            pos += 2 + len;
        }
        // the end of the scan is not known without decoding; any validated archive after the head counts
        out.append({2, r.size(), QStringLiteral("图片之后"), true});
        return out;
    }
    auto after = [&](qint64 end, const QString &what) {
        if (end > 0 && end < r.size())
            out.append({end, r.size(), what, true});
    };
    const QByteArray h = r.at(0, 16);
    if (mime == QLatin1String("image/webp") || mime == QLatin1String("video/x-msvideo")) // RIFF: size at 4
        after(8 + qint64(le32(h.constData() + 4)) + (le32(h.constData() + 4) & 1), mime.startsWith(QLatin1String("video/")) ? QStringLiteral("视频之后") : QStringLiteral("图片之后"));
    else if (mime == QLatin1String("image/bmp"))
        after(qint64(le32(h.constData() + 2)), QStringLiteral("图片之后"));
    else if (mime == QLatin1String("image/gif"))
        out.append({6, r.size(), QStringLiteral("图片之后"), true});
    return out;
}

QList<Region> carrierRegionsUnchecked(Reader &r, const QString &carrier)
{
    if (carrier == QLatin1String("video/mp4") || carrier == QLatin1String("video/quicktime"))
        return mp4Regions(r);
    if (carrier == QLatin1String("video/x-matroska"))
        return mkvRegions(r);
    if (carrier.startsWith(QLatin1String("image/")) || carrier == QLatin1String("video/x-msvideo"))
        return imageRegions(r, carrier);
    if (carrier == QLatin1String("application/x-executable"))
        return {{0, std::min<qint64>(r.size(), 16 * 1024 * 1024), QStringLiteral("自解压"), true}};
    return {};
}

// the carrier's regions, without any that is empty or outside the file (a hostile box size must not reach a scan)
QList<Region> carrierRegions(Reader &r, const QString &carrier)
{
    QList<Region> out = carrierRegionsUnchecked(r, carrier);
    out.removeIf([size = r.size()](const Region &g) { return g.from < 0 || g.to <= g.from || g.to > size; });
    return out;
}

// Where the carrier's own bytes end (the start of appended data), -1 when unknown
qint64 carrierEnd(Reader &r, const QString &carrier)
{
    for (const Region &g : carrierRegions(r, carrier))
        if (g.after && g.what != QLatin1String("自解压") && !(carrier == QLatin1String("image/jpeg") || carrier == QLatin1String("image/gif")))
            return g.from;
    return -1;
}


// ---- one file: where its archive is ---------------------------------------------------------------------------

struct Located {
    Format format = Format::Unknown;
    Disguise disguise = Disguise::None;
    Payload payload;
    QString carrier;     // mime of what the file shows (video/mp4)
    QString where;       // "mp4 free 盒", "异或 0x5A (前 1 MiB)"
    bool volume = false; // by its bytes, the first part of a volume set
    bool ok() const { return format != Format::Unknown; }
};

Located fromHit(const Hit &h, Disguise kind, const QString &carrier, const QString &where = {})
{
    Located l;
    l.format = h.format;
    l.disguise = kind;
    l.payload.offset = h.offset;
    l.payload.length = h.length;
    l.payload.head = h.head;
    l.carrier = carrier;
    l.where = where;
    l.volume = h.volume;
    return l;
}

// The payload candidate is the archive itself when an archive starts at its byte 0 and (when `walkTo` > 0) its
// structure holds up to there
std::optional<Hit> validPayload(const QString &path, const Payload &p, bool allowSplit, qint64 walkTo)
{
    ViewReader v(path, p);
    if (!v.ok() || v.size() < 4)
        return std::nullopt;
    return archiveAt(v, 0, allowSplit, walkTo);
}

// rippod/apate: [mask][original bytes from mask.size() on][original head reversed][int32 LE mask size]; when the
// original is shorter than the mask: [mask][original reversed][int32]. Tolerates bytes appended after it (hash
// changers: "echo 0 >>", AntiHash) by looking for the length field in the last 4 KiB.
std::optional<Located> apate(FileReader &r, const QString &path, const QString &carrier, bool allowSplit)
{
    constexpr qint64 kJunk = 4096;
    const qint64 size = r.size();
    const qint64 from = std::max<qint64>(0, size - kJunk - 4 - 16);
    const QByteArray tail = r.at(from, size - from);
    for (qint64 k = 0; k <= kJunk; ++k) {
        const qint64 lenAt = size - 4 - k; // position of the int32 in the file
        if (lenAt - 16 < from)
            break;
        const char *t = tail.constData() + (lenAt - from);
        const qint64 n = qint32(le32(t));
        if (n <= 0 || n >= lenAt || n > 256 * 1024 * 1024)
            continue;
        QByteArray first(t - 16, 16); // the original head's first 16 bytes, still reversed
        std::reverse(first.begin(), first.end());
        const Format f = magic(first);
        if (f == Format::Unknown)
            continue;
        // bytes appended after the mask: only formats whose structure proves the head (CRC, directory)
        if (k > 0 && f != Format::Zip && f != Format::SevenZip && f != Format::Rar4 && f != Format::Rar5)
            continue;
        Payload p;
        if (2 * n <= lenAt) {
            p.head = r.at(lenAt - n, n);
            p.length = lenAt - n;
        } else { // the original was shorter than the mask
            p.head = r.at(n, lenAt - n);
            p.length = lenAt - n;
        }
        std::reverse(p.head.begin(), p.head.end());
        if (auto h = validPayload(path, p, allowSplit, 0)) {
            Located l = fromHit(*h, Disguise::Apate, carrier);
            l.payload = p;
            if (k > 0)
                l.where = QStringLiteral("尾部另追加了 %1 字节").arg(k);
            return l;
        }
    }
    return std::nullopt;
}

// A signature that was changed or wiped while the header behind it is intact (7z start header CRC, RAR5/RAR4 main
// header CRC): the signature is laid back over the head. (zip: zipAtTail rebuilds the first local header.)
std::optional<Located> repairedSignature(FileReader &r, const QString &path, bool allowSplit)
{
    const QByteArray h = r.at(0, 64);
    if (h.size() < 32)
        return std::nullopt;
    struct Try {
        QByteArray sig;
        Format format;
    };
    const Try tries[] = {{kSig7z, Format::SevenZip}, {kSigRar5, Format::Rar5}, {kSigRar4, Format::Rar4}};
    for (const Try &t : tries) {
        if (startsWith(h, 0, t.sig))
            continue;
        if (t.format == Format::SevenZip && !(h[6] == 0 && quint8(h[7]) <= 4 && crc32(h.constData() + 12, 20) == le32(h.constData() + 8)))
            continue;
        Payload p;
        p.head = t.sig;
        if (auto hit = validPayload(path, p, allowSplit, 0); hit && hit->format == t.format) {
            Located l = fromHit(*hit, Disguise::Repaired, {}, QStringLiteral("文件头签名被改, 已按头部校验恢复"));
            l.payload = p;
            return l;
        }
    }
    return std::nullopt;
}

QString keyText(const QByteArray &key)
{
    QStringList parts;
    for (char c : key)
        parts.append(QStringLiteral("%1").arg(quint8(c), 2, 16, QLatin1Char('0')).toUpper());
    return parts.join(QLatin1Char(' '));
}

QString limitText(qint64 limit)
{
    if (limit < 0)
        return QStringLiteral("全文件");
    if (limit >= 1024 * 1024)
        return QStringLiteral("前 %1 MiB").arg(limit / (1024 * 1024));
    return QStringLiteral("前 %1 字节").arg(limit);
}

// Every local header the zip's directory points at (before `upTo`) is there and carries the entry's name
bool zipLocalsOk(const QString &path, const Payload &p, qint64 upTo)
{
    ViewReader v(path, p);
    const auto z = v.ok() ? zipAtTail(v) : std::nullopt;
    if (!z)
        return false;
    const QByteArray e = v.at(z->offset + z->length - 22, 22);
    if (e.size() < 22 || !startsWith(e, 0, kSigEocd))
        return true; // a comment after the directory; the head checks already passed
    const qint64 cdSize = le32(e.constData() + 12), cdOff = le32(e.constData() + 16);
    if (cdOff == 0xFFFFFFFF || cdSize > 16 * 1024 * 1024)
        return true;
    const QByteArray cd = v.at(z->offset + cdOff, cdSize);
    int checked = 0;
    for (qint64 pos = 0; pos + 46 <= cd.size() && startsWith(cd, pos, kSigCentral) && checked < 4096;) {
        const char *c = cd.constData() + pos;
        const quint16 nlen = le16(c + 28), elen = le16(c + 30), clen = le16(c + 32);
        const qint64 local = z->offset + le32(c + 42);
        if (local < upTo) {
            const QByteArray lh = v.at(local, 30 + nlen);
            if (!startsWith(lh, 0, kSigLocal) || lh.mid(30) != cd.mid(pos + 46, nlen))
                return false;
            ++checked;
        }
        pos += 46 + nlen + elen + clen;
    }
    return true;
}

// Byte obfuscation by share tools: the whole file reversed; XOR with a short repeated key (FF = 取反) or a constant
// added, over the whole file or its first 60 bytes (Header Flipper) / 1 MiB. The key comes from the archive
// signature; the structure behind it (7z next header CRC, RAR block CRCs, the zip directory at the end) decides
// how far the change reaches.
std::optional<Located> obfuscated(FileReader &r, const QString &path, bool allowSplit)
{
    const qint64 size = r.size();
    const QByteArray h = r.at(0, 16);
    if (h.size() < 8)
        return std::nullopt;
    // reversed
    {
        QByteArray t = r.at(size - 16, 16);
        std::reverse(t.begin(), t.end());
        if (magic(t) != Format::Unknown) {
            Payload p;
            p.obfuscation.reversed = true;
            if (auto hit = validPayload(path, p, allowSplit, 1024 * 1024 + 1)) {
                Located l = fromHit(*hit, Disguise::Obfuscated, {}, QStringLiteral("整个文件字节倒序"));
                l.payload = p;
                return l;
            }
        }
    }
    struct Sig {
        QByteArray bytes;
        QList<int> periods;
    };
    const Sig sigs[] = {{kSigLocal, {1, 2}}, {kSig7z, {1, 2, 3, 6}}, {kSigRar5, {1, 2, 4, 8}}, {kSigRar4, {1}}};
    // the whole file first (the structure at the end proves it), then the known tools' ranges: 60 bytes for 取反
    // (Header Flipper), 1 MiB otherwise (文件破坏器); the structure inside the range decides between them
    auto attempt = [&](Payload p, const QString &what) -> std::optional<Located> {
        QList<qint64> limits{-1};
        const bool flip = p.obfuscation.xorKey == QByteArray(1, '\xFF');
        const QList<qint64> ranges = flip ? QList<qint64>{60, 1024 * 1024} : QList<qint64>{1024 * 1024, 60};
        for (qint64 l : ranges)
            if (l < size)
                limits.append(l);
        for (const qint64 limit : limits) {
            p.obfuscation.limit = limit;
            const qint64 walkTo = limit < 0 ? std::numeric_limits<qint64>::max() : limit + 1;
            auto hit = validPayload(path, p, allowSplit, walkTo);
            if (hit && hit->format == Format::Zip && !zipLocalsOk(path, p, limit < 0 ? size : limit + 1))
                hit.reset();
            if (hit) {
                Located l = fromHit(*hit, Disguise::Obfuscated, {}, QStringLiteral("%1 (%2)").arg(what, limitText(limit)));
                l.payload = p;
                return l;
            }
        }
        return std::nullopt;
    };
    for (const Sig &s : sigs) {
        const int n = int(s.bytes.size());
        if (startsWith(h, 0, s.bytes))
            continue;
        for (const int period : s.periods) {
            QByteArray key(period, '\0');
            for (int i = 0; i < period; ++i)
                key[i] = char(h[i] ^ s.bytes[i]);
            bool consistent = true;
            for (int i = period; i < n && consistent; ++i)
                consistent = char(h[i] ^ key[i % period]) == s.bytes[i];
            if (!consistent || std::all_of(key.cbegin(), key.cend(), [](char c) { return c == 0; }))
                continue;
            if (period > 1 && std::all_of(key.cbegin(), key.cend(), [&](char c) { return c == key[0]; }))
                continue; // the period-1 key already covers it
            Payload p;
            p.obfuscation.xorKey = key;
            const QString what = key == QByteArray(1, '\xFF') ? QStringLiteral("按位取反") : QStringLiteral("异或 %1").arg(keyText(key));
            if (auto l = attempt(p, what))
                return l;
        }
        // a constant added to every byte
        const quint8 add = quint8(quint8(h[0]) - quint8(s.bytes[0]));
        bool consistent = add != 0;
        for (int i = 1; i < n && consistent; ++i)
            consistent = quint8(quint8(h[i]) - add) == quint8(s.bytes[i]);
        if (consistent) {
            Payload p;
            p.obfuscation.add = add;
            if (auto l = attempt(p, QStringLiteral("逐字节加 %1").arg(add)))
                return l;
        }
    }
    return std::nullopt;
}

// 伪加密: zip entries flagged encrypted whose data is not (NaughtyDamagePack's "加密标记切换", CTF). Proven per entry:
// stored data with no room for the 12-byte ZipCrypto header, or a deflate stream that inflates to the recorded CRC.
// The flags are cleared by patches over the view (central directory and local headers).
bool clearFakeEncryption(const QString &path, Payload &p)
{
    ViewReader v(path, p);
    if (!v.ok())
        return false;
    const auto z = zipAtTail(v);
    if (!z || z->offset != 0)
        return false;
    const QByteArray e = v.at(z->length - 22, 22);
    if (e.size() < 22)
        return false;
    const qint64 cdOff = le32(e.constData() + 16), cdSize = le32(e.constData() + 12);
    if (cdOff == 0xFFFFFFFF || cdSize > 64 * 1024 * 1024)
        return false;
    const QByteArray cd = v.at(cdOff, cdSize);
    QList<Patch> patches;
    int encrypted = 0;
    for (qint64 pos = 0; pos + 46 <= cd.size() && startsWith(cd, pos, kSigCentral);) {
        const char *c = cd.constData() + pos;
        const quint16 flags = le16(c + 8), method = le16(c + 10);
        const quint32 crc = le32(c + 16), csize = le32(c + 20), usize = le32(c + 24);
        const quint16 nlen = le16(c + 28), elen = le16(c + 30), clen = le16(c + 32);
        const qint64 local = le32(c + 42);
        if (flags & 1) {
            ++encrypted;
            if (flags & 0x40 || method == 99 || csize == 0xFFFFFFFF)
                return false; // strong encryption / AES / zip64: real
            const QByteArray lh = v.at(local, 30);
            if (!startsWith(lh, 0, kSigLocal))
                return false;
            const qint64 data = local + 30 + le16(lh.constData() + 26) + le16(lh.constData() + 28);
            bool fake = false;
            if (method == 0) {
                // real ZipCrypto adds a 12-byte header, so equal sizes already prove it; the CRC confirms it
                fake = csize == usize;
                if (fake && csize <= 64 * 1024 * 1024) {
                    const QByteArray bytes = v.at(data, qint64(csize));
                    fake = bytes.size() == qint64(csize) && crc32(bytes.constData(), bytes.size()) == crc;
                }
            } else if (method == 8) {
                const QByteArray raw = v.at(data, std::min<qint64>(csize, 1024 * 1024));
                z_stream zs{};
                if (inflateInit2(&zs, -15) != Z_OK)
                    return false;
                QByteArray out(256 * 1024, Qt::Uninitialized);
                zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(raw.constData()));
                zs.avail_in = uInt(raw.size());
                quint32 sum = 0;
                int ret = Z_OK;
                while (ret == Z_OK) {
                    zs.next_out = reinterpret_cast<Bytef *>(out.data());
                    zs.avail_out = uInt(out.size());
                    ret = inflate(&zs, Z_NO_FLUSH);
                    if (ret == Z_OK || ret == Z_STREAM_END)
                        sum = crc32(out.constData(), out.size() - zs.avail_out, sum);
                    if (ret == Z_BUF_ERROR && zs.avail_in == 0)
                        break;
                }
                fake = ret == Z_STREAM_END ? (zs.total_out == usize && sum == crc)
                                           : (ret == Z_BUF_ERROR && raw.size() < qint64(csize) && zs.total_out > 0);
                inflateEnd(&zs);
            }
            if (!fake)
                return false;
            QByteArray cf(2, 0), lf(2, 0);
            putLe16(cf.data(), flags & ~1);
            putLe16(lf.data(), le16(lh.constData() + 6) & ~1);
            patches.append({cdOff + pos + 8, cf});
            patches.append({local + 6, lf});
        }
        pos += 46 + nlen + elen + clen;
    }
    if (!encrypted)
        return false;
    std::sort(patches.begin(), patches.end(), [](const Patch &a, const Patch &b) { return a.at < b.at; });
    p.patches += patches;
    std::sort(p.patches.begin(), p.patches.end(), [](const Patch &a, const Patch &b) { return a.at < b.at; });
    return true;
}

// Data in a continuation volume (no signature of its own): after the carrier the first volume used (same bytes),
// after any carrier its structure ends, behind an Apate mask, or the whole file; the first volume's obfuscation
// applies to every part.
std::optional<Payload> continuation(const QString &path, const Located &first, const QString &firstPath)
{
    FileReader r(path);
    if (!r.ok() || r.size() == 0)
        return std::nullopt;
    Payload p;
    p.obfuscation = first.payload.obfuscation;
    if (first.disguise == Disguise::Apate) {
        const QByteArray t = r.at(r.size() - 4, 4);
        const qint64 n = t.size() == 4 ? qint32(le32(t.constData())) : 0;
        const qint64 lenAt = r.size() - 4;
        if (n <= 0 || n >= lenAt)
            return std::nullopt;
        if (2 * n <= lenAt) {
            p.head = r.at(lenAt - n, n);
            p.length = lenAt - n;
        } else {
            p.head = r.at(n, lenAt - n);
            p.length = lenAt - n;
        }
        std::reverse(p.head.begin(), p.head.end());
        return p;
    }
    const QString carrier = carrierMime(r.at(0, 64));
    if (carrier.isEmpty() || first.disguise == Disguise::Renamed || first.disguise == Disguise::None
        || first.disguise == Disguise::Obfuscated)
        return p;
    // the same carrier as the first part (one cover for every part, the usual way)
    const qint64 off = first.payload.offset;
    if (off > 0 && off < r.size()) {
        FileReader f(firstPath);
        if (f.at(0, std::min<qint64>(off, 64 * 1024)) == r.at(0, std::min<qint64>(off, 64 * 1024))
            && f.at(off - std::min<qint64>(off, 4096), std::min<qint64>(off, 4096)) == r.at(off - std::min<qint64>(off, 4096), std::min<qint64>(off, 4096))) {
            p.offset = off;
            return p;
        }
    }
    const qint64 end = carrierEnd(r, carrier);
    if (end <= 0)
        return std::nullopt;
    p.offset = end;
    return p;
}

// Everything about one file on its own. `budget` bounds the bytes scanned per carrier region (Quick).
Located locate(FileReader &r, const QString &path, DetectDepth depth, qint64 budget, bool allowSplit)
{
    const QByteArray head = r.at(0, 0x9010);
    const QString name = QFileInfo(path).fileName();

    // 1. the archive is the file
    if (const Format f = magic(head); f != Format::Unknown) {
        if (auto h = archiveAt(r, 0, allowSplit))
            return fromHit(*h, extensionFits(name, f) ? Disguise::None : Disguise::Renamed, {});
        if (f != Format::Zip && f != Format::SevenZip && f != Format::Rar4 && f != Format::Rar5)
            return fromHit(Hit{f, 0, -1, {}, false}, extensionFits(name, f) ? Disguise::None : Disguise::Renamed, {});
    }
    const QString carrier = carrierMime(head);

    // 2. Apate: original head reversed at the tail
    if (auto a = apate(r, path, carrier, allowSplit))
        return *a;

    // 3. zip directory at the tail (图种 with a zip; offsets relative to the zip; a wiped first local header)
    if (auto h = zipAtTail(r)) {
        Disguise kind = carrier == QLatin1String("application/x-executable") ? Disguise::Sfx : Disguise::Appended;
        QString where;
        if (h->offset == 0 && !h->head.isEmpty() && carrier.isEmpty()) {
            // the head is unreadable but the directory is intact: an obfuscated head explains more than a wipe
            if (auto l = obfuscated(r, path, allowSplit); l && l->format == Format::Zip)
                return *l;
        }
        if (h->offset == 0) {
            kind = h->head.isEmpty() ? Disguise::Renamed : Disguise::Repaired;
        } else if (carrier.isEmpty()) {
            kind = Disguise::Embedded;
        } else if (kind == Disguise::Appended) {
            // inside one of the carrier's own elements (a free box, a png chunk, an mkv attachment)?
            for (const Region &g : carrierRegions(r, carrier)) {
                if (!g.after && h->offset >= g.from && h->offset < g.to) {
                    kind = Disguise::ContainerBox;
                    where = g.what;
                    break;
                }
            }
        }
        if (kind == Disguise::Repaired)
            where = QStringLiteral("本地文件头被改/抹掉, 已按中央目录重建");
        return fromHit(*h, kind, kind == Disguise::Renamed || kind == Disguise::Repaired ? QString() : carrier, where);
    }

    // 4. a signature that was changed or wiped; byte obfuscation (only when nothing shows at the head)
    if (carrier.isEmpty()) {
        if (auto l = repairedSignature(r, path, allowSplit))
            return *l;
        if (auto l = obfuscated(r, path, allowSplit))
            return *l;
    }

    // 5. the carrier's own structure
    for (const Region &g : carrierRegions(r, carrier)) {
        // an archive right at the region start costs one read; the scan inside it is bounded in Quick
        const qint64 to = depth == DetectDepth::Quick ? std::min(g.to, g.from + budget) : g.to;
        std::optional<Hit> h = archiveAt(r, g.from, allowSplit && g.after);
        if (h && h->format != Format::Zip && h->format != Format::SevenZip && h->format != Format::Rar4 && h->format != Format::Rar5)
            h.reset(); // gzip/xz magic at a region start is too weak on its own
        if (!h && to > g.from) {
            const QList<Hit> hits = scan(r, g.from, to, 1);
            if (!hits.isEmpty())
                h = hits.first();
        }
        if (!h)
            continue;
        if (h->length < 0 && g.to < r.size() && !h->volume)
            h->length = g.to - h->offset;
        if (g.what == QStringLiteral("自解压"))
            return fromHit(*h, Disguise::Sfx, carrier);
        if (g.after)
            return fromHit(*h, Disguise::Appended, carrier);
        return fromHit(*h, Disguise::ContainerBox, carrier, g.what);
    }
    return {};
}

VolumeSet volumeSet(const QString &path)
{
    VolumeSet v;
    const QFileInfo fi(path);
    const QDir dir = fi.dir();
    const QString name = fi.fileName();
    auto add = [&](const QString &n) {
        const QString p = dir.absoluteFilePath(n);
        if (QFileInfo::exists(p)) {
            v.volumes.append(p);
            v.totalBytes += QFileInfo(p).size();
            return true;
        }
        v.missing.append(n);
        return false;
    };
    // every part from `first` to the highest one present (a gap before it is a missing volume)
    auto fill = [&](int last, const std::function<QString(int)> &nameOf, int first, const QString &prefix) {
        int max = last;
        QString glob; // the prefix as a literal wildcard pattern ([ ] * ? are set syntax there)
        for (const QChar c : prefix)
            glob += c == QLatin1Char('[') || c == QLatin1Char(']') || c == QLatin1Char('*') || c == QLatin1Char('?') ? QStringLiteral("[") + c + QLatin1Char(']') : QString(c);
        const QStringList present = dir.entryList({glob + QLatin1Char('*')}, QDir::Files);
        for (int i = last + 1; i < last + 1000; ++i) {
            if (present.contains(nameOf(i)))
                max = i;
            else if (i > max + 64)
                break;
        }
        for (int i = first; i <= max; ++i)
            add(nameOf(i));
    };
    static const QRegularExpression numbered(QStringLiteral("^(.*)\\.(\\d{3,})$"));
    static const QRegularExpression rarPart(QStringLiteral("^(.*)\\.part(\\d+)\\.rar$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression rarOld(QStringLiteral("^(.*)\\.(rar|[rs]\\d\\d)$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression zipSplit(QStringLiteral("^(.*)\\.(zip|z\\d\\d)$"), QRegularExpression::CaseInsensitiveOption);
    if (auto m = rarPart.match(name); m.hasMatch()) {
        const QString base = m.captured(1);
        const int width = int(m.captured(2).size());
        const QString ext = name.right(3);
        v.scheme = VolumeScheme::RarPart;
        fill(m.captured(2).toInt(), [&](int i) { return QStringLiteral("%1.part%2.%3").arg(base).arg(i, width, 10, QLatin1Char('0')).arg(ext); }, 1, base);
    } else if (auto m2 = numbered.match(name); m2.hasMatch()) {
        const QString base = m2.captured(1);
        const int width = int(m2.captured(2).size());
        v.scheme = VolumeScheme::Numbered;
        fill(m2.captured(2).toInt(), [&](int i) { return QStringLiteral("%1.%2").arg(base).arg(i, width, 10, QLatin1Char('0')); }, 1, base);
    } else if (auto m3 = rarOld.match(name); m3.hasMatch()
               && (m3.captured(2).size() == 3 && m3.captured(2).at(1).isDigit()
                   ? true : QFileInfo::exists(dir.absoluteFilePath(m3.captured(1) + QStringLiteral(".r00"))))) {
        const QString base = m3.captured(1);
        v.scheme = VolumeScheme::RarOld;
        add(base + QStringLiteral(".rar"));
        for (int i = 0; i < 200; ++i) {
            const QString n = QStringLiteral("%1.%2%3").arg(base).arg(i < 100 ? QLatin1Char('r') : QLatin1Char('s')).arg(i % 100, 2, 10, QLatin1Char('0'));
            if (!QFileInfo::exists(dir.absoluteFilePath(n))) {
                // a gap only counts when a later part exists
                bool later = false;
                for (int j = i + 1; j < i + 5 && !later; ++j)
                    later = QFileInfo::exists(dir.absoluteFilePath(QStringLiteral("%1.%2%3").arg(base).arg(j < 100 ? QLatin1Char('r') : QLatin1Char('s')).arg(j % 100, 2, 10, QLatin1Char('0'))));
                if (!later)
                    break;
            }
            add(n);
        }
    } else if (auto m4 = zipSplit.match(name); m4.hasMatch()
               && QFileInfo::exists(dir.absoluteFilePath(m4.captured(1) + QStringLiteral(".z01")))) {
        const QString base = m4.captured(1);
        v.scheme = VolumeScheme::ZipSplit;
        int max = 1;
        while (QFileInfo::exists(dir.absoluteFilePath(QStringLiteral("%1.z%2").arg(base).arg(max + 1, 2, 10, QLatin1Char('0')))))
            ++max;
        for (int i = 1; i <= max; ++i)
            add(QStringLiteral("%1.z%2").arg(base).arg(i, 2, 10, QLatin1Char('0')));
        add(base + QStringLiteral(".zip"));
    }
    if (v.scheme == VolumeScheme::Single || v.volumes.size() + v.missing.size() <= 1) {
        v = {};
        v.volumes = {fi.absoluteFilePath()};
        v.totalBytes = fi.size();
    }
    return v;
}

Detection finish(Detection d, const Located &l)
{
    d.format = l.format;
    d.disguise = l.disguise;
    d.payload = l.payload;
    d.carrierMime = l.carrier;
    const QString fmt = displayFormat(l.format);
    const QString word = carrierWord(l.carrier);
    const qint64 off = l.payload.offset;
    switch (l.disguise) {
    case Disguise::None: d.description = QStringLiteral("%1 压缩包").arg(fmt); break;
    case Disguise::Renamed: d.description = QStringLiteral("已识别: 改了扩展名的 %1").arg(fmt); break;
    case Disguise::Appended: d.description = QStringLiteral("已识别: 伪装成%1的 %2 (接在%1后面, 偏移 %3)").arg(word, fmt).arg(off); break;
    case Disguise::Apate:
        d.description = QStringLiteral("已识别: 伪装成%1的 %2 (Apate 一键伪装, 原文件头已还原%3)")
                            .arg(word, fmt, l.where.isEmpty() ? QString() : QStringLiteral("; ") + l.where);
        break;
    case Disguise::ContainerBox: d.description = QStringLiteral("已识别: 藏在%1里的 %2 (%3)").arg(word, fmt, l.where); break;
    case Disguise::Embedded: d.description = QStringLiteral("已识别: %1中间的 %2 (偏移 %3)").arg(word, fmt).arg(off); break;
    case Disguise::Sfx: d.description = QStringLiteral("自解压程序里的 %1").arg(fmt); break;
    case Disguise::Obfuscated: d.description = QStringLiteral("已识别: 混淆过的 %1 (%2, 已实时还原)").arg(fmt, l.where); break;
    case Disguise::Repaired: d.description = QStringLiteral("已识别: 文件头被改过的 %1 (%2)").arg(fmt, l.where); break;
    }
    return d;
}

// ---- volume sets under any names ------------------------------------------------------------------------------

// A numbered name: prefix + number + suffix ("x.part" 2 ".mp4", "a.mp4." 2 "", "x.7z." 2 "删")
struct NameRun {
    QString prefix, suffix;
    int number = 0;
    int width = 0;            // digits when padded
    QString unnumberedFirst;  // "a.mp4" for a.mp4 + a.mp4.002: volume 1 carries no number
    QString nameOf(int i) const
    {
        if (i == 1 && !unnumberedFirst.isEmpty())
            return unnumberedFirst;
        return prefix + (width > 0 ? QStringLiteral("%1").arg(i, width, 10, QLatin1Char('0')) : QString::number(i)) + suffix;
    }
};

// The volume names of a set, in order, from the given file's name: present ones and gaps up to the highest present
struct NamedSet {
    NameRun run;
    QStringList present; // absolute paths, volume 1 first (when present)
    QStringList missing; // names
    int highest = 0;
};

std::optional<NamedSet> namedSet(const QString &path)
{
    const QFileInfo fi(path);
    const QDir dir = fi.dir();
    const QString name = fi.fileName();
    auto exists = [&](const QString &n) { return n != name ? QFileInfo::exists(dir.filePath(n)) : true; };
    QList<NameRun> runs;
    static const QRegularExpression digits(QStringLiteral("\\d+"));
    QList<QRegularExpressionMatch> matches;
    for (auto it = digits.globalMatch(name); it.hasNext();)
        matches.prepend(it.next()); // the last run first
    for (const QRegularExpressionMatch &m : matches) {
        if (m.capturedLength() > 4)
            continue; // a date, an id
        NameRun base;
        base.prefix = name.left(m.capturedStart());
        base.suffix = name.mid(m.capturedEnd());
        base.number = m.captured().toInt();
        if (base.number <= 0)
            continue;
        // padded (part01 .. part12) or not (part1 .. part12); a leading zero settles it
        const int len = int(m.capturedLength());
        for (int w : {len, 0}) {
            if (w == 0 && (len == 1 || m.captured().startsWith(QLatin1Char('0'))))
                continue;
            base.width = w;
            runs.append(base);
        }
    }
    // a.mp4 given, a.mp4.002 beside it
    for (int w : {3, 2, 1}) {
        NameRun r;
        r.prefix = name + QLatin1Char('.');
        r.width = w > 1 ? w : 0;
        r.number = 1;
        r.unnumberedFirst = name;
        if ((exists(r.nameOf(2)) || exists(r.nameOf(3))) && !exists(r.prefix + (w > 1 ? QStringLiteral("%1").arg(1, w, 10, QLatin1Char('0')) : QStringLiteral("1")))) {
            runs.prepend(r);
            break;
        }
    }
    for (NameRun run : runs) {
        if (run.unnumberedFirst.isEmpty() && run.suffix.isEmpty() && run.prefix.endsWith(QLatin1Char('.')) && run.number >= 2) {
            const QString bare = run.prefix.chopped(1);
            if (exists(bare) && !exists(run.nameOf(1)))
                run.unnumberedFirst = bare; // a.mp4.002 given, a.mp4 is volume 1
        }
        if (run.nameOf(run.number) != name)
            continue; // this padding does not reproduce the given name
        if (run.width > 0 && run.unnumberedFirst.isEmpty() && QString::number(run.number).size() >= run.width) {
            // the given name shows no padding (i10.zip): padding is only believed when no lower number sits beside it
            // unpadded (i1.zip .. i9.zip beside i10.zip count 1, 2, .. 10, not i01 .. i09 missing)
            NameRun plain = run;
            plain.width = 0;
            bool mixed = false;
            for (int i = 1; i < run.number && !mixed; ++i)
                mixed = QString::number(i).size() < run.width && exists(plain.nameOf(i)) && !exists(run.nameOf(i));
            if (mixed)
                continue;
        }
        // a neighbour by the same pattern must exist (x.part2.mp4 beside x.part1.mp4 or x.part3.mp4)
        bool neighbour = false;
        for (int i = std::max(1, run.number - 3); i <= run.number + 3 && !neighbour; ++i)
            neighbour = i != run.number && exists(run.nameOf(i));
        if (!neighbour)
            continue;
        NamedSet s;
        s.run = run;
        int highest = run.number;
        for (int i = run.number + 1, misses = 0; i < 10000 && misses < 3; ++i) {
            if (exists(run.nameOf(i))) {
                highest = i;
                misses = 0;
            } else {
                ++misses;
            }
        }
        for (int i = 1; i <= highest; ++i) {
            if (exists(run.nameOf(i)))
                s.present.append(dir.absoluteFilePath(run.nameOf(i)));
            else
                s.missing.append(run.nameOf(i));
        }
        s.highest = highest;
        if (s.present.size() < 2)
            continue;
        return s;
    }
    return std::nullopt;
}

// Reads a Detection's concatenated view (a numbered split with per-part payloads)
class SetReader final : public Reader {
public:
    explicit SetReader(const Detection &d) : v_(d) { ok_ = v_.open(); }
    bool ok() const override { return ok_; }
    qint64 size() const override { return v_.size(); }
    QByteArray at(qint64 pos, qint64 n) override { return pos < 0 || pos >= v_.size() || n <= 0 ? QByteArray() : v_.readAt(pos, n); }

private:
    View v_;
    bool ok_ = false;
};

// A file that is a whole archive by itself: a 7z whose length fits, a zip whose directory starts at byte 0.
// Such a file is no part of a numbered split (independent i1.zip, i2.zip .. are not volumes of one set).
bool standalone(const QString &path)
{
    FileReader r(path);
    if (!r.ok() || r.size() == 0)
        return false;
    switch (magic(r.at(0, 0x9010))) {
    case Format::SevenZip: {
        const qint64 need = sevenZipLength(r, 0);
        return need > 0 && need <= r.size();
    }
    case Format::Zip: {
        const auto z = zipAtTail(r);
        return z && z->offset == 0;
    }
    default: return false;
    }
}

// A volume set from its files (archive order, volume 1 first) checked by bytes: the first part holds an archive
// that does not fit in it (7z length, RAR volume flag, a zip without its directory), every other part is located on
// its own (RAR) or as a continuation (7z/zip/other splits). nullopt when the bytes do not make a set.
std::optional<Detection> assemble(Detection d, const QStringList &volumes, QStringList missing, VolumeScheme named,
                                  bool renamed, const std::function<QString(int)> &nameOf)
{
    if (volumes.size() < 2 && missing.isEmpty())
        return std::nullopt;
    const QString first = volumes.constFirst();
    FileReader r(first);
    if (!r.ok())
        return std::nullopt;
    const Located l = locate(r, first, DetectDepth::Quick, kQuickRegion, true);
    if (!l.ok())
        return std::nullopt;
    const bool strong = l.format == Format::SevenZip || l.format == Format::Zip || l.format == Format::Rar4 || l.format == Format::Rar5;
    if (renamed && !strong)
        return std::nullopt; // sets under foreign names are only believed when the bytes prove the split
    VolumeSet vs;
    vs.volumes = volumes;
    vs.missing = missing;
    vs.renamedParts = renamed;
    for (const QString &v : volumes)
        vs.totalBytes += QFileInfo(v).size();
    QList<Payload> parts{l.payload};
    if (l.format == Format::Rar4 || l.format == Format::Rar5) {
        if (!l.volume)
            return std::nullopt;
        vs.scheme = named == VolumeScheme::RarOld ? VolumeScheme::RarOld : VolumeScheme::RarPart;
        for (int i = 1; i < volumes.size(); ++i) {
            FileReader vr(volumes[i]);
            const Located li = locate(vr, volumes[i], DetectDepth::Quick, kQuickRegion, true);
            if (li.ok() && (li.format == Format::Rar4 || li.format == Format::Rar5) && !li.volume)
                return std::nullopt; // a whole RAR of its own, not a volume
            parts.append(li.ok() && (li.format == Format::Rar4 || li.format == Format::Rar5) ? li.payload : Payload{});
        }
    } else {
        vs.scheme = l.format == Format::Zip && l.volume ? VolumeScheme::ZipSplit : VolumeScheme::Numbered;
        if (named == VolumeScheme::ZipSplit)
            vs.scheme = VolumeScheme::ZipSplit;
        if (vs.scheme == VolumeScheme::Numbered
            && std::any_of(volumes.cbegin(), volumes.cend(), [](const QString &v) { return standalone(v); }))
            return std::nullopt; // a member is a complete archive by itself, not a continuation
        for (int i = 1; i < volumes.size(); ++i) {
            const auto p = continuation(volumes[i], l, first);
            if (!p)
                return std::nullopt;
            parts.append(*p);
        }
    }
    vs.parts = parts;
    if (std::all_of(parts.cbegin(), parts.cend(), [](const Payload &p) { return p.plain(); }))
        vs.parts.clear();
    Detection out = finish(d, l);
    out.volumes = vs;
    // a split must not fit in its first part; and when the set is short, the next part is missing
    if (vs.scheme == VolumeScheme::Numbered && missing.isEmpty()) {
        ViewReader one(first, l.payload);
        SetReader all(out);
        if (l.format == Format::SevenZip) {
            const qint64 need = sevenZipLength(one, 0);
            if (need <= 0 || need <= one.size())
                return std::nullopt;
            if (all.size() < need)
                out.volumes.missing.append(nameOf(volumes.size() + 1));
        } else if (l.format == Format::Zip) {
            if (const auto z = zipAtTail(one); z && z->offset == 0)
                return std::nullopt;
            if (const auto z = zipAtTail(all); !z || z->offset != 0)
                out.volumes.missing.append(nameOf(volumes.size() + 1));
        }
    }
    const int n = int(volumes.size() + out.volumes.missing.size());
    out.description += QStringLiteral(" · 分卷 %1 卷%2").arg(n).arg(out.volumes.missing.isEmpty() ? QString() : QStringLiteral(", 缺 %1").arg(out.volumes.missing.join(QLatin1String(", "))));
    if (renamed && l.disguise != Disguise::None && l.disguise != Disguise::Renamed)
        out.description += QStringLiteral(" (每卷各自伪装)");
    return out;
}

} // namespace

namespace detail {

Detection detectImpl(const QString &path, const DetectOptions &opt, qint64 budget)
{
    Detection d;
    const QFileInfo fi(path);
    d.path = fi.absoluteFilePath();
    d.volumes = volumeSet(d.path);
    const bool named = d.volumes.volumes.size() + d.volumes.missing.size() > 1;
    if (named && d.volumes.scheme != VolumeScheme::ZipSplit) {
        // canonical names (name.7z.001, name.part1.rar): the bytes may still wear a disguise per part
        const VolumeSet vs = d.volumes;
        if (!vs.volumes.isEmpty()) {
            // a volume past the last one present is named by the last number in the name (x.7z.003 → x.7z.004)
            const QString last = QFileInfo(vs.volumes.constLast()).fileName();
            static const QRegularExpression lastDigits(QStringLiteral("(\\d+)(?!.*\\d)"));
            const QRegularExpressionMatch m = lastDigits.match(last);
            auto nameOf = [&](int i) {
                if (!m.hasMatch())
                    return QStringLiteral("第 %1 卷").arg(i);
                return last.left(m.capturedStart(1)) + QStringLiteral("%1").arg(i, int(m.capturedLength(1)), 10, QLatin1Char('0')) + last.mid(m.capturedEnd(1));
            };
            if (auto s = assemble(d, vs.volumes, vs.missing, vs.scheme, false, nameOf)) {
                s->volumes.scheme = vs.scheme;
                return *s;
            }
        }
    }
    if (opt.volumes && (!named || d.volumes.scheme == VolumeScheme::Numbered)) {
        // foreign names: x.part1.mp4, a.mp4 + a.mp4.002 (the canonical pattern misses the unnumbered first part)
        auto ns = namedSet(d.path);
        if (ns && named && ns->run.unnumberedFirst.isEmpty())
            ns.reset();
        if (ns) {
            auto nameOf = [&](int i) { return ns->run.nameOf(i); };
            if (auto s = assemble(d, ns->present, ns->missing, VolumeScheme::Numbered, true, nameOf))
                return *s; // RAR volumes carry their own headers: a set even without volume 1
            if (ns->missing.contains(ns->run.nameOf(1))) {
                // volume 1 is not there and the others hold no archive of their own: report the set by its names
                FileReader probe(ns->present.constFirst());
                const Located own = probe.ok() ? locate(probe, ns->present.constFirst(), DetectDepth::Quick, budget, true) : Located{};
                if (!own.ok()) {
                    Detection m = d;
                    m.volumes.scheme = VolumeScheme::Numbered;
                    m.volumes.volumes = ns->present;
                    m.volumes.missing = ns->missing;
                    m.volumes.renamedParts = true;
                    m.description = QStringLiteral("像是分卷的一部分, 缺第 1 卷 (%1)").arg(ns->run.nameOf(1));
                    return m;
                }
            }
        }
    }
    const QString first = openPath(d);
    FileReader r(QFileInfo::exists(first) ? first : d.path);
    if (!r.ok() || r.size() == 0)
        return d;
    const Located l = locate(r, QFileInfo::exists(first) ? first : d.path, opt.depth, budget, named);
    if (l.ok()) {
        Detection out = finish(d, l);
        if (out.format == Format::Zip && !named && budget >= kQuickRegion) { // not for the folder marker
            Payload p = out.payload;
            if (clearFakeEncryption(out.path, p)) {
                out.payload = p;
                if (out.disguise == Disguise::None || out.disguise == Disguise::Renamed) {
                    Located rl = l;
                    rl.payload = p;
                    rl.disguise = Disguise::Repaired;
                    rl.where = QStringLiteral("伪加密: 加密标记已清除");
                    out = finish(d, rl);
                } else {
                    out.description += QStringLiteral(" (伪加密: 加密标记已清除)");
                }
            }
        }
        return out;
    }
    if (opt.depth == DetectDepth::Quick)
        return d;

    // Deep: the whole file (or the requested window), streamed; then 7zz's signature parser
    if (r.handle() >= 0)
        posix_fadvise(r.handle(), 0, 0, POSIX_FADV_SEQUENTIAL);
    ScanHooks hooks{opt.control, opt.progress, r.size()};
    const qint64 to = opt.scanLimit >= 0 ? std::min(r.size(), opt.scanFrom + opt.scanLimit) : r.size();
    qint64 end = opt.scanFrom;
    const QList<Hit> hits = scan(r, opt.scanFrom, to, 1, &hooks, &end);
    d.scanEnd = end;
    if (!hits.isEmpty()) {
        Detection out = finish(d, fromHit(hits.first(), Disguise::Embedded, carrierMime(r.at(0, 64))));
        out.scanEnd = end;
        return out;
    }
    if (end < r.size() || (opt.control && opt.control->isCancelled()))
        return d;
    for (const auto &[fmt, off] : sz::parserScan(first)) {
        if (fmt == Format::Unknown || off <= 0)
            continue;
        Detection out = finish(d, fromHit(Hit{fmt, off, -1, {}, false}, Disguise::Embedded, carrierMime(r.at(0, 64))));
        out.scanEnd = end;
        return out;
    }
    return d;
}


QString formatName(Format f) { return displayFormat(f); }

quint32 crc32(const char *data, qint64 n, quint32 crc)
{
    static const auto table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (qint64 i = 0; i < n; ++i)
        crc = table[(crc ^ quint8(data[i])) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

QString openPath(const Detection &d)
{
    if (d.volumes.scheme == VolumeScheme::ZipSplit && !d.volumes.volumes.isEmpty())
        return d.volumes.volumes.constLast();
    return d.volumes.volumes.value(0, d.path);
}

View::View(const QString &path, const Payload &payload) { addPart(path, payload); }

View::View(const Detection &d)
{
    const VolumeSet &v = d.volumes;
    if (v.scheme == VolumeScheme::Numbered && v.volumes.size() > 1 && (!v.parts.isEmpty() || d.plainFile())) {
        for (int i = 0; i < v.volumes.size(); ++i)
            addPart(v.volumes[i], v.parts.value(i));
    } else if (v.scheme == VolumeScheme::ZipSplit && !v.parts.isEmpty()) {
        addPart(openPath(d), v.parts.constLast());
    } else {
        addPart(openPath(d), d.payload);
    }
}

void View::addPart(const QString &path, const Payload &payload)
{
    Part p;
    p.path = path;
    p.payload = payload;
    const qint64 fsize = QFileInfo(path).size();
    p.payload.offset = std::clamp<qint64>(payload.offset, 0, fsize);
    const qint64 rest = fsize - p.payload.offset;
    p.length = std::max<qint64>(0, payload.length >= 0 ? std::min(payload.length, rest) : rest);
    size_ += p.length;
    parts_.push_back(std::move(p));
}

bool View::open()
{
    for (Part &p : parts_) {
        p.file = std::make_unique<QFile>(p.path);
        if (!p.file->open(QIODevice::ReadOnly))
            return false;
    }
    return true;
}

// `within` and the result are in the part's view coordinates
qint64 View::readPart(Part &p, qint64 within, char *buf, qint64 n)
{
    n = std::min(n, p.length - within);
    if (n <= 0)
        return 0;
    const Payload &pl = p.payload;
    const Obfuscation &o = pl.obfuscation;
    qint64 got;
    if (!o.reversed) {
        if (!p.file->seek(pl.offset + within))
            return -1;
        got = p.file->read(buf, n);
    } else {
        if (!p.file->seek(pl.offset + p.length - within - n))
            return -1;
        got = p.file->read(buf, n);
        if (got != n)
            return -1;
        std::reverse(buf, buf + n);
    }
    if (got <= 0)
        return got;
    if (!o.xorKey.isEmpty() || o.add) {
        const qint64 lim = o.limit < 0 ? got : std::clamp<qint64>(o.limit - within, 0, got);
        const qsizetype k = o.xorKey.size();
        for (qint64 i = 0; i < lim; ++i) {
            quint8 c = quint8(buf[i]);
            if (k)
                c ^= quint8(o.xorKey[qsizetype((within + i) % k)]);
            buf[i] = char(quint8(c - o.add));
        }
    }
    if (within < pl.head.size()) {
        const qint64 m = std::min<qint64>(got, pl.head.size() - within);
        std::memcpy(buf, pl.head.constData() + within, size_t(m));
    }
    if (!pl.patches.isEmpty()) {
        auto it = std::lower_bound(pl.patches.cbegin(), pl.patches.cend(), within,
                                   [](const Patch &a, qint64 pos) { return a.at + a.bytes.size() <= pos; });
        for (; it != pl.patches.cend() && it->at < within + got; ++it) {
            const qint64 from = std::max(it->at, within), to = std::min<qint64>(it->at + it->bytes.size(), within + got);
            std::memcpy(buf + (from - within), it->bytes.constData() + (from - it->at), size_t(to - from));
        }
    }
    return got;
}

qint64 View::read(qint64 pos, char *buf, qint64 n)
{
    if (pos >= size_ || n <= 0)
        return 0;
    n = std::min(n, size_ - pos);
    qint64 done = 0, base = 0;
    for (Part &p : parts_) {
        if (done >= n)
            break;
        const qint64 cur = pos + done;
        if (cur >= base + p.length) {
            base += p.length;
            continue;
        }
        const qint64 within = cur - base;
        const qint64 want = std::min(n - done, p.length - within);
        const qint64 got = readPart(p, within, buf + done, want);
        if (got <= 0)
            return done ? done : -1;
        done += got;
        base += p.length;
        if (got < want)
            break;
    }
    return done;
}

QByteArray View::readAt(qint64 pos, qint64 n)
{
    QByteArray b(qsizetype(std::max<qint64>(0, std::min(n, size_ - pos))), Qt::Uninitialized);
    const qint64 got = read(pos, b.data(), b.size());
    b.resize(qsizetype(std::max<qint64>(0, got)));
    return b;
}

bool needsMaterialize(const Detection &d)
{
    if (!d.plainFile() || d.volumes.renamedParts)
        return true;
    return std::any_of(d.volumes.parts.cbegin(), d.volumes.parts.cend(), [](const Payload &p) { return !p.plain(); });
}

namespace {

QString extFor(Format f)
{
    switch (f) {
    case Format::SevenZip: return QStringLiteral("7z");
    case Format::Zip: return QStringLiteral("zip");
    case Format::Rar4:
    case Format::Rar5: return QStringLiteral("rar");
    case Format::Tar: return QStringLiteral("tar");
    case Format::Gzip: return QStringLiteral("gz");
    case Format::Bzip2: return QStringLiteral("bz2");
    case Format::Xz: return QStringLiteral("xz");
    case Format::Zstd: return QStringLiteral("zst");
    case Format::Iso: return QStringLiteral("iso");
    case Format::Cab: return QStringLiteral("cab");
    case Format::Arj: return QStringLiteral("arj");
    case Format::Lzh: return QStringLiteral("lzh");
    case Format::Wim: return QStringLiteral("wim");
    default: return QStringLiteral("bin");
    }
}

bool copyView(View &v, const QString &out, Control *control)
{
    QFile f(out);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    QByteArray buf(4 * 1024 * 1024, Qt::Uninitialized);
    for (qint64 pos = 0; pos < v.size();) {
        if (control && !control->checkpoint())
            return false;
        const qint64 n = v.read(pos, buf.data(), buf.size());
        if (n <= 0 || f.write(buf.constData(), n) != n)
            return false;
        pos += n;
    }
    return true;
}

} // namespace

QString materialize(const Detection &d, const QString &dir, Control *control)
{
    QDir().mkpath(dir);
    const VolumeSet &v = d.volumes;
    const bool multi = v.volumes.size() > 1;
    const bool plainParts = std::all_of(v.parts.cbegin(), v.parts.cend(), [](const Payload &p) { return p.plain(); }) && d.plainFile();
    const bool perVolume = multi && (v.scheme == VolumeScheme::RarPart || v.scheme == VolumeScheme::RarOld || v.scheme == VolumeScheme::ZipSplit
                                     || (v.scheme == VolumeScheme::Numbered && plainParts));
    if (!perVolume) {
        View view(d);
        if (!view.open())
            return {};
        const QString out = QDir(dir).absoluteFilePath(QFileInfo(d.path).completeBaseName() + QStringLiteral(".hx-erabu-")
                                                       + QString::number(QDateTime::currentMSecsSinceEpoch()) + QLatin1Char('.') + extFor(d.format));
        if (!copyView(view, out, control)) {
            QFile::remove(out);
            return {};
        }
        return out;
    }
    // a folder of the set under the scheme's own names: links for plain parts, copies of the others
    const QString folder = QDir(dir).absoluteFilePath(QStringLiteral(".hx-erabu-vols-%1-%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(quintptr(&d), 0, 16));
    if (!QDir().mkpath(folder))
        return {};
    const int count = int(v.volumes.size());
    const int width = std::max(1, int(QString::number(count).size()));
    QString open;
    for (int i = 0; i < count; ++i) {
        QString name;
        switch (v.scheme) {
        case VolumeScheme::ZipSplit:
            name = i + 1 == count ? QStringLiteral("hx-erabu.zip") : QStringLiteral("hx-erabu.z%1").arg(i + 1, 2, 10, QLatin1Char('0'));
            break;
        case VolumeScheme::Numbered: name = QStringLiteral("hx-erabu.%1.%2").arg(extFor(d.format)).arg(i + 1, 3, 10, QLatin1Char('0')); break;
        default: name = QStringLiteral("hx-erabu.part%1.rar").arg(i + 1, width, 10, QLatin1Char('0')); break;
        }
        const QString out = QDir(folder).absoluteFilePath(name);
        const Payload part = v.parts.isEmpty() ? (i == 0 ? d.payload : Payload{}) : v.parts.value(i);
        bool ok;
        if (part.plain()) {
            ok = QFile::link(v.volumes[i], out);
        } else {
            View one(v.volumes[i], part);
            ok = one.open() && copyView(one, out, control);
        }
        if (!ok) {
            QDir(folder).removeRecursively();
            return {};
        }
        if (v.scheme == VolumeScheme::ZipSplit ? i + 1 == count : i == 0)
            open = out;
    }
    return open;
}

void dropMaterialized(const QString &path)
{
    if (path.isEmpty())
        return;
    const QFileInfo fi(path);
    if (fi.dir().dirName().startsWith(QLatin1String(".hx-erabu-vols-")))
        QDir(fi.path()).removeRecursively();
    else
        QFile::remove(path);
}

} // namespace detail

Format guessFromName(const QString &fileName)
{
    const QString n = fileName.toLower();
    static const QRegularExpression part(QStringLiteral("\\.part\\d+\\.rar$|\\.r\\d\\d$"));
    if (part.match(n).hasMatch() || n.endsWith(QLatin1String(".rar")) || n.endsWith(QLatin1String(".cbr")))
        return Format::Rar5;
    if (n.endsWith(QLatin1String(".7z")) || n.contains(QLatin1String(".7z.0")))
        return Format::SevenZip;
    if (n.endsWith(QLatin1String(".zip")) || n.contains(QLatin1String(".zip.0")) || n.endsWith(QLatin1String(".cbz")))
        return Format::Zip;
    for (Format f : {Format::Tar, Format::Gzip, Format::Bzip2, Format::Xz, Format::Zstd, Format::Lzip, Format::Lz4,
                     Format::Iso, Format::Cab, Format::Arj, Format::Lzh, Format::Wim, Format::Xar})
        if (extensionFits(n, f) && !n.endsWith(QLatin1String(".a")))
            return f;
    static const QRegularExpression numbered(QStringLiteral("\\.001$"));
    if (numbered.match(n).hasMatch())
        return Format::Zip; // unknown split: something archive-like
    return Format::Unknown;
}

Detection detect(const QString &path, DetectDepth depth)
{
    DetectOptions opt;
    opt.depth = depth;
    return detectImpl(path, opt, kQuickRegion);
}

Detection detect(const QString &path, const DetectOptions &options)
{
    return detectImpl(path, options, kQuickRegion);
}

} // namespace erabu::archive
