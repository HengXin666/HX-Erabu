// ArchiveEngine: one front for every archive HX-Erabu opens, whatever its format, disguise, volumes, name encoding
// or password. Qt Core only; callers never see which backend did the work.
//
//   detect()   what the file really is: magic bytes, an archive embedded after an image/video ("图种"), the volume set
//              it belongs to and which volumes are missing. Cheap (reads a few KiB plus the tail), no backend.
//   list()     entries, streamed in batches from a worker (first screen of a 100k-entry archive comes early).
//   extract()  a background job: progress, pause, resume, cancel, a conflict policy, nested archives "一路解到底".
//   openEntry() one entry as a QIODevice for preview (images, text), decoded on demand.
//
// Backends, routed by capability (Backend.h): libarchive in process (zip, tar.*, iso, cpio, plain 7z/rar browsing)
// and 7-Zip (7zz) as a child process (encrypted 7z incl. header encryption, RAR4/RAR5 incl. -hp, volumes, whatever
// libarchive refuses). Passwords never reach argv, logs or the environment: 7zz reads them on stdin.
//
// Passwords: the engine tries, in order, the password that last opened this archive (by content hash), candidates
// found in the archive's file name, its comment and "密码/password" text files beside it, then the user's password
// book (PasswordBook.h); only then it asks through PasswordProvider. It never generates or brute-forces passwords.
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QIODevice>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace erabu::archive {

Q_NAMESPACE

// ---- what a file is -------------------------------------------------------------------------------------------

enum class Format {
    Unknown,
    Zip,
    SevenZip,
    Rar4,
    Rar5,
    Tar,
    Gzip,  // .gz / .tgz (a tar inside is listed as the tar)
    Bzip2,
    Xz,
    Zstd,
    Lzip,
    Lz4,
    Iso,
    Cpio,
    Cab,
    Arj,
    Lzh,
    Wim,
    Ar,
    Xar,
};
Q_ENUM_NS(Format)

// How the parts of a multi-volume archive are named
enum class VolumeScheme {
    Single,       // one file
    Numbered,     // name.7z.001, name.zip.001, name.001 (plain split: the parts concatenate to one archive)
    RarPart,      // name.part1.rar, name.part01.rar, ...
    RarOld,       // name.rar, name.r00, name.r01, ... (then .s00 after .r99)
    ZipSplit,     // name.z01, name.z02, ..., name.zip (the .zip is the last part)
};
Q_ENUM_NS(VolumeScheme)

struct VolumeSet {
    VolumeScheme scheme = VolumeScheme::Single;
    QStringList volumes;   // absolute paths in archive order, the first one first; present parts only
    QStringList missing;   // expected names that are not on disk ("name.part3.rar"); non-empty = cannot extract all
    qint64 totalBytes = 0; // sum of the present parts
    bool complete() const { return missing.isEmpty(); }
};

struct Detection {
    QString path;              // the file asked about (any volume of a set)
    Format format = Format::Unknown;
    qint64 offset = 0;         // where the archive starts inside the file: > 0 for an image/video with an archive appended
    bool disguised = false;    // the extension does not match the content (.mp4/.jpg/.txt/none, "图种")
    bool sfx = false;          // an executable stub before the archive
    VolumeSet volumes;         // always filled; Single with the file itself for a one-part archive
    QString carrierMime;       // what the bytes before `offset` are (image/jpeg, video/mp4), empty when offset == 0
    bool isArchive() const { return format != Format::Unknown; }
};

// Magic bytes, then an embedded signature scan (zip EOCD from the tail, 7z/rar signatures), then the volume set.
// Never throws; Format::Unknown when nothing archive-like is found.
Detection detect(const QString &path);

// Detection for a name only (extension and volume pattern), for icons in a folder listing without opening the file
Format guessFromName(const QString &fileName);

// ---- entries --------------------------------------------------------------------------------------------------

struct Entry {
    int index = -1;            // stable within one listing; extract() and openEntry() take it
    QString path;              // decoded with the listing's encoding, '/'-separated, never starts with '/'
    QByteArray rawPath;        // the bytes as stored, empty when the format stores UTF-16/UTF-8 (7z, RAR5, zip+UTF-8 flag)
    qint64 size = -1;          // -1 unknown
    qint64 packedSize = -1;    // -1 unknown (solid blocks report on their first entry only)
    QDateTime modified;
    quint32 crc32 = 0;
    bool isDir = false;
    bool isSymlink = false;
    QString linkTarget;
    bool encrypted = false;
    bool isArchive = false;    // looks like a nested archive by name or magic (for "一路解到底")
};

// ---- options --------------------------------------------------------------------------------------------------

// Name encodings for archives that store bytes (zip without the UTF-8 flag, old RAR, tar, lzh).
// Empty = auto: UTF-8 when valid, else the statistically best of CP932 / GB18030 / Big5 (NameCodec.h).
namespace encodings {
inline constexpr const char *Auto = "";
inline constexpr const char *Utf8 = "UTF-8";
inline constexpr const char *ShiftJis = "CP932";
inline constexpr const char *Gbk = "GB18030";
inline constexpr const char *Big5 = "BIG5";
} // namespace encodings

struct PasswordPrompt {
    QString archive;           // display name of the archive (or the nested one)
    int attempt = 0;           // 0 first ask, then 1, 2 after a wrong answer
    QStringList triedSources;  // what was tried automatically ("上次成功", "文件名", "密码本 (12)")
    bool headersEncrypted = false; // nothing can be listed before the password
};

// Called from the worker thread; may block until the user answers. std::nullopt = give up (Status::NeedPassword).
using PasswordProvider = std::function<std::optional<QString>(const PasswordPrompt &)>;

struct OpenOptions {
    QByteArray encoding;           // encodings::*, empty = auto
    std::optional<QString> password;   // given up front (CLI --password): tried first, the book after it
    bool usePasswordBook = true;   // try remembered + candidates + book before asking
    PasswordProvider askPassword;  // empty: never ask, fail with Status::NeedPassword
    bool rememberPassword = true;  // a password that worked is remembered for this archive's hash
};

enum class ConflictPolicy {
    Ask,        // ConflictResolver decides per file (UI: 保留两者 / 覆盖 / 跳过, "对全部")
    KeepBoth,   // "name (2).ext"
    Overwrite,
    Skip,
};
Q_ENUM_NS(ConflictPolicy)

struct Conflict {
    QString target;            // existing file
    qint64 existingSize = 0;
    QDateTime existingModified;
    const Entry *incoming = nullptr;
};
enum class ConflictAnswer { KeepBoth, Overwrite, Skip, KeepBothAll, OverwriteAll, SkipAll, Cancel };
using ConflictResolver = std::function<ConflictAnswer(const Conflict &)>; // worker thread, may block

struct ExtractOptions {
    OpenOptions open;
    QString destination;           // created if missing
    QList<int> selection;          // Entry::index values; empty = everything. A selected dir brings its contents
    ConflictPolicy conflicts = ConflictPolicy::KeepBoth;
    ConflictResolver resolve;      // used when conflicts == Ask
    bool recursive = false;        // "一路解到底": extract nested archives in place, then remove them
    int maxDepth = 8;              // nesting limit for recursive
    bool keepSymlinks = true;      // symlinks are recreated only when they stay inside destination
    // safety limits (0 = off); a limit hit stops with Status::LimitExceeded unless confirmLimit returns true
    qint64 maxTotalBytes = 0;      // default from limits(): 4x free space check is always on
    double maxRatio = 0;           // unpacked / packed, e.g. 1000 for a zip bomb
    std::function<bool(const QString &why)> confirmLimit; // worker thread, may block
};

// ---- results --------------------------------------------------------------------------------------------------

enum class Status {
    Ok = 0,
    NotAnArchive = 2,
    MissingVolumes = 3,
    NeedPassword = 4,     // encrypted, every automatic candidate failed and nobody answered
    WrongPassword = 5,    // a given password was wrong
    Corrupt = 6,          // CRC / data error
    Unsupported = 7,      // no backend can read it (7zz absent for an encrypted RAR, ...)
    UnsafePath = 8,       // an entry escapes the destination (zip-slip, absolute path, symlink out)
    NoSpace = 9,
    LimitExceeded = 10,   // bomb ratio / total size refused
    Cancelled = 11,
    IoError = 12,
};
Q_ENUM_NS(Status)

struct Result {
    Status status = Status::Ok;
    QString message;           // human readable, never contains a password
    QString passwordSource;    // which candidate worked ("上次成功", "文件名", "密码本", "用户输入"), empty if none needed
    QStringList skippedUnsafe; // entries refused for safety (the rest still extracted)
    QStringList written;       // top-level paths created in the destination
    bool ok() const { return status == Status::Ok; }
};

struct Progress {
    qint64 doneBytes = 0;
    qint64 totalBytes = -1;    // -1 unknown
    int doneFiles = 0;
    int totalFiles = -1;
    QString current;           // entry path being written
    int depth = 0;             // > 0 while inside a nested archive
};

// ---- control shared by a running job and whoever drives it -----------------------------------------------------

class Control {
public:
    void cancel() { cancelled_.store(true); resume(); }
    void pause() { paused_.store(true); }
    void resume();
    bool isCancelled() const { return cancelled_.load(); }
    bool isPaused() const { return paused_.load(); }
    // worker side: blocks while paused, returns false once cancelled. 7zz children get SIGSTOP/SIGCONT
    bool checkpoint();

private:
    std::atomic<bool> cancelled_{false};
    std::atomic<bool> paused_{false};
};

// ---- blocking API (call from a worker thread; the CLI calls it directly) ---------------------------------------

using EntrySink = std::function<bool(const QList<Entry> &batch)>; // false stops the listing
using ProgressSink = std::function<void(const Progress &)>;

Result list(const Detection &d, const OpenOptions &opt, const EntrySink &sink, Control *control = nullptr);
Result extract(const Detection &d, const ExtractOptions &opt, const ProgressSink &progress, Control *control = nullptr);

// One entry's bytes for preview, read lazily on the caller's thread. nullptr + *result set on failure.
// Takes the password that list() reported working (Result::passwordSource) through opt.password.
std::unique_ptr<QIODevice> openEntry(const Detection &d, int index, const OpenOptions &opt, Result *result = nullptr);

// Decoded names again with another encoding without re-reading the archive (Entry::rawPath kept)
QString decodeName(const QByteArray &raw, const QByteArray &encoding);

// Is the 7zz helper there (bundled next to the binary, $HX_ERABU_7ZZ, or on PATH)? Encrypted 7z/RAR need it.
QString sevenZipPath();

// ---- password book ---------------------------------------------------------------------------------------------
// The user's own passwords (分享站固定密码, 作者名, 网址) with a note each, plus which password opened which archive
// (keyed by a hash of the archive's first and last 64 KiB and its size, so a renamed or moved archive still matches).
// File: $XDG_CONFIG_HOME/hx-erabu/passwords.txt, one "password<TAB>note" per line, '#' comments; the remembered
// map lives in $XDG_STATE_HOME/hx-erabu/archive-passwords.json (0600). Thread safe.

struct BookEntry {
    QString password;
    QString note;
};

class PasswordBook {
public:
    static PasswordBook &instance(); // the default files above
    explicit PasswordBook(QString bookFile, QString rememberedFile);

    QList<BookEntry> entries() const;
    void setEntries(const QList<BookEntry> &entries); // saves
    void add(const QString &password, const QString &note = {}); // no duplicate passwords; saves
    QString bookFile() const;

    std::optional<QString> remembered(const QByteArray &archiveKey) const;
    void remember(const QByteArray &archiveKey, const QString &password);
    static QByteArray archiveKey(const VolumeSet &volumes); // hash of the first volume as described above

private:
    struct Private;
    std::shared_ptr<Private> d;
};

// Candidates from the archive's own hints, in the order they are tried: names like "xxx[密码:abc].rar" /
// "pass=abc" / "解压码 abc", the archive comment, and short lines of 密码*.txt / password*.txt / 解压*.txt beside it.
QStringList hintCandidates(const Detection &d, const QString &comment = {});

// ---- QObject jobs for the UI: run on QThreadPool, signals arrive on the owner's thread --------------------------

class ListJob : public QObject {
    Q_OBJECT
public:
    ListJob(Detection d, OpenOptions opt, QObject *parent = nullptr);
    ~ListJob() override; // cancels and waits
    void start();
    void cancel();
    // answer a passwordRequested(); std::nullopt gives up
    void answerPassword(std::optional<QString> password);

Q_SIGNALS:
    void entries(const QList<erabu::archive::Entry> &batch);
    void passwordRequested(const erabu::archive::PasswordPrompt &prompt);
    void finished(const erabu::archive::Result &result);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

class ExtractJob : public QObject {
    Q_OBJECT
public:
    ExtractJob(Detection d, ExtractOptions opt, QObject *parent = nullptr);
    ~ExtractJob() override;
    void start();
    void pause();
    void resume();
    void cancel();
    void answerPassword(std::optional<QString> password);
    void answerConflict(ConflictAnswer answer);

Q_SIGNALS:
    void progress(const erabu::archive::Progress &p); // throttled to ~10/s
    void passwordRequested(const erabu::archive::PasswordPrompt &prompt);
    void conflict(const QString &target, const QString &entryPath); // when opt.conflicts == Ask
    void finished(const erabu::archive::Result &result);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace erabu::archive

Q_DECLARE_METATYPE(erabu::archive::Entry)
Q_DECLARE_METATYPE(erabu::archive::PasswordPrompt)
Q_DECLARE_METATYPE(erabu::archive::Result)
Q_DECLARE_METATYPE(erabu::archive::Progress)
