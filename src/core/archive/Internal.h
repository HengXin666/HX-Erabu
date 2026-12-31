// Shared pieces of the archive engine: the payload view, name decoding, crypto helpers, the two backends
#pragma once

#include "ArchiveEngine.h"

#include <QFile>
#include <QHash>
#include <QProcess>
#include <QTemporaryDir>

#include <vector>

struct archive; // libarchive

namespace erabu::archive::detail {

// ---- bytes ------------------------------------------------------------------------------------------------------

// Random access over a Detection's payload: the file range de-obfuscated with its head and patches overlaid, or the
// concatenation of a numbered split (name.zip.001, .002, ...), each part with its own payload. Not thread safe; each
// reader opens its own.
class View {
public:
    explicit View(const Detection &d);
    View(const QString &path, const Payload &payload); // one file
    bool open();
    qint64 size() const { return size_; }
    qint64 read(qint64 pos, char *buf, qint64 n);
    QByteArray readAt(qint64 pos, qint64 n);

private:
    struct Part {
        QString path;
        Payload payload;
        qint64 length = 0; // in the view
        std::unique_ptr<QFile> file;
    };
    qint64 readPart(Part &p, qint64 within, char *buf, qint64 n);
    void addPart(const QString &path, const Payload &payload);
    std::vector<Part> parts_;
    qint64 size_ = 0;
};

// The file 7zz and the volume logic open first: the .zip of a .z01 split, else the first volume
QString openPath(const Detection &d);
// Does 7zz have to see other files than d.volumes.volumes? (a disguised payload, volumes under foreign names)
bool needsMaterialize(const Detection &d);
// Files 7zz can open under their own names in dir (same filesystem as the destination when possible): one file for
// a single archive or a numbered split (concatenated), a folder of links/copies named name.partN.rar / name.z01 ...
// for RAR and zip volume sets. Returns the path to open; empty on failure. Remove it with dropMaterialized().
QString materialize(const Detection &d, const QString &dir, Control *control);
void dropMaterialized(const QString &path);

// detect() with the region scan of Quick bounded to `regionBudget` bytes per region (the folder marker)
Detection detectImpl(const QString &path, const DetectOptions &options, qint64 regionBudget);

quint32 crc32(const char *data, qint64 n, quint32 crc = 0);
QByteArray pbkdf2Sha1(const QByteArray &password, const QByteArray &salt, int iterations, int length);
// RAR5: the 8-byte password check value for lg2 count (KDF: PBKDF2-HMAC-SHA256, check from count+32 rounds)
QByteArray rar5PasswordCheck(const QByteArray &password, const QByteArray &salt, int lg2Count);

// ---- crypto (Crypto.cpp): SHA-NI / AES-NI when the CPU has them --------------------------------------------------

QByteArray sha256(const QByteArray &data);
void sha256Compress(quint32 state[8], const quint8 *blocks, size_t count); // count 64-byte blocks
// 7z AES-256 key: SHA-256 over 2^cycles rounds of (salt, UTF-16LE password, round counter); from the KDF cache
QByteArray sevenZipKey(const QString &password, const QByteArray &salt, int cycles);
// Every other derived key or check value goes through the same cache, keyed by (kind, salt, rounds, password).
// Memory only, never written anywhere; a bounded LRU shared by every archive and thread.
QByteArray cachedKdf(char kind, const QByteArray &password, const QByteArray &salt, int rounds,
                     const std::function<QByteArray()> &compute);
struct KdfStats {
    quint64 hits = 0;
    quint64 misses = 0;
};
KdfStats kdfStats();
void clearKdfCache();

class Aes256Cbc {
public:
    Aes256Cbc(const QByteArray &key, const QByteArray &iv); // iv zero padded to 16 bytes
    void decrypt(char *data, qint64 n);                    // in place, whole blocks; keeps the chain across calls

private:
    quint8 rk_[15][16];
    quint8 iv_[16];
};

// ---- names -----------------------------------------------------------------------------------------------------

// An entry path as a relative path that stays inside a destination: '\\' read as '/', no root, no drive, no "..",
// every name at most 255 bytes and the whole at most 4000 (what Linux can create); empty when it is unsafe
QString safeRelative(const QString &path);

// Picks the encoding for a set of raw names: UTF-8 when all valid, else the best of CP932 / GB18030 / BIG5
QByteArray guessEncoding(const QList<QByteArray> &rawNames);
QString decode(const QByteArray &raw, const QByteArray &encoding); // empty encoding = UTF-8 with Latin-1 fallback

// ---- zip / rar5 / 7z headers (no decryption) -------------------------------------------------------------------

struct ZipEntry {
    QByteArray name;
    quint16 flags = 0;
    quint16 method = 0;
    quint16 modTime = 0;
    quint32 crc = 0;
    qint64 packed = 0;
    qint64 size = 0;
    qint64 localOffset = 0;
    int aesStrength = 0; // 1..3 when method 99
    bool encrypted() const { return flags & 1; }
};
struct ZipDirectory {
    QList<ZipEntry> entries;
    QByteArray comment;
};
std::optional<ZipDirectory> readZipDirectory(View &v);

// What a cheap password check needs for one archive; built once, used by every sniff worker
struct CheapCheck {
    enum Kind { None, ZipCrypto, ZipAes, Rar5 } kind = None;
    QByteArray header;    // ZipCrypto: the 12 encrypted header bytes
    quint8 checkByte = 0; // ZipCrypto: expected last decrypted header byte
    QByteArray salt;      // AES / RAR5
    QByteArray verifier;  // AES: 2 bytes; RAR5: 8 bytes
    int strength = 0;     // AES 1..3
    int lg2Count = 0;     // RAR5
    bool pass(const QString &password) const;
};

// 7z without 7zz: which folder is encrypted and what proves a password (the CRC of the header with header
// encryption, else of the encrypted folder's first file that ends earliest). Built once per archive.
class SevenZipCheck {
public:
    enum State {
        Unknown, // not parsed (damaged, or a header layout this parser does not take): ask libarchive/7zz
        Plain,   // nothing encrypted
        Headers, // the header is AES-encrypted
        Data,    // only file data is
    };
    struct Plan;
    static SevenZipCheck prepare(View &v);
    State state = Unknown;
    bool canVerify() const { return bool(plan_); } // false: a coder chain liblzma cannot decode (BCJ2, PPMd, ...)
    // 0 the password is right, 1 wrong, 2 cannot tell (read error, cancelled), 3 the first decrypted block looks
    // right but proving it means decoding more than `limit` bytes (a big first file in a solid block): the caller
    // asks 7zz, whose decoder is faster, to test targetName()
    int verify(View &v, const QString &password, Control *control, quint64 limit = ~0ull) const;
    quint64 decodeBytes() const; // what a full verify decodes
    QString targetName() const;  // the file whose CRC proves it; empty when the file list did not name it
    bool targetIsHeader() const; // header encryption: a 7zz listing proves it

private:
    std::shared_ptr<const Plan> plan_;
};

struct Probe {
    Encryption enc;
    bool known = false;
    CheapCheck cheap;
    QString smallestEncrypted; // path of the smallest encrypted file entry (for a full check), empty if none
    int smallestIndex = -1;
    SevenZipCheck sevenZip;
};
Probe probe(const Detection &d);

// ---- backends ----------------------------------------------------------------------------------------------------

struct ListOutcome {
    Status status = Status::Ok;
    QString message;
    QString comment;
    QStringList unsafe; // entries the backend refused for safety (7zz: dangerous links)
};

// libarchive in process; reads through View, so every disguise works without a copy
namespace la {
// what every libarchive reader here enables: all formats but mtree (a text manifest naming local files), all filters
void supportFormats(struct archive *a);
bool canRead(const Detection &d);
ListOutcome list(const Detection &d, const QString &password, const QByteArray &encoding,
                 const std::function<bool(Entry &&)> &onEntry, Control *control);
// What a single-pass extract (nothing listed before) learns and checks on the way
struct ExtractHooks {
    std::function<Status(qint64 written)> written; // after each block written; not Ok stops with that status
    QByteArray *encoding = nullptr;                // the name encoding used (decided by the first non-ASCII name)
    QHash<QString, QString> *paths = nullptr;      // written relative path → the entry's path in the archive
};
// writes selected entries under staging (sanitized relative paths only); unsafe ones are reported in `unsafe`.
// Links are created after every file, so nothing is written through one; an entry that inflates past its declared
// size stops the extract with Corrupt
ListOutcome extract(const Detection &d, const QString &password, const QByteArray &encoding, const QSet<int> &selection,
                    const QString &staging, const ProgressSink &progress, Control *control, QStringList *unsafe,
                    const ExtractHooks &hooks = {});
std::unique_ptr<QIODevice> open(const Detection &d, int index, const QString &password, Result *result);
bool verify(const Detection &d, const QString &password, int index); // decode one entry fully (CRC)
} // namespace la

// 7-Zip as a child process; passwords on stdin only
namespace sz {
QString binary();
ListOutcome list(const QString &file, const QString &password, const QByteArray &encoding, Format format,
                 const std::function<bool(Entry &&)> &onEntry, Control *control);
ListOutcome extract(const QString &file, const QString &password, const QByteArray &encoding, Format format,
                    const QStringList &include, const QStringList &exclude, const QString &staging,
                    const ProgressSink &progress, Control *control);
std::unique_ptr<QIODevice> open(const QString &file, const QString &entryPath, const QString &password, Result *result);
// 0 ok, 1 wrong password, 2 other error
int verify(const QString &file, const QString &password, const QString &entryPath /* empty: list only */,
           Control *control);
// 7zz l -t# : embedded archives it finds by signature (type, offset)
QList<QPair<Format, qint64>> parserScan(const QString &file);
void lowPriority(QProcess &p);
} // namespace sz

Format formatFromSevenZipType(const QString &type);
QString formatName(Format f);
void lowerThreadPriority(); // SCHED_IDLE + nice 19 for the calling thread

} // namespace erabu::archive::detail
