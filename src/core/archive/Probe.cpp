// probe(): whether an archive is encrypted (headers or data) and what the cheapest password check for it is, read
// from its own headers without decrypting anything: the zip central directory and local headers, RAR5 encryption
// records, RAR4 flags, the 7z header (plain or AES-encoded). Falls back to a header-only libarchive pass.
#include "Internal.h"

#include <QStandardPaths>

#include <QFileInfo>

#include <archive.h>
#include <archive_entry.h>

#include <cstring>

namespace erabu::archive {
namespace detail {

namespace {

quint16 le16(const char *p) { return quint16(quint8(p[0]) | quint8(p[1]) << 8); }
quint32 le32(const char *p) { return quint32(le16(p)) | quint32(le16(p + 2)) << 16; }
quint64 le64(const char *p) { return quint64(le32(p)) | quint64(le32(p + 4)) << 32; }

bool vint(const QByteArray &b, int &pos, quint64 &out)
{
    out = 0;
    if (pos < 0)
        return false;
    for (int shift = 0; pos < b.size() && shift < 64; shift += 7) {
        const quint8 c = quint8(b[pos++]);
        out |= quint64(c & 0x7F) << shift;
        if (!(c & 0x80))
            return true;
    }
    return false;
}

Probe probeZip(View &v)
{
    Probe p;
    auto dir = readZipDirectory(v);
    if (!dir)
        return p;
    p.known = true;
    const ZipEntry *best = nullptr;
    int bestIndex = -1;
    for (int i = 0; i < dir->entries.size(); ++i) {
        const ZipEntry &e = dir->entries[i];
        if (!e.encrypted())
            continue;
        p.enc.data = true;
        if (e.name.endsWith('/'))
            continue;
        if (!best || (e.packed < best->packed && e.size > 0) || best->size == 0) {
            best = &e;
            bestIndex = i;
        }
    }
    if (!best)
        return p;
    p.smallestEncrypted = decode(best->name, {});
    p.smallestIndex = bestIndex;
    const QByteArray lh = v.readAt(best->localOffset, 30);
    if (lh.size() < 30 || le32(lh.constData()) != 0x04034b50)
        return p;
    const qint64 data = best->localOffset + 30 + le16(lh.constData() + 26) + le16(lh.constData() + 28);
    if (best->method == 99) {
        const int saltLen = 4 + 4 * best->aesStrength;
        if (best->aesStrength < 1 || best->aesStrength > 3)
            return p;
        const QByteArray s = v.readAt(data, saltLen + 2);
        if (s.size() == saltLen + 2) {
            p.cheap.kind = CheapCheck::ZipAes;
            p.cheap.strength = best->aesStrength;
            p.cheap.salt = s.left(saltLen);
            p.cheap.verifier = s.mid(saltLen, 2);
        }
    } else if (!(best->flags & 0x40)) { // not "strong encryption"
        const QByteArray h = v.readAt(data, 12);
        if (h.size() == 12) {
            p.cheap.kind = CheapCheck::ZipCrypto;
            p.cheap.header = h;
            p.cheap.checkByte = (best->flags & 0x08) ? quint8(best->modTime >> 8) : quint8(best->crc >> 24);
        }
    }
    return p;
}

// RAR5 blocks: [crc32][vint size][size bytes: vint type, vint flags, (vint extra size), (vint data size), ...]
Probe probeRar5(View &v)
{
    Probe p;
    qint64 pos = 8;
    qint64 smallest = -1;
    for (int guard = 0; guard < 4096 && pos < v.size(); ++guard) {
        const QByteArray pre = v.readAt(pos, 4 + 3);
        if (pre.size() < 5)
            break;
        int i = 4;
        quint64 size = 0;
        if (!vint(pre, i, size) || size == 0 || size > 4 * 1024 * 1024)
            break;
        const QByteArray h = v.readAt(pos + i, qint64(size));
        if (h.size() != qint64(size))
            break;
        int q = 0;
        quint64 type = 0, flags = 0, extra = 0, dataSize = 0;
        vint(h, q, type);
        vint(h, q, flags);
        if (flags & 1)
            vint(h, q, extra);
        if (flags & 2)
            vint(h, q, dataSize);
        if (type == 4) { // archive encryption header: everything after is encrypted
            quint64 ver = 0, eflags = 0;
            vint(h, q, ver);
            vint(h, q, eflags);
            p.known = true;
            p.enc.headers = true;
            p.enc.data = true;
            if (q + 1 + 16 <= h.size()) {
                const int lg2 = quint8(h[q]);
                const QByteArray salt = h.mid(q + 1, 16);
                if ((eflags & 1) && q + 17 + 12 <= h.size()) {
                    p.cheap.kind = CheapCheck::Rar5;
                    p.cheap.lg2Count = lg2;
                    p.cheap.salt = salt;
                    p.cheap.verifier = h.mid(q + 17, 8);
                }
            }
            return p;
        }
        if (type == 2 && extra > 0 && extra <= quint64(h.size())) {
            // file header: an encryption record (type 1) in its extra area
            p.known = true;
            quint64 fileFlags = 0, unpacked = 0, attr = 0, comp = 0, host = 0, nameLen = 0;
            int f = q;
            vint(h, f, fileFlags);
            vint(h, f, unpacked);
            vint(h, f, attr);
            if (fileFlags & 2)
                f += 4;
            if (fileFlags & 4)
                f += 4;
            vint(h, f, comp);
            vint(h, f, host);
            vint(h, f, nameLen);
            const QString fileName = QString::fromUtf8(h.mid(f, int(nameLen)));
            const bool isDir = fileFlags & 1;
            const QByteArray ex = h.right(int(extra));
            int e = 0;
            while (e < ex.size()) {
                quint64 rsize = 0, rtype = 0;
                const int rstart = e;
                if (!vint(ex, e, rsize) || rsize == 0 || rsize > quint64(ex.size() - e))
                    break; // a record past the extra area (a huge size wrapped the index negative)
                const int rend = e + int(rsize);
                vint(ex, e, rtype);
                if (rtype == 1) {
                    p.enc.data = true;
                    quint64 ver = 0, eflags = 0;
                    vint(ex, e, ver);
                    vint(ex, e, eflags);
                    if (!isDir && (smallest < 0 || qint64(unpacked) < smallest)) {
                        p.smallestEncrypted = fileName;
                        p.smallestIndex = -1;
                    }
                    if (e + 1 + 16 + 16 + 12 <= ex.size() && (eflags & 1) && !isDir && (smallest < 0 || qint64(unpacked) < smallest)) {
                        smallest = qint64(unpacked);
                        p.cheap.kind = CheapCheck::Rar5;
                        p.cheap.lg2Count = quint8(ex[e]);
                        p.cheap.salt = ex.mid(e + 1, 16);
                        p.cheap.verifier = ex.mid(e + 33, 8);
                    }
                    if (!isDir && smallest < 0)
                        smallest = qint64(unpacked);
                }
                e = rend;
                Q_UNUSED(rstart);
            }
        }
        if (type == 1)
            p.known = true;
        if (type == 5)
            break; // end of archive
        if (dataSize > quint64(v.size()))
            break;
        pos += i + qint64(size) + qint64(dataSize);
    }
    return p;
}

Probe probeRar4(View &v)
{
    Probe p;
    const QByteArray m = v.readAt(7, 7);
    if (m.size() == 7 && quint8(m[2]) == 0x73) {
        p.known = true;
        if (le16(m.constData() + 3) & 0x0080) {
            p.enc.headers = p.enc.data = true;
            return p;
        }
    }
    p.known = false; // data encryption: the libarchive header pass below
    return p;
}

Probe probe7z(View &v)
{
    Probe p;
    const QByteArray sh = v.readAt(0, 32);
    if (sh.size() < 32)
        return p;
    const qint64 nextOff = qint64(le64(sh.constData() + 12)), nextSize = qint64(le64(sh.constData() + 20));
    if (nextSize <= 0 || nextSize > 64 * 1024 * 1024)
        return p;
    const QByteArray next = v.readAt(32 + nextOff, nextSize);
    if (next.isEmpty())
        return p;
    static const QByteArray aes("\x06\xF1\x07\x01", 4);
    if (quint8(next[0]) == 0x17) { // encoded header: AES among its coders = header encryption
        if (next.contains(aes)) {
            p.known = true;
            p.enc.headers = p.enc.data = true;
        }
        return p; // compressed header without AES: libarchive pass decides about data
    }
    if (quint8(next[0]) == 0x01) {
        p.known = true;
        p.enc.data = next.contains(aes);
    }
    return p;
}

// The 7z start header (signature, version, CRC, next header offset and size, CRC): does the next header it names lie
// inside the view? Other formats have no up-front size for libarchive to allocate from, so they pass.
bool declaredSizesFit(View &v)
{
    const QByteArray h = v.readAt(0, 32);
    if (h.size() < 32 || std::memcmp(h.constData(), "7z\xBC\xAF\x27\x1C", 6) != 0)
        return true;
    quint64 offset = 0, size = 0;
    for (int i = 7; i >= 0; --i) {
        offset = (offset << 8) | quint8(h[12 + i]);
        size = (size << 8) | quint8(h[20 + i]);
    }
    const quint64 room = quint64(v.size()) - 32;
    return offset <= room && size <= room - offset;
}

// Header-only pass: entries' encrypted flags and the smallest encrypted file
void probeLibarchive(const Detection &d, Probe &p)
{
    View v(d);
    if (!v.open())
        return;
    // libarchive trusts sizes a header declares and allocates them up front (a 7z start header naming a next header of
    // gigabytes made it ask for 7.4 GB under fuzzing). A header that cannot fit in the bytes we have is not read at all.
    if (!declaredSizesFit(v))
        return;
    struct archive *a = archive_read_new();
    la::supportFormats(a);
    struct Ctx {
        View *v;
        qint64 pos = 0;
        QByteArray buf;
    } ctx{&v, 0, QByteArray(256 * 1024, Qt::Uninitialized)};
    archive_read_set_callback_data(a, &ctx);
    archive_read_set_read_callback(a, [](struct archive *, void *c, const void **out) -> la_ssize_t {
        auto *x = static_cast<Ctx *>(c);
        const qint64 n = x->v->read(x->pos, x->buf.data(), x->buf.size());
        if (n < 0)
            return -1;
        x->pos += n;
        *out = x->buf.constData();
        return la_ssize_t(n);
    });
    archive_read_set_seek_callback(a, [](struct archive *, void *c, la_int64_t off, int whence) -> la_int64_t {
        auto *x = static_cast<Ctx *>(c);
        qint64 base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? x->pos : x->v->size();
        x->pos = std::clamp<qint64>(base + off, 0, x->v->size());
        return x->pos;
    });
    archive_read_set_skip_callback(a, [](struct archive *, void *c, la_int64_t req) -> la_int64_t {
        auto *x = static_cast<Ctx *>(c);
        const qint64 n = std::min<qint64>(req, x->v->size() - x->pos);
        x->pos += n;
        return n;
    });
    if (archive_read_open1(a) != ARCHIVE_OK) {
        const QString err = QString::fromUtf8(archive_error_string(a));
        if (err.contains(QLatin1String("ncrypt"), Qt::CaseInsensitive) || err.contains(QLatin1String("assphrase"))) {
            p.known = true;
            p.enc.headers = p.enc.data = true;
        }
        archive_read_free(a);
        return;
    }
    struct archive_entry *e = nullptr;
    qint64 best = -1;
    int index = 0;
    int r;
    while ((r = archive_read_next_header(a, &e)) == ARCHIVE_OK || r == ARCHIVE_WARN) {
        p.known = true;
        if (archive_entry_is_encrypted(e) || archive_entry_is_data_encrypted(e)) {
            p.enc.data = true;
            const qint64 size = archive_entry_size_is_set(e) ? archive_entry_size(e) : 0;
            if (archive_entry_filetype(e) == AE_IFREG && (best < 0 || (size < best && size > 0))) {
                best = size;
                const char *u = archive_entry_pathname_utf8(e);
                p.smallestEncrypted = u ? QString::fromUtf8(u) : QString::fromLocal8Bit(archive_entry_pathname(e));
                p.smallestIndex = index;
            }
        }
        ++index;
        if (index > 200000)
            break;
    }
    if (r == ARCHIVE_FATAL && !p.known) {
        const QString err = QString::fromUtf8(archive_error_string(a));
        if (err.contains(QLatin1String("ncrypt"), Qt::CaseInsensitive)) {
            p.known = true;
            p.enc.headers = p.enc.data = true;
        }
    }
    archive_read_free(a);
}

} // namespace

std::optional<ZipDirectory> readZipDirectory(View &v)
{
    const qint64 size = v.size();
    const qint64 from = std::max<qint64>(0, size - (65535 + 22));
    const QByteArray tail = v.readAt(from, size - from);
    qint64 e = -1;
    for (qint64 i = tail.size() - 22; i >= 0; --i)
        if (std::memcmp(tail.constData() + i, "PK\x05\x06", 4) == 0) {
            e = i;
            break;
        }
    if (e < 0)
        return std::nullopt;
    const char *c = tail.constData() + e;
    quint64 count = le16(c + 10), cdSize = le32(c + 12), cdOff = le32(c + 16);
    ZipDirectory dir;
    dir.comment = tail.mid(e + 22, le16(c + 20));
    if (cdOff == 0xFFFFFFFF || cdSize == 0xFFFFFFFF || count == 0xFFFF) {
        const qint64 locAt = from + e - 20;
        const QByteArray loc = v.readAt(locAt, 20);
        if (loc.size() == 20 && le32(loc.constData()) == 0x07064b50) {
            const QByteArray rec = v.readAt(qint64(le64(loc.constData() + 8)), 56);
            if (rec.size() == 56 && le32(rec.constData()) == 0x06064b50) {
                count = le64(rec.constData() + 32);
                cdSize = le64(rec.constData() + 40);
                cdOff = le64(rec.constData() + 48);
            }
        }
    }
    if (cdSize > 512ull * 1024 * 1024)
        return std::nullopt;
    const QByteArray cd = v.readAt(qint64(cdOff), qint64(cdSize));
    int pos = 0;
    while (pos + 46 <= cd.size() && le32(cd.constData() + pos) == 0x02014b50) {
        const char *h = cd.constData() + pos;
        ZipEntry z;
        z.flags = le16(h + 8);
        z.method = le16(h + 10);
        z.modTime = le16(h + 12);
        z.crc = le32(h + 16);
        z.packed = le32(h + 20);
        z.size = le32(h + 24);
        const int nameLen = le16(h + 28), extraLen = le16(h + 30), commentLen = le16(h + 32);
        z.localOffset = le32(h + 42);
        z.name = cd.mid(pos + 46, nameLen);
        const QByteArray extra = cd.mid(pos + 46 + nameLen, extraLen);
        for (int x = 0; x + 4 <= extra.size();) {
            const quint16 id = le16(extra.constData() + x), len = le16(extra.constData() + x + 2);
            const char *d = extra.constData() + x + 4;
            if (x + 4 + len > extra.size())
                break; // a field running past the extra block (cut short by the archive, or a lie): not read
            if (id == 0x0001) { // zip64
                int k = 0;
                if (z.size == 0xFFFFFFFF && k + 8 <= len) { z.size = qint64(le64(d + k)); k += 8; }
                if (z.packed == 0xFFFFFFFF && k + 8 <= len) { z.packed = qint64(le64(d + k)); k += 8; }
                if (z.localOffset == 0xFFFFFFFF && k + 8 <= len) { z.localOffset = qint64(le64(d + k)); k += 8; }
            } else if (id == 0x9901 && len >= 7) {
                z.aesStrength = quint8(d[4]);
            }
            x += 4 + len;
        }
        dir.entries.append(z);
        pos += 46 + nameLen + extraLen + commentLen;
    }
    return dir;
}

Probe probe(const Detection &d)
{
    View v(d);
    Probe p;
    switch (d.format) {
    case Format::Tar: case Format::Gzip: case Format::Bzip2: case Format::Xz: case Format::Zstd: case Format::Lzip:
    case Format::Lz4: case Format::Cpio: case Format::Ar:
        // no encryption in these formats; a header pass over a .tar.gz would decompress all of it for nothing
        p.known = true;
        return p;
    default: break;
    }
    if (!v.open())
        return p;
    switch (d.format) {
    case Format::Zip: p = probeZip(v); break;
    case Format::Rar5: p = probeRar5(v); break;
    case Format::Rar4: p = probeRar4(v); break;
    case Format::SevenZip:
        p = probe7z(v);
        p.sevenZip = SevenZipCheck::prepare(v);
        break;
    default: break;
    }
    // a 7z header this engine parsed itself answers everything; libarchive/7zz only when it could not
    switch (p.sevenZip.state) {
    case SevenZipCheck::Plain:
        p.known = true;
        p.enc = {};
        return p;
    case SevenZipCheck::Headers:
        p.known = true;
        p.enc.headers = p.enc.data = true;
        return p;
    case SevenZipCheck::Data:
        p.known = true;
        p.enc.data = true;
        if (p.sevenZip.canVerify())
            return p;
        break;
    case SevenZipCheck::Unknown: break;
    }
    if (d.format == Format::Rar5 && p.enc.headers)
        return p;
    if (d.format == Format::Zip && p.known)
        return p;
    if (p.enc.headers)
        return p;
    // data encryption and the smallest encrypted entry from a header-only pass
    Probe q = p;
    probeLibarchive(d, q);
    if (!q.known && d.format != Format::Zip && !sz::binary().isEmpty()) {
        // libarchive cannot read it (multi-volume RAR, ARJ, ...): ask 7zz without a password
        bool any = false;
        QString smallest;
        qint64 smallestSize = -1;
        int idx = 0, smallestIdx = -1;
        QString carved;
        if (needsMaterialize(d))
            carved = materialize(d, QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/hx-erabu/carve"), nullptr);
        const QString file = carved.isEmpty() ? openPath(d) : carved;
        const ListOutcome o = sz::list(file, QString(), {}, d.format, [&](Entry &&e) {
            if (e.encrypted) {
                any = true;
                if (!e.isDir && (smallestSize < 0 || (e.size < smallestSize && e.size > 0))) {
                    smallest = e.path;
                    smallestSize = e.size;
                    smallestIdx = idx;
                }
            }
            ++idx;
            return true;
        }, nullptr);
        dropMaterialized(carved);
        if (o.status == Status::NeedPassword) {
            q.known = true;
            q.enc.headers = q.enc.data = true;
        } else if (o.status == Status::Ok) {
            q.known = true;
            q.enc.data = any;
            q.smallestEncrypted = smallest;
            q.smallestIndex = smallestIdx;
        }
    }
    if (q.cheap.kind == CheapCheck::None)
        q.cheap = p.cheap;
    return q;
}

} // namespace detail

std::optional<Encryption> probeEncryption(const Detection &d)
{
    const detail::Probe p = detail::probe(d);
    if (!p.known)
        return std::nullopt;
    return p.enc;
}

} // namespace erabu::archive
