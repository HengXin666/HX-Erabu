// Shared pieces of the archive engine: the payload view, name decoding, crypto helpers, the two backends
#pragma once

#include "ArchiveEngine.h"

#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

#include <vector>

namespace erabu::archive::detail {

// ---- bytes ------------------------------------------------------------------------------------------------------

// Random access over a Detection's payload: the file range, with the Apate head overlaid, or the concatenation of a
// numbered split (name.zip.001, .002, ...). Not thread safe; each reader opens its own.
class View {
public:
    explicit View(const Detection &d);
    bool open();
    qint64 size() const { return size_; }
    qint64 read(qint64 pos, char *buf, qint64 n);
    QByteArray readAt(qint64 pos, qint64 n);

private:
    struct Part {
        QString path;
        qint64 offset; // in the file
        qint64 length; // in the view
        std::unique_ptr<QFile> file;
    };
    std::vector<Part> parts_;
    QByteArray head_;
    qint64 size_ = 0;
};

// Does 7zz have to see a different file than d.volumes.volumes[0]? (disguised payload)
bool needsMaterialize(const Detection &d);
// Write the view to a temp file in dir (same filesystem as the destination when possible); empty on failure
QString materialize(const Detection &d, const QString &dir, Control *control);

quint32 crc32(const char *data, qint64 n, quint32 crc = 0);
QByteArray pbkdf2Sha1(const QByteArray &password, const QByteArray &salt, int iterations, int length);
// RAR5: the 8-byte password check value for lg2 count (KDF: PBKDF2-HMAC-SHA256, check from count+32 rounds)
QByteArray rar5PasswordCheck(const QByteArray &password, const QByteArray &salt, int lg2Count);

// ---- names -----------------------------------------------------------------------------------------------------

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

struct Probe {
    Encryption enc;
    bool known = false;
    CheapCheck cheap;
    QString smallestEncrypted; // path of the smallest encrypted file entry (for a full check), empty if none
    int smallestIndex = -1;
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
bool canRead(const Detection &d);
ListOutcome list(const Detection &d, const QString &password, const QByteArray &encoding,
                 const std::function<bool(Entry &&)> &onEntry, Control *control);
// writes selected entries under staging (sanitized relative paths only); unsafe ones are reported in `unsafe`
ListOutcome extract(const Detection &d, const QString &password, const QByteArray &encoding, const QSet<int> &selection,
                    const QString &staging, const ProgressSink &progress, Control *control, QStringList *unsafe);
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
