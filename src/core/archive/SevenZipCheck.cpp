// In-process password check for 7z: the archive's own headers say which folder is AES-encrypted and what the CRC of
// its first file (or, with header encryption, of the header itself) is. A candidate costs its key derivation (cached
// by salt and rounds), one decrypted block for a cheap LZMA/LZMA2 sanity check, and then only the bytes up to the
// smallest file the CRC covers: no 7zz process, and no decoding of a whole solid block.
#include "Internal.h"

#include <lzma.h>

#include <cstring>

namespace erabu::archive::detail {

namespace {

quint32 le32(const char *p) { return quint32(quint8(p[0])) | quint32(quint8(p[1])) << 8 | quint32(quint8(p[2])) << 16 | quint32(quint8(p[3])) << 24; }
quint64 le64(const char *p) { return quint64(le32(p)) | quint64(le32(p + 4)) << 32; }

const QByteArray kAes("\x06\xF1\x07\x01", 4);

class Reader {
public:
    explicit Reader(const QByteArray &b) : b_(b) {}
    bool ok() const { return ok_; }
    bool atEnd() const { return pos_ >= b_.size(); }
    quint8 byte()
    {
        if (pos_ >= b_.size()) {
            ok_ = false;
            return 0;
        }
        return quint8(b_[pos_++]);
    }
    QByteArray bytes(quint64 n)
    {
        if (n > quint64(b_.size() - pos_)) {
            ok_ = false;
            pos_ = b_.size();
            return {};
        }
        const QByteArray out = b_.mid(pos_, qsizetype(n));
        pos_ += qsizetype(n);
        return out;
    }
    quint64 number()
    {
        const quint8 first = byte();
        quint8 mask = 0x80;
        quint64 value = 0;
        for (int i = 0; i < 8; ++i) {
            if (!(first & mask))
                return value | (quint64(first & (mask - 1)) << (8 * i));
            value |= quint64(byte()) << (8 * i);
            mask >>= 1;
        }
        return value;
    }
    quint32 u32()
    {
        const QByteArray b = bytes(4);
        return b.size() == 4 ? le32(b.constData()) : 0;
    }
    QList<bool> bits(quint64 n)
    {
        QList<bool> out;
        quint8 cur = 0;
        for (quint64 i = 0; i < n && ok_; ++i) {
            if (i % 8 == 0)
                cur = byte();
            out.append(cur & (0x80 >> (i % 8)));
        }
        return out;
    }
    QList<std::optional<quint32>> digests(quint64 n)
    {
        QList<std::optional<quint32>> out;
        if (n > 1u << 24) {
            ok_ = false;
            return out;
        }
        const bool all = byte() != 0;
        const QList<bool> def = all ? QList<bool>(qsizetype(n), true) : bits(n);
        for (quint64 i = 0; i < n && ok_; ++i)
            out.append(def.value(qsizetype(i)) ? std::optional<quint32>(u32()) : std::nullopt);
        return out;
    }

private:
    const QByteArray &b_;
    qsizetype pos_ = 0;
    bool ok_ = true;
};

struct Coder {
    QByteArray id;
    QByteArray props;
    quint64 in = 1, out = 1;
};

struct Folder {
    QList<Coder> coders;
    QList<QPair<quint64, quint64>> bind; // (in index, out index)
    QList<quint64> packed;               // in indices fed by pack streams
    QList<quint64> unpackSizes;          // per out stream
    std::optional<quint32> crc;
    int firstPack = 0;
    quint64 streams = 1; // files in it (SubStreamsInfo's count; 1 without one)
    QList<quint64> subSizes;
    QList<std::optional<quint32>> subCrcs;

    // the out stream nobody consumes: the folder's output
    int mainOut() const
    {
        quint64 total = 0;
        for (const Coder &c : coders)
            total += c.out;
        for (quint64 o = 0; o < total; ++o)
            if (std::none_of(bind.cbegin(), bind.cend(), [&](const auto &b) { return b.second == o; }))
                return int(o);
        return -1;
    }
    quint64 unpackSize() const
    {
        const int m = mainOut();
        return m >= 0 && m < unpackSizes.size() ? unpackSizes[m] : 0;
    }
    // coders from the pack stream to the output, when every coder is 1-in 1-out (no BCJ2); empty otherwise
    QList<Coder> chain() const
    {
        for (const Coder &c : coders)
            if (c.in != 1 || c.out != 1)
                return {};
        if (packed.size() != 1)
            return {};
        QList<Coder> out;
        int c = mainOut();
        for (int guard = 0; c >= 0 && c < coders.size() && guard < 32; ++guard) {
            out.prepend(coders[c]);
            const auto it = std::find_if(bind.cbegin(), bind.cend(), [&](const auto &b) { return b.first == quint64(c); });
            if (it == bind.cend())
                return quint64(c) == packed.constFirst() ? out : QList<Coder>();
            c = int(it->second);
        }
        return {};
    }
};

struct Streams {
    quint64 packPos = 0;
    QList<quint64> packSizes;
    QList<Folder> folders;
};

bool parseFolder(Reader &r, Folder &f)
{
    const quint64 n = r.number();
    if (n == 0 || n > 32)
        return false;
    quint64 totalIn = 0, totalOut = 0;
    for (quint64 i = 0; i < n && r.ok(); ++i) {
        const quint8 flag = r.byte();
        if (flag & 0x80)
            return false; // alternative methods: never written by 7-Zip
        Coder c;
        c.id = r.bytes(flag & 0x0F);
        if (flag & 0x10) {
            c.in = r.number();
            c.out = r.number();
            if (c.in > 32 || c.out > 32)
                return false;
        }
        if (flag & 0x20)
            c.props = r.bytes(r.number());
        totalIn += c.in;
        totalOut += c.out;
        f.coders.append(c);
    }
    if (totalOut == 0)
        return false;
    for (quint64 i = 0; i + 1 < totalOut && r.ok(); ++i) {
        const quint64 in = r.number(), out = r.number();
        f.bind.append({in, out});
    }
    const quint64 nPacked = totalIn - (totalOut - 1);
    if (nPacked == 1) {
        for (quint64 i = 0; i < totalIn; ++i)
            if (std::none_of(f.bind.cbegin(), f.bind.cend(), [&](const auto &b) { return b.first == i; })) {
                f.packed.append(i);
                break;
            }
    } else {
        for (quint64 i = 0; i < nPacked && r.ok(); ++i)
            f.packed.append(r.number());
    }
    return r.ok();
}

bool parseStreams(Reader &r, Streams &s)
{
    for (int guard = 0; guard < 16 && r.ok(); ++guard) {
        const quint8 id = r.byte();
        if (id == 0x00)
            return true;
        if (id == 0x06) { // PackInfo
            s.packPos = r.number();
            const quint64 n = r.number();
            if (n > 1u << 24)
                return false;
            for (quint8 t = r.byte(); t != 0x00 && r.ok(); t = r.byte()) {
                if (t == 0x09)
                    for (quint64 i = 0; i < n; ++i)
                        s.packSizes.append(r.number());
                else if (t == 0x0A)
                    r.digests(n);
                else
                    return false;
            }
        } else if (id == 0x07) { // UnpackInfo
            if (r.byte() != 0x0B)
                return false;
            const quint64 n = r.number();
            if (n > 1u << 22 || r.byte() != 0) // external folders: never written
                return false;
            int pack = 0;
            for (quint64 i = 0; i < n && r.ok(); ++i) {
                Folder f;
                if (!parseFolder(r, f))
                    return false;
                f.firstPack = pack;
                pack += int(f.packed.size());
                s.folders.append(f);
            }
            if (r.byte() != 0x0C)
                return false;
            for (Folder &f : s.folders) {
                quint64 outs = 0;
                for (const Coder &c : f.coders)
                    outs += c.out;
                for (quint64 o = 0; o < outs; ++o)
                    f.unpackSizes.append(r.number());
            }
            for (quint8 t = r.byte(); t != 0x00 && r.ok(); t = r.byte()) {
                if (t != 0x0A)
                    return false;
                const auto d = r.digests(quint64(s.folders.size()));
                for (int i = 0; i < d.size(); ++i)
                    s.folders[i].crc = d[i];
            }
        } else if (id == 0x08) { // SubStreamsInfo
            QList<quint64> counts(s.folders.size(), 1);
            quint8 t = r.byte();
            if (t == 0x0D) {
                for (quint64 &c : counts)
                    c = r.number();
                t = r.byte();
            }
            for (int i = 0; i < s.folders.size(); ++i) {
                Folder &f = s.folders[i];
                if (counts[i] > 1u << 22)
                    return false;
                f.streams = counts[i];
                quint64 sum = 0;
                if (t == 0x09)
                    for (quint64 k = 1; k < counts[i]; ++k) {
                        f.subSizes.append(r.number());
                        sum += f.subSizes.constLast();
                    }
                if (counts[i] > 0)
                    f.subSizes.append(f.unpackSize() - std::min(sum, f.unpackSize()));
            }
            if (t == 0x09)
                t = r.byte();
            for (Folder &f : s.folders)
                f.subCrcs = QList<std::optional<quint32>>(f.subSizes.size());
            if (t == 0x0A) {
                quint64 n = 0;
                for (const Folder &f : s.folders)
                    if (!(f.subSizes.size() == 1 && f.crc))
                        n += quint64(f.subSizes.size());
                const auto d = r.digests(n);
                int k = 0;
                for (Folder &f : s.folders) {
                    if (f.subSizes.size() == 1 && f.crc) {
                        f.subCrcs[0] = f.crc;
                        continue;
                    }
                    for (auto &c : f.subCrcs)
                        c = d.value(k++);
                }
                t = r.byte();
            } else {
                for (Folder &f : s.folders)
                    if (f.subSizes.size() == 1)
                        f.subCrcs[0] = f.crc;
            }
            if (t != 0x00)
                return false;
        } else {
            return false;
        }
    }
    return false;
}

struct Aes {
    int cycles = 0;
    QByteArray salt, iv;
};

std::optional<Aes> aesProps(const QByteArray &p)
{
    Aes a;
    if (p.isEmpty())
        return std::nullopt;
    const quint8 b0 = quint8(p[0]);
    a.cycles = b0 & 0x3F;
    if (a.cycles > 24 && a.cycles != 0x3F)
        return std::nullopt; // 7-Zip refuses more than 2^24 rounds too
    if ((b0 & 0xC0) == 0)
        return a;
    if (p.size() < 2)
        return std::nullopt;
    const quint8 b1 = quint8(p[1]);
    const int saltSize = ((b0 >> 7) & 1) + (b1 >> 4);
    const int ivSize = ((b0 >> 6) & 1) + (b1 & 0x0F);
    if (p.size() < 2 + saltSize + ivSize)
        return std::nullopt;
    a.salt = p.mid(2, saltSize);
    a.iv = p.mid(2 + saltSize, ivSize);
    return a;
}

// FilesInfo: the names (kName, UTF-16LE) and which files have no stream (kEmptyStream), enough to name the file a
// stream belongs to. Best effort: false leaves the outputs unusable (the caller then names nothing)
bool parseFiles(Reader &r, QStringList &names, QList<bool> &emptyStream)
{
    const quint64 n = r.number();
    if (!r.ok() || n > 1u << 24)
        return false;
    for (int guard = 0; guard < 64 && r.ok(); ++guard) {
        const quint64 type = r.number();
        if (type == 0)
            return r.ok() && quint64(names.size()) == n;
        const QByteArray data = r.bytes(r.number());
        if (!r.ok())
            return false;
        if (type == 0x0E) {
            Reader b(data);
            emptyStream = b.bits(n);
            if (!b.ok())
                return false;
        } else if (type == 0x11) {
            if (data.isEmpty() || data[0] != 0) // names stored elsewhere: never written
                return false;
            names.clear();
            QString cur;
            for (qsizetype i = 1; i + 1 < data.size(); i += 2) {
                const char16_t c = char16_t(quint8(data[i]) | quint8(data[i + 1]) << 8);
                if (c == 0) {
                    names.append(cur);
                    cur.clear();
                } else {
                    cur.append(QChar(c));
                }
            }
        }
    }
    return false;
}

// 7z coder ids liblzma decodes as raw filters
std::optional<lzma_vli> lzmaFilter(const QByteArray &id)
{
    static const QList<QPair<QByteArray, lzma_vli>> map = {
        {QByteArray("\x03\x01\x01", 3), LZMA_FILTER_LZMA1},
        {QByteArray("\x21", 1), LZMA_FILTER_LZMA2},
        {QByteArray("\x03", 1), LZMA_FILTER_DELTA},
        {QByteArray("\x03\x03\x01\x03", 4), LZMA_FILTER_X86},
        {QByteArray("\x03\x03\x02\x05", 4), LZMA_FILTER_POWERPC},
        {QByteArray("\x03\x03\x04\x01", 4), LZMA_FILTER_IA64},
        {QByteArray("\x03\x03\x05\x01", 4), LZMA_FILTER_ARM},
        {QByteArray("\x03\x03\x07\x01", 4), LZMA_FILTER_ARMTHUMB},
        {QByteArray("\x03\x03\x08\x05", 4), LZMA_FILTER_SPARC},
#ifdef LZMA_FILTER_ARM64
        {QByteArray("\x0A", 1), LZMA_FILTER_ARM64},
#endif
#ifdef LZMA_FILTER_RISCV
        {QByteArray("\x0B", 1), LZMA_FILTER_RISCV},
#endif
    };
    for (const auto &[k, v] : map)
        if (k == id)
            return v;
    return std::nullopt;
}

bool isCopy(const QByteArray &id) { return id.size() == 1 && id[0] == 0; }

// The decoders after the AES coder, as a liblzma raw chain (encoder order: filters first, LZMA last), or a copy
struct Decoder {
    bool copy = false;
    QList<lzma_filter> filters; // options owned (malloc'd by liblzma)
    lzma_stream strm = LZMA_STREAM_INIT;
    bool started = false;

    ~Decoder()
    {
        if (started)
            lzma_end(&strm);
        for (lzma_filter &f : filters)
            free(f.options);
    }
    bool setup(const QList<Coder> &afterAes)
    {
        if (afterAes.isEmpty())
            return copy = true;
        if (afterAes.size() == 1 && isCopy(afterAes[0].id))
            return copy = true;
        // packed→output order is [LZMA, BCJ, ...]; liblzma wants encoder order [..., BCJ, LZMA] = reversed
        for (qsizetype i = afterAes.size() - 1; i >= 0; --i) {
            const Coder &c = afterAes[i];
            if (isCopy(c.id))
                continue;
            const auto id = lzmaFilter(c.id);
            if (!id)
                return false;
            lzma_filter f{*id, nullptr};
            if (lzma_properties_decode(&f, nullptr, reinterpret_cast<const uint8_t *>(c.props.constData()), size_t(c.props.size())) != LZMA_OK)
                return false;
            filters.append(f);
        }
        if (filters.isEmpty())
            return copy = true;
        const lzma_vli last = filters.constLast().id;
        if (last != LZMA_FILTER_LZMA1 && last != LZMA_FILTER_LZMA2)
            return false;
        return true;
    }
    bool start()
    {
        if (copy)
            return true;
        QList<lzma_filter> chain = filters;
        chain.append({LZMA_VLI_UNKNOWN, nullptr});
        started = lzma_raw_decoder(&strm, chain.constData()) == LZMA_OK;
        return started;
    }
};

// What the first decrypted block of a correct password looks like for the first decoder: LZMA's range coder always
// starts with a 0 byte; LZMA2's first chunk resets the dictionary (0x01 stored, 0xE0+ LZMA with valid props and the
// range coder's 0). Survivors (1/256 and fewer for wrong passwords) get the full CRC check.
bool plausibleStart(const Coder &first, const quint8 *b)
{
    if (first.id == QByteArray("\x03\x01\x01", 3))
        return b[0] == 0;
    if (first.id == QByteArray("\x21", 1)) {
        if (b[0] == 0x00 || b[0] == 0x01)
            return true;
        if (b[0] < 0xE0)
            return false;
        const int props = b[5];
        if (props >= 9 * 5 * 5)
            return false;
        const int lc = props % 9, lp = (props / 9) % 5;
        return lc + lp <= 4 && b[6] == 0;
    }
    return true;
}

} // namespace

struct SevenZipCheck::Plan {
    Aes aes;
    QList<Coder> afterAes;
    qint64 packOffset = 0;
    qint64 packSize = 0;
    quint64 targetOffset = 0;
    quint64 targetSize = 0;
    std::optional<quint32> crc;
    bool header = false; // the target is the archive header (no CRC: its first byte must be kHeader)
    quint64 stream = 0;  // the target file's stream index over the whole archive (data encryption)
    QString name;        // its path in the archive, when the file list names it
};

namespace {

// decode `need` bytes of a folder's output through its chain (AES with `key` when the chain has it); `sink` gets each
// output piece. 0 ok, 1 wrong password (decoder error or implausible first block), 2 read/setup error, 3 cancelled
int runFolder(View &v, qint64 packOffset, qint64 packSize, const QList<Coder> &afterAes, const QByteArray *key,
              const QByteArray &iv, quint64 need, const std::function<void(const char *, qint64)> &sink, Control *control)
{
    Decoder dec;
    if (!dec.setup(afterAes) || !dec.start())
        return 2;
    std::optional<Aes256Cbc> aes;
    if (key)
        aes.emplace(*key, iv);
    QByteArray in(64 * 1024, Qt::Uninitialized), out(256 * 1024, Qt::Uninitialized);
    qint64 pos = 0;
    quint64 produced = 0;
    bool first = true;
    while (produced < need) {
        if (control && control->isCancelled())
            return 3;
        const qint64 n = std::min<qint64>(in.size(), packSize - pos);
        if (n <= 0)
            break;
        if (v.read(packOffset + pos, in.data(), n) != n)
            return 2;
        pos += n;
        if (aes)
            aes->decrypt(in.data(), n);
        if (first && key && n >= 16 && !afterAes.isEmpty() && !plausibleStart(afterAes.constFirst(), reinterpret_cast<const quint8 *>(in.constData())))
            return 1;
        first = false;
        if (dec.copy) {
            const qint64 take = qint64(std::min<quint64>(quint64(n), need - produced));
            sink(in.constData(), take);
            produced += quint64(take);
            continue;
        }
        dec.strm.next_in = reinterpret_cast<const uint8_t *>(in.constData());
        dec.strm.avail_in = size_t(n);
        const lzma_action action = pos >= packSize ? LZMA_FINISH : LZMA_RUN;
        while (produced < need) {
            dec.strm.next_out = reinterpret_cast<uint8_t *>(out.data());
            dec.strm.avail_out = size_t(out.size());
            const lzma_ret rc = lzma_code(&dec.strm, action);
            const qint64 got = out.size() - qint64(dec.strm.avail_out);
            const qint64 take = qint64(std::min<quint64>(quint64(got), need - produced));
            if (take > 0)
                sink(out.constData(), take);
            produced += quint64(take);
            if (produced >= need || rc == LZMA_STREAM_END)
                break;
            if (rc != LZMA_OK && rc != LZMA_BUF_ERROR)
                return key ? 1 : 2;
            if (dec.strm.avail_in == 0 && got == 0)
                break;
            if (rc == LZMA_BUF_ERROR)
                break;
        }
        if (dec.strm.avail_in == 0 && pos >= packSize)
            break;
    }
    return produced >= need ? 0 : (key ? 1 : 2);
}

std::optional<QByteArray> decodeWhole(View &v, const Streams &s, int fi)
{
    const Folder &f = s.folders[fi];
    const QList<Coder> chain = f.chain();
    if (chain.isEmpty() || f.firstPack >= s.packSizes.size() || f.unpackSize() > 256ull * 1024 * 1024)
        return std::nullopt;
    qint64 off = 32 + qint64(s.packPos);
    for (int i = 0; i < f.firstPack; ++i)
        off += qint64(s.packSizes[i]);
    QByteArray out;
    out.reserve(qsizetype(f.unpackSize()));
    const int rc = runFolder(v, off, qint64(s.packSizes[f.firstPack]), chain, nullptr, {}, f.unpackSize(),
                             [&](const char *p, qint64 n) { out.append(p, n); }, nullptr);
    if (rc != 0)
        return std::nullopt;
    if (f.crc && lzma_crc32(reinterpret_cast<const uint8_t *>(out.constData()), size_t(out.size()), 0) != *f.crc)
        return std::nullopt;
    return out;
}

std::unique_ptr<SevenZipCheck::Plan> planFor(const Streams &s, const Folder &f, quint64 offset, quint64 size, std::optional<quint32> crc)
{
    const QList<Coder> chain = f.chain();
    if (chain.isEmpty() || chain.constFirst().id != kAes || f.firstPack >= s.packSizes.size())
        return nullptr;
    const auto aes = aesProps(chain.constFirst().props);
    if (!aes)
        return nullptr;
    auto p = std::make_unique<SevenZipCheck::Plan>();
    p->aes = *aes;
    p->afterAes = chain.mid(1);
    Decoder probe;
    if (!probe.setup(p->afterAes))
        return nullptr;
    p->packOffset = 32 + qint64(s.packPos);
    for (int i = 0; i < f.firstPack; ++i)
        p->packOffset += qint64(s.packSizes[i]);
    p->packSize = qint64(s.packSizes[f.firstPack]);
    p->targetOffset = offset;
    p->targetSize = size;
    p->crc = crc;
    return p;
}

bool hasAes(const Folder &f)
{
    return std::any_of(f.coders.cbegin(), f.coders.cend(), [](const Coder &c) { return c.id == kAes; });
}

} // namespace

SevenZipCheck SevenZipCheck::prepare(View &v)
{
    SevenZipCheck out;
    const QByteArray sh = v.readAt(0, 32);
    if (sh.size() < 32 || !sh.startsWith(QByteArray("7z\xBC\xAF\x27\x1C", 6)))
        return out;
    const qint64 nextOff = qint64(le64(sh.constData() + 12)), nextSize = qint64(le64(sh.constData() + 20));
    if (nextSize <= 0 || nextSize > 64 * 1024 * 1024 || nextOff < 0)
        return out;
    QByteArray header = v.readAt(32 + nextOff, nextSize);
    if (header.size() != nextSize || lzma_crc32(reinterpret_cast<const uint8_t *>(header.constData()), size_t(nextSize), 0) != le32(sh.constData() + 28))
        return out;
    // an encoded header: AES in it = header encryption (the check target); else decode it (LZMA) and go on
    for (int depth = 0; depth < 4 && !header.isEmpty() && quint8(header[0]) == 0x17; ++depth) {
        Reader r(header);
        r.byte();
        Streams s;
        if (!parseStreams(r, s) || s.folders.isEmpty())
            return out;
        const Folder &f = s.folders.constFirst();
        if (hasAes(f)) {
            out.state = Headers;
            auto p = planFor(s, f, 0, f.unpackSize(), f.crc);
            if (p)
                p->header = true;
            out.plan_ = std::move(p);
            return out;
        }
        const auto plain = decodeWhole(v, s, 0);
        if (!plain)
            return out;
        header = *plain;
    }
    if (header.isEmpty() || quint8(header[0]) != 0x01)
        return out;
    Reader r(header);
    r.byte();
    Streams main;
    quint8 id = r.byte();
    for (; r.ok() && id != 0x00 && id != 0x05; id = r.byte()) {
        if (id == 0x02) { // archive properties
            for (quint8 t = r.byte(); t != 0 && r.ok(); t = r.byte())
                r.bytes(r.number());
        } else if (id == 0x03) {
            Streams extra;
            if (!parseStreams(r, extra))
                return out;
        } else if (id == 0x04) {
            if (!parseStreams(r, main))
                return out;
        } else {
            return out;
        }
    }
    if (!r.ok())
        return out;
    out.state = Plain;
    // the encrypted folder whose first non-empty file with a CRC ends earliest: the least to decode
    quint64 best = ~0ull;
    std::unique_ptr<Plan> plan;
    quint64 base = 0; // stream index of the folder's first file
    for (const Folder &f : std::as_const(main.folders)) {
        const quint64 first = base;
        base += f.streams;
        if (!hasAes(f))
            continue;
        out.state = Data;
        quint64 off = 0;
        for (int k = 0; k < f.subSizes.size(); ++k) {
            const quint64 size = f.subSizes[k];
            if (size > 0 && f.subCrcs.value(k)) {
                if (off + size < best)
                    if (auto p = planFor(main, f, off, size, f.subCrcs[k])) {
                        best = off + size;
                        p->stream = first + quint64(k);
                        plan = std::move(p);
                    }
                break;
            }
            off += size;
        }
        if (f.subSizes.isEmpty() && f.streams == 1 && f.crc && f.unpackSize() < best)
            if (auto p = planFor(main, f, 0, f.unpackSize(), f.crc)) {
                best = f.unpackSize();
                p->stream = first;
                plan = std::move(p);
            }
    }
    // name the target, so a big one can be tested by 7zz instead (Sniff.cpp); only when the file list adds up
    QStringList names;
    QList<bool> emptyStream;
    if (plan && r.ok() && id == 0x05 && parseFiles(r, names, emptyStream)) {
        quint64 stream = 0;
        QString name;
        for (qsizetype i = 0; i < names.size(); ++i) {
            if (emptyStream.value(i))
                continue;
            if (stream == plan->stream)
                name = names[i];
            ++stream;
        }
        if (stream == base)
            plan->name = name;
    }
    out.plan_ = std::move(plan);
    return out;
}

quint64 SevenZipCheck::decodeBytes() const
{
    return plan_ ? plan_->targetOffset + plan_->targetSize : 0;
}

QString SevenZipCheck::targetName() const
{
    return plan_ ? plan_->name : QString();
}

bool SevenZipCheck::targetIsHeader() const
{
    return plan_ && plan_->header;
}

int SevenZipCheck::verify(View &v, const QString &password, Control *control, quint64 limit) const
{
    if (!plan_)
        return 2;
    const Plan &p = *plan_;
    const QByteArray key = sevenZipKey(password, p.aes.salt, p.aes.cycles);
    const bool decodes = std::any_of(p.afterAes.cbegin(), p.afterAes.cend(), [](const Coder &c) { return !isCopy(c.id); });
    if (decodes && p.targetOffset + p.targetSize > limit) {
        // only the cheap part: the first decrypted block must look like the decoder's start
        const int rc = runFolder(v, p.packOffset, p.packSize, p.afterAes, &key, p.aes.iv, 1, [](const char *, qint64) {}, control);
        return rc == 0 ? 3 : rc == 3 ? 2 : rc;
    }
    quint64 seen = 0;
    quint32 crc = 0;
    int firstByte = -1;
    const quint64 end = p.targetOffset + p.targetSize;
    const int rc = runFolder(v, p.packOffset, p.packSize, p.afterAes, &key, p.aes.iv, end, [&](const char *data, qint64 n) {
        if (firstByte < 0 && n > 0)
            firstByte = quint8(data[0]);
        const quint64 from = seen, to = seen + quint64(n);
        seen = to;
        const quint64 a = std::max(from, p.targetOffset), b = std::min(to, end);
        if (a < b)
            crc = lzma_crc32(reinterpret_cast<const uint8_t *>(data + (a - from)), size_t(b - a), crc);
    }, control);
    if (rc == 3)
        return 2;
    if (rc != 0)
        return rc;
    if (p.crc)
        return crc == *p.crc ? 0 : 1;
    return p.header && firstByte != 0x01 ? 1 : 0;
}

} // namespace erabu::archive::detail
