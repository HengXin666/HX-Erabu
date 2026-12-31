// The crypto the in-process password checks need, fast enough that a candidate costs its KDF and nothing else:
// SHA-256 (SHA-NI when the CPU has it), AES-256-CBC decryption (AES-NI when present), the 7z AES key derivation and a
// process-wide cache of derived keys, so a password is derived once per (salt, rounds) however often the list, the
// background sniff and the extract ask about the same archive.
#include "Internal.h"

#include <QHash>
#include <QMutex>

#include <cstring>
#include <list>

#if defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#include <immintrin.h>
#define ERABU_X86 1
#endif

namespace erabu::archive::detail {

namespace {

#ifdef ERABU_X86
// CPU features read with cpuid: clang's __builtin_cpu_supports does not know "sha" (GCC does), which broke the
// clang (fuzz) build.
struct X86Features {
    bool sse2 = false, ssse3 = false, sse41 = false, aes = false, sha = false;
};

const X86Features &x86Features()
{
    static const X86Features f = [] {
        X86Features r;
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (__get_cpuid(1, &a, &b, &c, &d)) {
            r.sse2 = d & (1u << 26);
            r.ssse3 = c & (1u << 9);
            r.sse41 = c & (1u << 19);
            r.aes = c & (1u << 25);
        }
        if (__get_cpuid_max(0, nullptr) >= 7 && __get_cpuid_count(7, 0, &a, &b, &c, &d))
            r.sha = b & (1u << 29);
        return r;
    }();
    return f;
}
#endif

constexpr quint32 K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline quint32 rotr(quint32 x, int n) { return (x >> n) | (x << (32 - n)); }

void sha256Portable(quint32 h[8], const quint8 *p, size_t blocks)
{
    for (; blocks; --blocks, p += 64) {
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
            const quint32 t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
            const quint32 t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
}

#ifdef ERABU_X86
__attribute__((target("sha,sse4.1,ssse3"))) void sha256Ni(quint32 h[8], const quint8 *p, size_t blocks)
{
    const __m128i mask = _mm_set_epi64x(0x0c0d0e0f08090a0bULL, 0x0405060700010203ULL);
    __m128i tmp = _mm_loadu_si128(reinterpret_cast<const __m128i *>(h));
    __m128i state1 = _mm_loadu_si128(reinterpret_cast<const __m128i *>(h + 4));
    tmp = _mm_shuffle_epi32(tmp, 0xB1);            // CDAB
    state1 = _mm_shuffle_epi32(state1, 0x1B);      // EFGH
    __m128i state0 = _mm_alignr_epi8(tmp, state1, 8); // ABEF
    state1 = _mm_blend_epi16(state1, tmp, 0xF0);   // CDGH
    for (; blocks; --blocks, p += 64) {
        const __m128i abef = state0, cdgh = state1;
        __m128i w[16];
#pragma GCC unroll 16
        for (int g = 0; g < 16; ++g) {
            if (g < 4) {
                w[g] = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i *>(p + 16 * g)), mask);
            } else {
                __m128i x = _mm_sha256msg1_epu32(w[g - 4], w[g - 3]);
                x = _mm_add_epi32(x, _mm_alignr_epi8(w[g - 1], w[g - 2], 4));
                w[g] = _mm_sha256msg2_epu32(x, w[g - 1]);
            }
            __m128i msg = _mm_add_epi32(w[g], _mm_loadu_si128(reinterpret_cast<const __m128i *>(K256 + 4 * g)));
            state1 = _mm_sha256rnds2_epu32(state1, state0, msg);
            msg = _mm_shuffle_epi32(msg, 0x0E);
            state0 = _mm_sha256rnds2_epu32(state0, state1, msg);
        }
        state0 = _mm_add_epi32(state0, abef);
        state1 = _mm_add_epi32(state1, cdgh);
    }
    tmp = _mm_shuffle_epi32(state0, 0x1B);         // FEBA
    state1 = _mm_shuffle_epi32(state1, 0xB1);      // DCHG
    state0 = _mm_blend_epi16(tmp, state1, 0xF0);   // DCBA
    state1 = _mm_alignr_epi8(state1, tmp, 8);      // HGFE
    _mm_storeu_si128(reinterpret_cast<__m128i *>(h), state0);
    _mm_storeu_si128(reinterpret_cast<__m128i *>(h + 4), state1);
}
#endif

using BlockFn = void (*)(quint32 *, const quint8 *, size_t);

BlockFn sha256Blocks()
{
    static const BlockFn fn = [] {
#ifdef ERABU_X86
        if (qEnvironmentVariableIsEmpty("HX_ERABU_NO_SHANI") && x86Features().sha && x86Features().sse41
            && x86Features().ssse3)
            return BlockFn(&sha256Ni);
#endif
        return BlockFn(&sha256Portable);
    }();
    return fn;
}

struct Sha256Stream {
    quint32 h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    quint8 pending[64];
    size_t used = 0;
    quint64 total = 0;
    BlockFn blocks = sha256Blocks();

    void update(const quint8 *p, size_t n)
    {
        total += n;
        if (used) {
            const size_t take = std::min(n, 64 - used);
            std::memcpy(pending + used, p, take);
            used += take;
            p += take;
            n -= take;
            if (used < 64)
                return;
            blocks(h, pending, 1);
            used = 0;
        }
        if (n >= 64) {
            blocks(h, p, n / 64);
            p += n / 64 * 64;
            n %= 64;
        }
        std::memcpy(pending, p, n);
        used = n;
    }
    QByteArray final()
    {
        const quint64 bits = total * 8;
        const quint8 one = 0x80, zero = 0;
        update(&one, 1);
        while (used != 56)
            update(&zero, 1);
        quint8 len[8];
        for (int i = 0; i < 8; ++i)
            len[i] = quint8(bits >> (56 - 8 * i));
        update(len, 8);
        QByteArray out(32, Qt::Uninitialized);
        for (int i = 0; i < 8; ++i) {
            out[4 * i] = char(h[i] >> 24);
            out[4 * i + 1] = char(h[i] >> 16);
            out[4 * i + 2] = char(h[i] >> 8);
            out[4 * i + 3] = char(h[i]);
        }
        return out;
    }
};

// ---- AES-256 decryption -------------------------------------------------------------------------------------------

quint8 sbox[256], inv[256];

void buildTables()
{
    static const bool built = [] {
        quint8 p = 1, q = 1;
        do {
            p = quint8(p ^ (p << 1) ^ (p & 0x80 ? 0x1B : 0));
            q ^= quint8(q << 1);
            q ^= quint8(q << 2);
            q ^= quint8(q << 4);
            if (q & 0x80)
                q ^= 0x09;
            const quint8 x = quint8(q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4));
            sbox[p] = quint8(x ^ 0x63);
        } while (p != 1);
        sbox[0] = 0x63;
        for (int i = 0; i < 256; ++i)
            inv[sbox[i]] = quint8(i);
        return true;
    }();
    Q_UNUSED(built);
}

inline quint8 xt(quint8 x) { return quint8((x << 1) ^ (x & 0x80 ? 0x1B : 0)); }
inline quint8 mul(quint8 x, quint8 y)
{
    quint8 r = 0;
    while (y) {
        if (y & 1)
            r ^= x;
        x = xt(x);
        y >>= 1;
    }
    return r;
}

#ifdef ERABU_X86
bool haveAesNi()
{
    static const bool yes = qEnvironmentVariableIsEmpty("HX_ERABU_NO_AESNI") && x86Features().aes && x86Features().sse2;
    return yes;
}

__attribute__((target("aes,sse2"))) void cbcNi(const quint8 rk[15][16], quint8 *data, size_t n, quint8 iv[16])
{
    __m128i k[15];
    k[0] = _mm_loadu_si128(reinterpret_cast<const __m128i *>(rk[14]));
    for (int r = 1; r < 14; ++r)
        k[r] = _mm_aesimc_si128(_mm_loadu_si128(reinterpret_cast<const __m128i *>(rk[14 - r])));
    k[14] = _mm_loadu_si128(reinterpret_cast<const __m128i *>(rk[0]));
    __m128i prev = _mm_loadu_si128(reinterpret_cast<const __m128i *>(iv));
    for (size_t off = 0; off + 16 <= n; off += 16) {
        const __m128i c = _mm_loadu_si128(reinterpret_cast<const __m128i *>(data + off));
        __m128i s = _mm_xor_si128(c, k[0]);
        for (int r = 1; r < 14; ++r)
            s = _mm_aesdec_si128(s, k[r]);
        s = _mm_aesdeclast_si128(s, k[14]);
        _mm_storeu_si128(reinterpret_cast<__m128i *>(data + off), _mm_xor_si128(s, prev));
        prev = c;
    }
    _mm_storeu_si128(reinterpret_cast<__m128i *>(iv), prev);
}
#endif

} // namespace

void sha256Compress(quint32 state[8], const quint8 *blocks, size_t count)
{
    sha256Blocks()(state, blocks, count);
}

QByteArray sha256(const QByteArray &data)
{
    Sha256Stream s;
    s.update(reinterpret_cast<const quint8 *>(data.constData()), size_t(data.size()));
    return s.final();
}

// ---- 7z AES key ---------------------------------------------------------------------------------------------------

namespace {

QByteArray deriveSevenZip(const QByteArray &pw16, const QByteArray &salt, int cycles)
{
    if (cycles == 0x3F) { // no hashing: salt + password, zero padded to 32
        QByteArray k = (salt + pw16).left(32);
        k.append(QByteArray(32 - k.size(), '\0'));
        return k;
    }
    const int recLen = int(salt.size() + pw16.size() + 8);
    const int per = std::max(1, 8192 / recLen);
    QByteArray rec = salt + pw16 + QByteArray(8, '\0');
    QByteArray buf = rec.repeated(per);
    auto *b = reinterpret_cast<quint8 *>(buf.data());
    Sha256Stream s;
    const quint64 total = quint64(1) << cycles;
    for (quint64 q = 0; q < total; q += quint64(per)) {
        const int n = int(std::min<quint64>(quint64(per), total - q));
        for (int j = 0; j < n; ++j) {
            quint8 *c = b + j * recLen + recLen - 8;
            const quint64 v = q + quint64(j);
            for (int i = 0; i < 8; ++i)
                c[i] = quint8(v >> (8 * i));
        }
        s.update(b, size_t(n) * size_t(recLen));
    }
    return s.final();
}

// Derived keys by (kind, salt, rounds, password). Memory only, never written; bounded LRU.
class KdfCache {
public:
    static KdfCache &instance()
    {
        static KdfCache c;
        return c;
    }
    QByteArray get(const QByteArray &key, const std::function<QByteArray()> &compute)
    {
        {
            QMutexLocker lock(&mutex_);
            if (auto it = map_.find(key); it != map_.end()) {
                order_.splice(order_.begin(), order_, it.value());
                ++hits_;
                return it.value()->second;
            }
        }
        QByteArray v = compute();
        QMutexLocker lock(&mutex_);
        ++misses_;
        if (!map_.contains(key)) {
            order_.emplace_front(key, v);
            map_.insert(key, order_.begin());
            while (order_.size() > kMax) {
                map_.remove(order_.back().first);
                order_.pop_back();
            }
        }
        return v;
    }
    KdfStats stats()
    {
        QMutexLocker lock(&mutex_);
        return {hits_, misses_};
    }
    void clear()
    {
        QMutexLocker lock(&mutex_);
        map_.clear();
        order_.clear();
        hits_ = misses_ = 0;
    }

private:
    static constexpr size_t kMax = 1024;
    QMutex mutex_;
    std::list<std::pair<QByteArray, QByteArray>> order_;
    QHash<QByteArray, std::list<std::pair<QByteArray, QByteArray>>::iterator> map_;
    quint64 hits_ = 0, misses_ = 0;
};

QByteArray cacheKey(char kind, const QByteArray &salt, int rounds, const QByteArray &password)
{
    QByteArray k;
    k.reserve(8 + salt.size() + password.size());
    k.append(kind).append(char(salt.size())).append(salt).append(QByteArray::number(rounds)).append('\0').append(password);
    return k;
}

} // namespace

QByteArray sevenZipKey(const QString &password, const QByteArray &salt, int cycles)
{
    QByteArray pw16(password.size() * 2, Qt::Uninitialized);
    for (int i = 0; i < password.size(); ++i) {
        const char16_t c = password.at(i).unicode();
        pw16[2 * i] = char(c & 0xFF);
        pw16[2 * i + 1] = char(c >> 8);
    }
#ifdef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    cycles = std::min(cycles, 8); // fuzz builds only (ERABU_FUZZ): 2^24 rounds per input would leave no time to fuzz
#endif
    return KdfCache::instance().get(cacheKey('7', salt, cycles, pw16), [&] { return deriveSevenZip(pw16, salt, cycles); });
}

QByteArray cachedKdf(char kind, const QByteArray &password, const QByteArray &salt, int rounds,
                     const std::function<QByteArray()> &compute)
{
    return KdfCache::instance().get(cacheKey(kind, salt, rounds, password), compute);
}

KdfStats kdfStats()
{
    return KdfCache::instance().stats();
}

void clearKdfCache()
{
    KdfCache::instance().clear();
}

// ---- AES-256-CBC --------------------------------------------------------------------------------------------------

Aes256Cbc::Aes256Cbc(const QByteArray &key, const QByteArray &iv)
{
    buildTables();
    std::memset(iv_, 0, 16);
    std::memcpy(iv_, iv.constData(), size_t(std::min<qsizetype>(16, iv.size())));
    // key expansion (FIPS-197), 15 round keys
    quint8 w[240];
    std::memcpy(w, key.constData(), 32);
    quint8 rcon = 1;
    for (int i = 32; i < 240; i += 4) {
        quint8 t[4] = {w[i - 4], w[i - 3], w[i - 2], w[i - 1]};
        if (i % 32 == 0) {
            const quint8 x = t[0];
            t[0] = quint8(sbox[t[1]] ^ rcon);
            t[1] = sbox[t[2]];
            t[2] = sbox[t[3]];
            t[3] = sbox[x];
            rcon = xt(rcon);
        } else if (i % 32 == 16) {
            for (quint8 &b : t)
                b = sbox[b];
        }
        for (int j = 0; j < 4; ++j)
            w[i + j] = quint8(w[i - 32 + j] ^ t[j]);
    }
    std::memcpy(rk_, w, sizeof rk_);
}

void Aes256Cbc::decrypt(char *data, qint64 n)
{
    auto *d = reinterpret_cast<quint8 *>(data);
    n -= n % 16;
#ifdef ERABU_X86
    if (haveAesNi()) {
        cbcNi(rk_, d, size_t(n), iv_);
        return;
    }
#endif
    for (qint64 off = 0; off < n; off += 16) {
        quint8 s[16], c[16];
        std::memcpy(c, d + off, 16);
        for (int i = 0; i < 16; ++i)
            s[i] = quint8(c[i] ^ rk_[14][i]);
        for (int r = 13; r >= 0; --r) {
            // InvShiftRows + InvSubBytes
            quint8 t[16];
            for (int col = 0; col < 4; ++col)
                for (int row = 0; row < 4; ++row)
                    t[4 * ((col + row) % 4) + row] = inv[s[4 * col + row]];
            for (int i = 0; i < 16; ++i)
                s[i] = quint8(t[i] ^ rk_[r][i]);
            if (r == 0)
                break;
            for (int col = 0; col < 4; ++col) { // InvMixColumns
                const quint8 a0 = s[4 * col], a1 = s[4 * col + 1], a2 = s[4 * col + 2], a3 = s[4 * col + 3];
                s[4 * col] = quint8(mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9));
                s[4 * col + 1] = quint8(mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13));
                s[4 * col + 2] = quint8(mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11));
                s[4 * col + 3] = quint8(mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14));
            }
        }
        for (int i = 0; i < 16; ++i)
            d[off + i] = quint8(s[i] ^ iv_[i]);
        std::memcpy(iv_, c, 16);
    }
}

} // namespace erabu::archive::detail
