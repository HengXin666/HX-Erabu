// Name decoding (CP932 / GB18030 / BIG5 / UTF-8 via iconv, with a statistical guess) and the small crypto the cheap
// password checks need (PBKDF2-HMAC-SHA1 for zip AES, the RAR5 password check, ZipCrypto's header byte).
#include "Internal.h"

#include <QMessageAuthenticationCode>
#include <QStringDecoder>

#include <iconv.h>

#include <cstring>

namespace erabu::archive {
namespace detail {

namespace {

// iconv conversion; nullopt when the bytes are not valid in `from`
std::optional<QByteArray> convert(const QByteArray &in, const char *from, const char *to)
{
    iconv_t cd = iconv_open(to, from);
    if (cd == iconv_t(-1))
        return std::nullopt;
    QByteArray out(int(in.size() * 4 + 16), Qt::Uninitialized);
    char *src = const_cast<char *>(in.constData());
    size_t srcLeft = size_t(in.size());
    char *dst = out.data();
    size_t dstLeft = size_t(out.size());
    const size_t r = iconv(cd, &src, &srcLeft, &dst, &dstLeft);
    iconv_close(cd);
    if (r == size_t(-1) || srcLeft != 0)
        return std::nullopt;
    out.resize(int(out.size() - qsizetype(dstLeft)));
    return out;
}

bool validUtf8(const QByteArray &b)
{
    QStringDecoder dec(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString s = dec(b);
    return !dec.hasError();
}

// How Chinese/Japanese a decoded name looks for an encoding: the share of non-ASCII characters that fall in that
// encoding's common block (JIS level 1 kanji and kana, GB2312 level 1 hanzi, Big5 frequent characters). Text read in
// the wrong encoding scatters into rare blocks, half-width katakana or private use.
double plausibility(const QString &s, const QByteArray &enc)
{
    double score = 0;
    int n = 0;
    for (const QChar ch : s) {
        const char16_t c = ch.unicode();
        if (c < 0x80)
            continue;
        ++n;
        if (c >= 0xE000 && c <= 0xF8FF) { // private use: a wrong guess
            score -= 1;
            continue;
        }
        const QByteArray back = convert(QString(ch).toUtf8(), "UTF-8", enc.constData()).value_or(QByteArray());
        if (back.size() != 2) {
            if (enc == "CP932" && c >= 0xFF61 && c <= 0xFF9F)
                score -= 0.5; // half-width katakana: what GBK bytes look like in CP932
            continue;
        }
        const quint16 code = quint16(quint8(back[0]) << 8 | quint8(back[1]));
        if (enc == "CP932") {
            if ((c >= 0x3040 && c <= 0x30FF) || (code >= 0x889F && code <= 0x9872))
                score += 1;
            else if (code >= 0x8140 && code <= 0x81FC)
                score += 0.5;
        } else if (enc == "GB18030") {
            if (code >= 0xB0A1 && code <= 0xD7F9)
                score += 1;
            else if (code >= 0xA1A1 && code <= 0xA3FE)
                score += 0.5;
        } else if (enc == "BIG5") {
            if (code >= 0xA440 && code <= 0xC67E)
                score += 1;
            else if (code >= 0xA140 && code <= 0xA3BF)
                score += 0.5;
        }
    }
    return n ? score / n : 0;
}

} // namespace

QString decode(const QByteArray &raw, const QByteArray &encoding)
{
    if (encoding.isEmpty() || encoding == "UTF-8") {
        if (validUtf8(raw))
            return QString::fromUtf8(raw);
        return QString::fromLatin1(raw);
    }
    if (auto out = convert(raw, encoding.constData(), "UTF-8"))
        return QString::fromUtf8(*out);
    // invalid bytes for this encoding: decode what is valid, keep the rest visible
    QString s;
    for (qsizetype i = 0; i < raw.size();) {
        bool done = false;
        for (int len = 1; len <= 4 && i + len <= raw.size(); ++len) {
            if (auto part = convert(raw.mid(i, len), encoding.constData(), "UTF-8")) {
                s += QString::fromUtf8(*part);
                i += len;
                done = true;
                break;
            }
        }
        if (!done) {
            s += QChar(0xFFFD);
            ++i;
        }
    }
    return s;
}

QByteArray guessEncoding(const QList<QByteArray> &rawNames)
{
    QByteArray all;
    for (const QByteArray &n : rawNames) {
        bool ascii = std::all_of(n.cbegin(), n.cend(), [](char c) { return quint8(c) < 0x80; });
        if (ascii)
            continue;
        all += n;
        all += '/';
        if (all.size() > 16 * 1024)
            break;
    }
    if (all.isEmpty() || validUtf8(all))
        return "UTF-8";
    QByteArray best = "CP932";
    double bestScore = -1e9;
    for (const QByteArray enc : {QByteArray("CP932"), QByteArray("GB18030"), QByteArray("BIG5")}) {
        auto conv = convert(all, enc.constData(), "UTF-8");
        if (!conv)
            continue;
        const double s = plausibility(QString::fromUtf8(*conv), enc);
        if (s > bestScore + 1e-9) {
            best = enc;
            bestScore = s;
        }
    }
    return best;
}

QByteArray pbkdf2Sha1(const QByteArray &password, const QByteArray &salt, int iterations, int length)
{
    QByteArray out;
    QMessageAuthenticationCode mac(QCryptographicHash::Sha1, password);
    for (quint32 block = 1; out.size() < length; ++block) {
        mac.reset();
        QByteArray idx(4, 0);
        idx[0] = char(block >> 24);
        idx[1] = char(block >> 16);
        idx[2] = char(block >> 8);
        idx[3] = char(block);
        mac.addData(salt);
        mac.addData(idx);
        QByteArray u = mac.result();
        QByteArray t = u;
        for (int i = 1; i < iterations; ++i) {
            mac.reset();
            mac.addData(u);
            u = mac.result();
            for (int k = 0; k < t.size(); ++k)
                t[k] = char(t[k] ^ u[k]);
        }
        out += t;
    }
    return out.left(length);
}

namespace {

// SHA-256 with the HMAC inner/outer states computed once per password: each PBKDF2 round is then two compressions
// of one block, with no allocation. The RAR5 check runs 2^15+32 rounds per password, so this is the whole cost.
struct Sha256 {
    quint32 h[8];
    static constexpr quint32 k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
        0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
        0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    Sha256() { reset(); }
    void reset()
    {
        static constexpr quint32 init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
        std::memcpy(h, init, sizeof h);
    }
    static quint32 rotr(quint32 x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const quint8 *p)
    {
        quint32 w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = quint32(p[4 * i]) << 24 | quint32(p[4 * i + 1]) << 16 | quint32(p[4 * i + 2]) << 8 | p[4 * i + 3];
        for (int i = 16; i < 64; ++i) {
            const quint32 s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const quint32 s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        quint32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const quint32 t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const quint32 t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    // the digest of (state after `prefixBlocks` blocks) + a 32-byte message, as one padded block
    static void finish32(const Sha256 &state, const quint8 msg[32], quint64 prefixBytes, quint8 out[32])
    {
        Sha256 s = state;
        quint8 blk[64] = {};
        std::memcpy(blk, msg, 32);
        blk[32] = 0x80;
        const quint64 bits = (prefixBytes + 32) * 8;
        for (int i = 0; i < 8; ++i)
            blk[63 - i] = quint8(bits >> (8 * i));
        s.block(blk);
        for (int i = 0; i < 8; ++i) {
            out[4 * i] = quint8(s.h[i] >> 24); out[4 * i + 1] = quint8(s.h[i] >> 16);
            out[4 * i + 2] = quint8(s.h[i] >> 8); out[4 * i + 3] = quint8(s.h[i]);
        }
    }
};

} // namespace

QByteArray rar5PasswordCheck(const QByteArray &password, const QByteArray &salt, int lg2Count)
{
    // PBKDF2-HMAC-SHA256 block 1; the value after count+32 rounds, XOR-folded to 8 bytes, is the check
    QByteArray key = password;
    if (key.size() > 64)
        key = QCryptographicHash::hash(key, QCryptographicHash::Sha256);
    quint8 ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) {
        const quint8 kb = i < key.size() ? quint8(key[i]) : 0;
        ipad[i] = kb ^ 0x36;
        opad[i] = kb ^ 0x5c;
    }
    Sha256 inner, outer;
    inner.block(ipad);
    outer.block(opad);
    // U1 = HMAC(salt || INT(1)) with the generic code; then the fast path for 32-byte messages
    QMessageAuthenticationCode mac(QCryptographicHash::Sha256, password);
    mac.addData(salt);
    mac.addData(QByteArray("\x00\x00\x00\x01", 4));
    const QByteArray u1 = mac.result();
    quint8 u[32], f[32], tmp[32];
    std::memcpy(u, u1.constData(), 32);
    std::memcpy(f, u, 32);
    const qint64 rounds = (qint64(1) << lg2Count) + 32;
    for (qint64 i = 1; i < rounds; ++i) {
        Sha256::finish32(inner, u, 64, tmp);
        Sha256::finish32(outer, tmp, 64, u);
        for (int k = 0; k < 32; ++k)
            f[k] ^= u[k];
    }
    QByteArray check(8, 0);
    for (int i = 0; i < 32; ++i)
        check[i % 8] = char(check[i % 8] ^ f[i]);
    return check;
}

namespace {

struct ZipKeys {
    quint32 k0 = 0x12345678, k1 = 0x23456789, k2 = 0x34567890;
    void update(quint8 c)
    {
        k0 = ~crc32(reinterpret_cast<const char *>(&c), 1, ~k0);
        k1 = (k1 + (k0 & 0xFF)) * 134775813u + 1;
        const quint8 hi = quint8(k1 >> 24);
        k2 = ~crc32(reinterpret_cast<const char *>(&hi), 1, ~k2);
    }
    quint8 stream() const
    {
        const quint16 t = quint16(k2 | 2);
        return quint8((t * (t ^ 1)) >> 8);
    }
};

} // namespace

bool CheapCheck::pass(const QString &password) const
{
    const QByteArray pw = password.toUtf8();
    switch (kind) {
    case None: return true;
    case ZipCrypto: {
        ZipKeys k;
        for (char c : pw)
            k.update(quint8(c));
        quint8 last = 0;
        for (int i = 0; i < 12 && i < header.size(); ++i) {
            const quint8 p = quint8(header[i]) ^ k.stream();
            k.update(p);
            last = p;
        }
        return last == checkByte;
    }
    case ZipAes: {
        const int keyLen = 8 + 8 * strength; // 16, 24, 32
        const QByteArray dk = pbkdf2Sha1(pw, salt, 1000, 2 * keyLen + 2);
        return dk.right(2) == verifier;
    }
    case Rar5: return rar5PasswordCheck(pw, salt, lg2Count) == verifier;
    }
    return true;
}

} // namespace detail
} // namespace erabu::archive
