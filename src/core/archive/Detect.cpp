// detect(): what a file really is, whatever its name. Magic at the head, an Apate tail, a zip directory at the tail,
// the structure of the carrier (mp4 boxes, Matroska elements, jpeg/png ends), then (Deep) a chunked signature scan
// of the whole file and 7zz's own signature parser. Every candidate is validated by its header CRC or directory
// before it is reported; the volume set comes from the name.
#include "Internal.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <cstring>

namespace erabu::archive {
using namespace detail;

namespace {

quint16 le16(const char *p) { return quint16(quint8(p[0]) | quint8(p[1]) << 8); }
quint32 le32(const char *p) { return quint32(le16(p)) | quint32(le16(p + 2)) << 16; }
quint64 le64(const char *p) { return quint64(le32(p)) | quint64(le32(p + 4)) << 32; }
quint32 be32(const char *p) { return quint32(quint8(p[0])) << 24 | quint32(quint8(p[1])) << 16 | quint32(quint8(p[2])) << 8 | quint8(p[3]); }
quint64 be64(const char *p) { return quint64(be32(p)) << 32 | be32(p + 4); }

const QByteArray kSig7z("7z\xBC\xAF\x27\x1C", 6);
const QByteArray kSigRar5("Rar!\x1A\x07\x01\x00", 8);
const QByteArray kSigRar4("Rar!\x1A\x07\x00", 7);
const QByteArray kSigEocd("PK\x05\x06", 4);
const QByteArray kSigLocal("PK\x03\x04", 4);

bool startsWith(const QByteArray &b, qint64 at, const QByteArray &sig)
{
    return b.size() >= at + sig.size() && std::memcmp(b.constData() + at, sig.constData(), size_t(sig.size())) == 0;
}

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

// ---- candidate validation (offsets are in the file) ------------------------------------------------------------

struct Hit {
    Format format = Format::Unknown;
    qint64 offset = 0;
    qint64 length = -1;
};

class Reader {
public:
    explicit Reader(const QString &path) : f_(path) { ok_ = f_.open(QIODevice::ReadOnly); size_ = ok_ ? f_.size() : 0; }
    bool ok() const { return ok_; }
    qint64 size() const { return size_; }
    QByteArray at(qint64 pos, qint64 n)
    {
        if (pos < 0 || pos >= size_ || n <= 0)
            return {};
        f_.seek(pos);
        return f_.read(std::min(n, size_ - pos));
    }

private:
    QFile f_;
    bool ok_ = false;
    qint64 size_ = 0;
};

std::optional<Hit> valid7z(Reader &r, qint64 p, bool split = false)
{
    const QByteArray h = r.at(p, 32);
    if (h.size() < 32 || !startsWith(h, 0, kSig7z))
        return std::nullopt;
    if (crc32(h.constData() + 12, 20) != le32(h.constData() + 8))
        return std::nullopt;
    const quint64 nextOff = le64(h.constData() + 12), nextSize = le64(h.constData() + 20);
    const quint64 len = 32 + nextOff + nextSize;
    if (split) // the first part of name.7z.001: the header is in a later part
        return Hit{Format::SevenZip, p, -1};
    if (nextSize == 0 || len > quint64(r.size() - p))
        return std::nullopt;
    return Hit{Format::SevenZip, p, qint64(len)};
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

std::optional<Hit> validRar5(Reader &r, qint64 p)
{
    const QByteArray h = r.at(p, 8 + 4 + 3 + 64);
    if (!startsWith(h, 0, kSigRar5) || h.size() < 16)
        return std::nullopt;
    int pos = 12;
    quint64 size = 0;
    if (!readVint(h, pos, size) || size == 0 || size > 2 * 1024 * 1024)
        return std::nullopt;
    const QByteArray block = r.at(p + 12, (pos - 12) + qint64(size));
    if (block.size() != (pos - 12) + qint64(size) || crc32(block.constData(), block.size()) != le32(h.constData() + 8))
        return std::nullopt;
    return Hit{Format::Rar5, p, -1};
}

std::optional<Hit> validRar4(Reader &r, qint64 p)
{
    const QByteArray h = r.at(p, 7 + 13);
    if (!startsWith(h, 0, kSigRar4) || h.size() < 14)
        return std::nullopt;
    const char *m = h.constData() + 7;
    if (quint8(m[2]) != 0x73)
        return std::nullopt;
    const quint16 headSize = le16(m + 5);
    if (headSize < 7 || headSize > 1024)
        return std::nullopt;
    const QByteArray main = r.at(p + 7 + 2, headSize - 2);
    if (main.size() != headSize - 2 || (crc32(main.constData(), main.size()) & 0xFFFF) != le16(m))
        return std::nullopt;
    return Hit{Format::Rar4, p, -1};
}

// A zip from its end of central directory record at e (and its zip64 locator before it)
std::optional<Hit> validZipEocd(Reader &r, qint64 e)
{
    const QByteArray h = r.at(e, 22);
    if (h.size() < 22 || !startsWith(h, 0, kSigEocd))
        return std::nullopt;
    const char *c = h.constData();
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
    const qint64 start = cdEnd - qint64(cdSize) - qint64(cdOff);
    if (start < 0 || qint64(cdSize) > cdEnd)
        return std::nullopt;
    if (cdSize > 0) {
        if (!startsWith(r.at(cdEnd - qint64(cdSize), 4), 0, QByteArray("PK\x01\x02", 4)))
            return std::nullopt;
        const QByteArray first = r.at(start, 4);
        if (!startsWith(first, 0, kSigLocal) && !startsWith(first, 0, QByteArray("PK\x07\x08", 4)))
            return std::nullopt;
    }
    return Hit{Format::Zip, start, e + 22 + commentLen - start};
}

std::optional<Hit> validAt(Reader &r, qint64 p, char kind)
{
    switch (kind) {
    case '7': return valid7z(r, p);
    case '5': return validRar5(r, p);
    case '4': return validRar4(r, p);
    case 'E': return validZipEocd(r, p);
    }
    return std::nullopt;
}

// Every validated archive starting in [from, to) of the file, in order. Chunked (4 MiB), so any size is fine.
QList<Hit> scan(Reader &r, qint64 from, qint64 to, Control *control = nullptr, int maxHits = 8)
{
    QList<Hit> hits;
    constexpr qint64 kChunk = 4 * 1024 * 1024, kOverlap = 16;
    to = std::min(to, r.size());
    for (qint64 base = std::max<qint64>(0, from); base < to && hits.size() < maxHits; base += kChunk) {
        if (control && !control->checkpoint())
            break;
        const QByteArray b = r.at(base, std::min(kChunk + kOverlap, to - base + kOverlap));
        const char *s = b.constData();
        const qint64 n = std::min<qint64>(b.size(), to - base);
        for (qint64 i = 0; i < n; ++i) {
            const char c = s[i];
            char kind = 0;
            if (c == '7' && i + 6 <= b.size() && std::memcmp(s + i, kSig7z.constData(), 6) == 0)
                kind = '7';
            else if (c == 'R' && i + 8 <= b.size() && std::memcmp(s + i, kSigRar5.constData(), 8) == 0)
                kind = '5';
            else if (c == 'R' && i + 7 <= b.size() && std::memcmp(s + i, kSigRar4.constData(), 7) == 0)
                kind = '4';
            else if (c == 'P' && i + 4 <= b.size() && std::memcmp(s + i, kSigEocd.constData(), 4) == 0)
                kind = 'E';
            if (!kind)
                continue;
            if (auto h = validAt(r, base + i, kind)) {
                if (h->offset >= from || kind == 'E') {
                    const bool dup = std::any_of(hits.cbegin(), hits.cend(), [&](const Hit &x) { return x.offset == h->offset; });
                    if (!dup)
                        hits.append(*h);
                }
                if (hits.size() >= maxHits)
                    break;
            }
        }
    }
    std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.offset < b.offset; });
    return hits;
}

// ---- carrier structure ------------------------------------------------------------------------------------------

struct Region {
    qint64 from, to;
    QString what; // "mp4 free 盒", "视频之后"
};

// MP4/QuickTime top-level boxes: non-media boxes and whatever follows the last box
QList<Region> mp4Regions(Reader &r)
{
    QList<Region> out;
    static const QSet<QByteArray> media = {"ftyp", "moov", "mdat", "moof", "mfra", "sidx", "styp", "emsg", "prft", "pdin", "meco", "ssix"};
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
        bool printable = std::all_of(type.cbegin(), type.cend(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '\xA9'; });
        if (!printable || size < quint64(hdr) || qint64(size) > r.size() - pos) {
            out.append({pos, r.size(), QStringLiteral("视频之后")}); // garbage where a box should be: data appended
            return out;
        }
        if (!media.contains(type))
            out.append({pos + hdr, pos + qint64(size), QStringLiteral("mp4 %1 盒").arg(QString::fromLatin1(type).trimmed())});
        else if (type == "moov") {
            // udta / uuid / free inside moov
            qint64 sub = pos + hdr;
            for (int g = 0; sub + 8 <= pos + qint64(size) && g < 10000; ++g) {
                const QByteArray sh = r.at(sub, 8);
                const quint32 ss = be32(sh.constData());
                const QByteArray st = sh.mid(4, 4);
                if (ss < 8 || sub + ss > pos + qint64(size))
                    break;
                if (st == "udta" || st == "uuid" || st == "free" || st == "skip" || st == "meta")
                    out.append({sub + 8, sub + ss, QStringLiteral("mp4 moov/%1 盒").arg(QString::fromLatin1(st))});
                sub += ss;
            }
        }
        pos += qint64(size);
    }
    if (pos < r.size())
        out.append({pos, r.size(), QStringLiteral("视频之后")});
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
            out.append({start, r.size(), QStringLiteral("视频之后")});
            return out;
        }
        pos = end;
    }
    if (pos < r.size())
        out.append({pos, r.size(), QStringLiteral("视频之后")});
    return out;
}

// End of a JPEG (EOI after the scan) or PNG (IEND): the rest is appended data
QList<Region> imageRegions(Reader &r, const QString &mime)
{
    if (mime == QLatin1String("image/png")) {
        qint64 pos = 8;
        for (int g = 0; pos + 12 <= r.size() && g < 100000; ++g) {
            const QByteArray h = r.at(pos, 8);
            const qint64 len = be32(h.constData());
            pos += 12 + len;
            if (h.mid(4, 4) == "IEND")
                return pos < r.size() ? QList<Region>{{pos, r.size(), QStringLiteral("图片之后")}} : QList<Region>{};
        }
        return {};
    }
    if (mime == QLatin1String("image/jpeg")) {
        // the last EOI in the first part of the file is unreliable with thumbnails; scanning for archives after
        // the first FFD9 that is followed by a validated archive is what the region scan does anyway
        return {{2, r.size(), QStringLiteral("图片之后")}};
    }
    return {};
}

Detection finish(Detection d, const Hit &h, Disguise kind, const QString &carrier, const QString &where = {})
{
    d.format = h.format;
    d.disguise = kind;
    d.payload.offset = h.offset;
    d.payload.length = h.length;
    d.carrierMime = carrier;
    const QString fmt = formatName(h.format);
    const QString word = carrierWord(carrier);
    switch (kind) {
    case Disguise::None: d.description = QStringLiteral("%1 压缩包").arg(fmt); break;
    case Disguise::Renamed: d.description = QStringLiteral("已识别: 改了扩展名的 %1").arg(fmt); break;
    case Disguise::Appended:
        d.description = QStringLiteral("已识别: 伪装成%1的 %2 (接在%1后面, 偏移 %3)").arg(word, fmt).arg(h.offset);
        break;
    case Disguise::Apate: d.description = QStringLiteral("已识别: 伪装成%1的 %2 (Apate 一键伪装, 原文件头已还原)").arg(word, fmt); break;
    case Disguise::ContainerBox: d.description = QStringLiteral("已识别: 藏在%1里的 %2 (%3)").arg(word, fmt, where); break;
    case Disguise::Embedded: d.description = QStringLiteral("已识别: %1中间的 %2 (偏移 %3)").arg(word, fmt).arg(h.offset); break;
    case Disguise::Sfx: d.description = QStringLiteral("自解压程序里的 %1").arg(fmt); break;
    }
    return d;
}

// rippod/apate: [mask (a whole playable mp4)][original bytes from mask.size() on][original head reversed][int32 LE mask size]
std::optional<Detection> apate(Reader &r, Detection d, const QString &carrier)
{
    const QByteArray tail = r.at(r.size() - 4, 4);
    if (tail.size() != 4)
        return std::nullopt;
    const qint64 n = qint32(le32(tail.constData()));
    if (n <= 0 || n > 400 * 1024 * 1024 || 2 * n + 4 > r.size())
        return std::nullopt;
    QByteArray head = r.at(r.size() - 4 - n, n);
    if (head.size() != n)
        return std::nullopt;
    std::reverse(head.begin(), head.end());
    const Format f = magic(head.left(0x9010));
    if (f == Format::Unknown)
        return std::nullopt;
    d.payload.head = head;
    const qint64 length = r.size() - 4 - n;
    // validate the restored archive where a header check exists
    Hit h{f, 0, length};
    if (f == Format::SevenZip) {
        if (crc32(head.constData() + 12, 20) != le32(head.constData() + 8))
            return std::nullopt;
    }
    Detection out = finish(d, h, Disguise::Apate, carrier);
    out.payload.head = head;
    return out;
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

// ---- volumes ---------------------------------------------------------------------------------------------------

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

} // namespace

namespace detail {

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

// The file 7zz and the volume logic open first: .zip for a .z01 split, else the first volume
QString openPath(const Detection &d)
{
    if (d.volumes.scheme == VolumeScheme::ZipSplit && !d.volumes.volumes.isEmpty())
        return d.volumes.volumes.constLast();
    return d.volumes.volumes.value(0, d.path);
}

View::View(const Detection &d) : head_(d.payload.head)
{
    if (d.volumes.scheme == VolumeScheme::Numbered && d.plainFile()) {
        for (const QString &p : d.volumes.volumes)
            parts_.push_back({p, 0, QFileInfo(p).size(), nullptr});
    } else {
        const QString p = openPath(d);
        const qint64 fsize = QFileInfo(p).size();
        const qint64 len = d.payload.length >= 0 ? std::min(d.payload.length, fsize - d.payload.offset) : fsize - d.payload.offset;
        parts_.push_back({p, d.payload.offset, std::max<qint64>(0, len), nullptr});
    }
    for (const Part &p : parts_)
        size_ += p.length;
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

qint64 View::read(qint64 pos, char *buf, qint64 n)
{
    if (pos >= size_ || n <= 0)
        return 0;
    n = std::min(n, size_ - pos);
    qint64 done = 0;
    qint64 base = 0;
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
        if (!p.file->seek(p.offset + within))
            return done ? done : -1;
        const qint64 got = p.file->read(buf + done, want);
        if (got <= 0)
            return done ? done : -1;
        done += got;
        base += p.length;
        if (got < want)
            break;
    }
    // the Apate head replaces the first bytes of the view
    if (pos < head_.size()) {
        const qint64 m = std::min<qint64>(done, head_.size() - pos);
        std::memcpy(buf, head_.constData() + pos, size_t(m));
    }
    return done;
}

QByteArray View::readAt(qint64 pos, qint64 n)
{
    QByteArray b(int(std::max<qint64>(0, std::min(n, size_ - pos))), Qt::Uninitialized);
    const qint64 got = read(pos, b.data(), b.size());
    b.resize(int(std::max<qint64>(0, got)));
    return b;
}

bool needsMaterialize(const Detection &d)
{
    return !d.plainFile();
}

QString materialize(const Detection &d, const QString &dir, Control *control)
{
    View v(d);
    if (!v.open())
        return {};
    QDir().mkpath(dir);
    const QString name = QFileInfo(d.path).completeBaseName() + QStringLiteral(".hx-erabu-") +
                         QString::number(QDateTime::currentMSecsSinceEpoch()) + QLatin1Char('.') +
                         (d.format == Format::SevenZip ? QStringLiteral("7z") : d.format == Format::Zip ? QStringLiteral("zip") : QStringLiteral("rar"));
    const QString out = QDir(dir).absoluteFilePath(name);
    QFile f(out);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return {};
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    QByteArray buf(4 * 1024 * 1024, Qt::Uninitialized);
    for (qint64 pos = 0; pos < v.size();) {
        if (control && !control->checkpoint()) {
            f.remove();
            return {};
        }
        const qint64 n = v.read(pos, buf.data(), buf.size());
        if (n <= 0 || f.write(buf.constData(), n) != n) {
            f.remove();
            return {};
        }
        pos += n;
    }
    return out;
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
    Detection d;
    const QFileInfo fi(path);
    d.path = fi.absoluteFilePath();
    d.volumes = volumeSet(d.path);
    const QString first = openPath(d);
    Reader r(QFileInfo::exists(first) ? first : d.path);
    if (!r.ok() || r.size() == 0)
        return d;
    const QByteArray head = r.at(0, 0x9010);
    const QString name = QFileInfo(first).fileName();

    // 1. the archive is the file
    const Format f = magic(head);
    if (f != Format::Unknown) {
        Hit h{f, 0, -1};
        if (f == Format::SevenZip && !valid7z(r, 0, d.volumes.volumes.size() > 1))
            h.format = Format::Unknown;
        if (h.format != Format::Unknown)
            return finish(d, h, extensionFits(name, f) || d.volumes.scheme != VolumeScheme::Single ? Disguise::None : Disguise::Renamed, {});
    }
    const QString carrier = carrierMime(head);

    // 2. Apate: original head reversed at the tail
    if (auto a = apate(r, d, carrier))
        return *a;

    // 3. zip directory at the tail (图种 with a zip; the central directory offsets are relative to the zip start)
    {
        const qint64 tailFrom = std::max<qint64>(0, r.size() - (65535 + 22));
        const QByteArray tail = r.at(tailFrom, r.size() - tailFrom);
        for (qint64 i = tail.size() - 22; i >= 0; --i) {
            if (tail[i] == 'P' && startsWith(tail, i, kSigEocd)) {
                if (auto h = validZipEocd(r, tailFrom + i)) {
                    const Disguise kind = carrier == QLatin1String("application/x-executable") ? Disguise::Sfx : Disguise::Appended;
                    return finish(d, *h, h->offset == 0 ? Disguise::Renamed : kind, carrier);
                }
                break;
            }
        }
    }

    // 4. the carrier's own structure
    QList<Region> regions;
    if (carrier == QLatin1String("video/mp4") || carrier == QLatin1String("video/quicktime"))
        regions = mp4Regions(r);
    else if (carrier == QLatin1String("video/x-matroska"))
        regions = mkvRegions(r);
    else if (carrier.startsWith(QLatin1String("image/")))
        regions = imageRegions(r, carrier);
    else if (carrier == QLatin1String("application/x-executable"))
        regions = {{0, std::min<qint64>(r.size(), 16 * 1024 * 1024), QStringLiteral("自解压")}};
    for (const Region &g : regions) {
        // regions are small (boxes) or the trailing part; a huge trailing region is left to Deep
        if (depth == DetectDepth::Quick && g.to - g.from > 64 * 1024 * 1024 && g.what != QStringLiteral("视频之后"))
            continue;
        const qint64 to = depth == DetectDepth::Quick ? std::min(g.to, g.from + 64 * 1024 * 1024) : g.to;
        const QList<Hit> hits = scan(r, g.from, to, nullptr, 1);
        if (hits.isEmpty())
            continue;
        Hit h = hits.first();
        if (h.length < 0 && g.to < r.size())
            h.length = g.to - h.offset;
        if (g.what == QStringLiteral("自解压"))
            return finish(d, h, Disguise::Sfx, carrier);
        if (g.what.endsWith(QStringLiteral("之后")))
            return finish(d, h, Disguise::Appended, carrier);
        return finish(d, h, Disguise::ContainerBox, carrier, g.what);
    }
    if (depth == DetectDepth::Quick)
        return d;

    // 5. Deep: the whole file, then 7zz's signature parser
    const QList<Hit> hits = scan(r, 0, r.size(), nullptr, 4);
    if (!hits.isEmpty())
        return finish(d, hits.first(), Disguise::Embedded, carrier);
    for (const auto &[fmt, off] : sz::parserScan(first)) {
        if (fmt == Format::Unknown || off <= 0)
            continue;
        return finish(d, Hit{fmt, off, -1}, Disguise::Embedded, carrier);
    }
    return d;
}

} // namespace erabu::archive
