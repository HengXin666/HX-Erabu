// ArchiveEngine: one front for every archive HX-Erabu opens, whatever its format, disguise, volumes, name encoding
// or password. Qt Core only; callers never see which backend did the work.
//
//   detect()   what the file really is: magic bytes, an archive embedded after an image/video ("图种"), the volume set
//              it belongs to and which volumes are missing. Cheap (reads a few KiB plus the tail), no backend.
//   list()     entries, streamed in batches from a worker (first screen of a 100k-entry archive comes early).
//   extract()  a background job: progress, pause, resume, cancel, a conflict policy, nested archives "一路解到底".
//              Stream-only formats (tar.gz/.xz/.zst/.bz2/...) are read once: the safety checks run while writing.
//   openEntry() one entry as a QIODevice for preview (images, text), decoded on demand.
//
// Backends, routed by capability (Backend.h): libarchive in process (zip, tar.*, iso, cpio, plain 7z/rar browsing)
// and 7-Zip (7zz) as a child process (encrypted 7z incl. header encryption, RAR4/RAR5 incl. -hp, volumes, whatever
// libarchive refuses). Passwords never reach argv, logs or the environment: 7zz reads them on stdin.
//
// Passwords: the engine sniffs PasswordVault::candidates() in parallel (this archive's record, the same folder,
// similar names, hints from the name/comment/密码.txt, then the rest of the vault); only then it asks through
// PasswordProvider. Only the user's own passwords and the archive's own hints: no generation, no brute force.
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


// How the archive hides inside the file. The extension is never trusted: every kind below is found from the bytes.
enum class Disguise {
    None,          // a plain archive whose extension fits
    Renamed,       // a plain archive under a wrong or missing extension (.mp4 .jpg .txt .删除这段 ...)
    Appended,      // "图种": a playable/viewable carrier (mp4 mkv jpg png gif webm ...) with the archive after it
    Apate,         // rippod/apate "一键伪装": a real mp4 (the mask) over the head, the original head reversed at the
                   // tail followed by its length (int32 LE). Restored on the fly, the file is not changed
    ContainerBox,  // inside a video container: an MP4 free/skip/uuid/udta/unknown box, a Matroska attachment or
                   // unknown element; found by walking the container structure
    Embedded,      // found by the deep signature scan somewhere in the middle (no structure explains it)
    Sfx,           // an executable stub before the archive (self-extractor)
    Obfuscated,    // bytes reversed / XORed / inverted / shifted by a share tool (whole file or its first bytes)
    Repaired,      // the signature or first local header was changed or wiped, or zip entries carry a fake
                   // encryption flag (伪加密); restored from the archive's own structure (header CRC, central dir)
};
Q_ENUM_NS(Disguise)

// Simple byte obfuscation share tools put on a whole archive or its first bytes, undone on the fly. Applied in this
// order to the bytes of the payload range: reversed, then XOR with the key repeated, then minus `add`.
struct Obfuscation {
    bool reversed = false;     // the bytes are stored back to front (FileReverse-Tools, CTF "逆序")
    QByteArray xorKey;         // XOR with this key repeated from the payload start (1-8 bytes; FF = 取反)
    quint8 add = 0;            // every byte had `add` added ("逐字节加 N")
    qint64 limit = -1;         // only the first `limit` bytes are changed (Header Flipper: 60, 1 MiB tools); -1 = all
    bool none() const { return !reversed && xorKey.isEmpty() && add == 0; }
};

// The archive's bytes as a view of the file: [offset, offset + length), de-obfuscated, with the first head.size()
// bytes replaced by `head` (Apate, a repaired signature or local header) and each patch laid over its position
// (zip pseudo-encryption flags cleared). Backends read through this view; nothing is copied unless 7zz has to read a
// disguised archive, then the view is materialized once to a temp file next to the destination.
struct Patch {
    qint64 at = 0;             // position in the view
    QByteArray bytes;
};
struct Payload {
    qint64 offset = 0;
    qint64 length = -1;        // -1 = to the end of the file
    QByteArray head;           // Apate: the restored original head; a repaired header; empty otherwise
    Obfuscation obfuscation;
    QList<Patch> patches;      // sorted by position, not overlapping
    bool plain() const { return offset == 0 && length < 0 && head.isEmpty() && obfuscation.none() && patches.isEmpty(); }
};

struct VolumeSet {
    VolumeScheme scheme = VolumeScheme::Single;
    QStringList volumes;   // absolute paths in archive order, the first one first; present parts only
    QStringList missing;   // expected names that are not on disk ("name.part3.rar"); non-empty = cannot extract all
    qint64 totalBytes = 0; // sum of the present parts
    // Each volume's own payload, in the order of `volumes`, when any volume is disguised (every part appended to a
    // video, every part Apate-masked); empty when every volume is the plain archive bytes.
    QList<Payload> parts;
    // The names are not the scheme's own (a.mp4 + a.mp4.002, x.part1.mp4, x.7z.001删): 7zz gets links or copies
    // under the scheme's names.
    bool renamedParts = false;
    bool complete() const { return missing.isEmpty(); }
};

enum class DetectDepth {
    Quick,   // head magic, Apate tail, zip EOCD at the tail, container structure (mp4 boxes / mkv elements): ~KiB reads
    Deep,    // + a chunked signature scan of the whole file (every candidate validated by its header CRC), then 7zz's
             // signature parser (7zz l -t#) as the last resort. Reads the file once; call it from a worker
};

struct Detection {
    QString path;              // the file asked about (any volume of a set)
    Format format = Format::Unknown;
    Disguise disguise = Disguise::None;
    Payload payload;           // where the archive is inside `path` (the first volume for a set)
    QString carrierMime;       // what the file pretends to be (video/mp4, image/jpeg), empty for None/Renamed
    QString description;       // for the UI: "已识别: 伪装成视频的 7z (Apate, 原文件头已还原)"
    VolumeSet volumes;         // always filled; Single with the file itself for a one-part archive
    bool isArchive() const { return format != Format::Unknown; }
    qint64 scanEnd = -1;       // Deep: where the full scan stopped (file size = whole file); -1 = no full scan
    bool plainFile() const { return payload.plain(); }
};

class Control;

struct DetectOptions {
    DetectDepth depth = DetectDepth::Quick;
    Control *control = nullptr;                              // Deep: pause / cancel the full scan
    std::function<void(qint64 done, qint64 total)> progress; // Deep: bytes of the full scan, ~10/s
    qint64 scanFrom = 0;       // Deep: resume a full scan (a previous Detection::scanEnd)
    qint64 scanLimit = -1;     // Deep: scan at most this many bytes, then stop with scanEnd < size (-1 = no limit)
    bool volumes = true;       // look for sibling volumes (a few stat calls); the folder marker turns it off
};

// Never throws; Format::Unknown when nothing archive-like is found. Quick reads the head, the tail and the carrier's
// structure (KiB, independent of the file size): cheap enough for the UI thread on a local disk. Deep adds a
// streaming signature scan of the whole file (~disk speed) and 7zz's parser; run it on a worker (DetectJob), the CLI
// and extract() use it when Quick finds nothing. Several candidates are verified in turn.
Detection detect(const QString &path, DetectDepth depth = DetectDepth::Quick);
Detection detect(const QString &path, const DetectOptions &options);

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
    bool isArchive = false;    // a nested archive by name (for "一路解到底"; the extract checks the bytes)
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
    bool sniff = true;             // try PasswordVault::candidates() (parallel sniff) before asking; off when the
                                   // vault is disabled
    PasswordProvider askPassword;  // empty: never ask, fail with Status::NeedPassword
    bool remember = true;          // a password that worked (or the user typed) goes into the vault when enabled
    QString comment;               // filled by list() when known; extract() reuses it for hints
};

enum class ConflictPolicy {
    Ask,        // ConflictResolver decides per file (UI: 保留两者 / 覆盖 / 跳过, "对全部")
    KeepBoth,   // "name (2).ext"
    Overwrite,
    Skip,
};
Q_ENUM_NS(ConflictPolicy)

// A file the extract would write where something already is. Everything the 保留两者 / 覆盖 / 跳过 question shows
struct Conflict {
    QString target;            // the existing path in the destination
    QString entryPath;         // the incoming entry's path in the archive (as Entry::path; nested: in the inner one)
    qint64 incomingSize = -1;  // the incoming file as extracted; -1 for a directory
    QDateTime incomingModified;
    bool incomingIsDir = false;
    qint64 existingSize = -1;  // -1 for a directory
    QDateTime existingModified;
    bool existingIsDir = false;
};
enum class ConflictAnswer { KeepBoth, Overwrite, Skip, KeepBothAll, OverwriteAll, SkipAll, Cancel };
using ConflictResolver = std::function<ConflictAnswer(const Conflict &)>; // worker thread, may block

struct ExtractOptions {
    OpenOptions open;
    QString destination;           // created if missing
    QList<int> selection;          // Entry::index values; empty = everything. A selected dir brings its contents
    QString stripPrefix;           // a folder of the archive every selected entry is in: what is below it lands
                                   // in destination without it (taking items out of a folder); empty = full paths
    ConflictPolicy conflicts = ConflictPolicy::KeepBoth;
    ConflictResolver resolve;      // used when conflicts == Ask
    bool recursive = false;        // "一路解到底": extract nested archives in place, then remove them
    int maxDepth = 8;              // nesting limit for recursive
    bool keepSymlinks = true;      // symlinks are recreated only when they stay inside destination
    // safety limits (0 = off), on by default (the same as hx-erabu extract without --force): a limit hit stops with
    // Status::LimitExceeded unless confirmLimit returns true (ExtractJob asks through limitReached()). Both count
    // every nested level of a recursive extract; the free space check is always on
    static constexpr double kSafeMaxRatio = 2000;                  // unpacked / packed: a zip bomb is far above
    static constexpr qint64 kSafeMaxTotalBytes = qint64(64) << 30; // 64 GiB unpacked in one extract
    qint64 maxTotalBytes = kSafeMaxTotalBytes;
    double maxRatio = kSafeMaxRatio;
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
    QString password;          // the one that worked (for openEntry / a later extract); never printed
    QString passwordSource;    // Candidate::reason of it, empty if none was needed
    QString comment;           // the archive comment, when the backend reports one
    QByteArray encoding;       // list(): the name encoding used (guessed when OpenOptions::encoding was empty);
                               // empty when the format stores Unicode names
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

// ---- password vault ("解压密码嗅探加记忆") -------------------------------------------------------------------------
// Every password the user typed or saved, with where it worked: archive keys (hash of size + first/last 64 KiB, so a
// renamed or moved archive still matches), folders, success count, last use, and the user's note. Stored as one
// secret in the Secret Service (KWallet / GNOME Keyring) when the app installs a SecretStore, else in
// $XDG_DATA_HOME/hx-erabu/password-vault.json (0600). Never logged. Thread safe. Versioned ("version": 1): see
// Vault.cpp for what a newer or broken vault does.
//
// The switch (enabled) defaults to ON: the passwords are only the user's own, kept in their keyring, and an archive
// from a share site the user already opened once is the common case; off = nothing is recorded and nothing is tried.

struct VaultRecord {
    QString password;
    QString note;                   // the user's own words ("某站固定密码")
    QStringList folders;            // folders where it opened an archive
    QList<QByteArray> archives;     // archive keys it opened
    QStringList names;              // archive base names it opened (for "相近文件名")
    int successes = 0;
    QDateTime lastUsed;
    QDateTime added;
};

// Where the vault's bytes live; the app installs a Secret Service one, the default is the 0600 file
class SecretStore {
public:
    virtual ~SecretStore() = default;
    virtual std::optional<QByteArray> load() = 0;   // nullopt = store unavailable (fall back to the file)
    virtual bool save(const QByteArray &blob) = 0;
    virtual QString name() const = 0;               // "Secret Service", "file"
};

struct Candidate {
    QString password;
    QString reason; // 本包记录 / 同目录 / 相近文件名 / 包注释 / 提示文件 / 密码库 / 用户输入
};

class PasswordVault {
public:
    static PasswordVault &instance();
    explicit PasswordVault(std::unique_ptr<SecretStore> store = {}); // empty = the 0600 file
    ~PasswordVault();
    void setStore(std::unique_ptr<SecretStore> store); // reloads; the app calls it at start

    bool enabled() const;
    void setEnabled(bool on); // persisted in the vault itself; off stops recording and sniffing

    QList<VaultRecord> records() const;
    void add(const QString &password, const QString &note = {});        // typed or saved by the user
    void remove(const QString &password);
    void recordSuccess(const QString &password, const Detection &d);    // also adds it
    bool exportTo(const QString &file) const;  // JSON (0600), or text: one "password<TAB>note" per line by suffix .txt
    int importFrom(const QString &file);       // both of the above; returns records added (-1: read-only)
    QString storeName() const;
    // Not empty while the vault is read-only, and nothing above changes it: "newer" (written by a newer HX-Erabu) or
    // "unreadable" (a keyring secret that does not parse; left as it is)
    QString readOnlyReason() const;

    // The sniffing order: this archive's record → succeeded in the same folder → similar archive names / same
    // source → the archive comment and 密码*.txt-style hint files beside it → the rest by successes then last use.
    // `typed` (CLI --password, the dialog) comes first. Duplicates removed. Empty when disabled (typed only).
    QList<Candidate> candidates(const Detection &d, const QString &comment = {}, const QStringList &typed = {}) const;

    static QByteArray archiveKey(const Detection &d);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

// Password hints from the archive itself: its file name ("[密码:abc]", "pass=abc", "解压码 abc"), its comment, and
// short lines of 密码*.txt / password*.txt / 解压*.txt / readme*.txt beside it
QStringList hintCandidates(const Detection &d, const QString &comment = {});

// ---- sniffing --------------------------------------------------------------------------------------------------
// Tries candidates in parallel on a low-priority pool (≤ cores-1 threads, SCHED_IDLE + nice 19, 7zz children too);
// the first password that passes full verification cancels the rest. Cheap filters first: zip ZipCrypto check byte,
// zip AES 2-byte verifier, RAR5 password check value; then a full CRC check of the smallest encrypted entry.

struct SniffResult {
    Status status = Status::NeedPassword; // Ok (found), NeedPassword (none matched), Cancelled, Unsupported, ...
    QString password;
    QString reason;            // Candidate::reason of the winner
    int tried = 0;
    int total = 0;
    int cheapRejected = 0;     // refused by the cheap check without a full verification
    qint64 elapsedMs = 0;
};

// Blocking. `threads` 0 = cores-1 (min 1).
SniffResult sniff(const Detection &d, const QList<Candidate> &candidates, Control *control = nullptr, int threads = 0);

// Does this archive need a password to list (headers encrypted) or to read (any entry encrypted)? Cheap: zip
// central directory / 7z / RAR headers, no decryption. nullopt when it cannot tell (7zz needed and absent).
struct Encryption {
    bool headers = false;
    bool data = false;
    bool any() const { return headers || data; }
};
std::optional<Encryption> probeEncryption(const Detection &d);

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
    void answerLimit(bool goOn); // after limitReached(): true extracts past the limits

Q_SIGNALS:
    void progress(const erabu::archive::Progress &p); // throttled to ~10/s
    void passwordRequested(const erabu::archive::PasswordPrompt &prompt);
    void conflict(const erabu::archive::Conflict &conflict); // when opt.conflicts == Ask; reply answerConflict()
    // a safety limit (bomb ratio, total size) would be passed: the UI asks the user and calls answerLimit(). Used
    // when opt.confirmLimit is not set; with nothing connected at start() the limit refuses (Status::LimitExceeded)
    void limitReached(const QString &why);
    void finished(const erabu::archive::Result &result);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

// Background sniffing for the UI: the listing (when headers are not encrypted) is shown right away by a ListJob; a
// SniffJob tries the vault meanwhile and reports found() so the preview/extract can use the password without asking.
class SniffJob : public QObject {
    Q_OBJECT
public:
    SniffJob(Detection d, QString comment = {}, QObject *parent = nullptr); // candidates from PasswordVault::instance()
    ~SniffJob() override; // cancels and waits
    void start();
    void cancel();

Q_SIGNALS:
    void progress(int tried, int total);
    void found(const QString &password, const QString &reason); // the vault records the success
    void finished(const erabu::archive::SniffResult &result);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

// Deep detection off the UI thread: Quick first (finished at once when it already knows), then the full scan on a
// low-priority worker. progress() ~10/s; cancel() stops the scan, finished() then carries scanEnd < size.
class DetectJob : public QObject {
    Q_OBJECT
public:
    explicit DetectJob(QString path, QObject *parent = nullptr);
    DetectJob(QString path, DetectOptions options, QObject *parent = nullptr); // options.depth is forced to Deep
    ~DetectJob() override; // cancels and waits
    void start();
    void cancel();

Q_SIGNALS:
    void progress(qint64 done, qint64 total);
    void finished(const erabu::archive::Detection &detection);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

// ---- "this file holds an archive" marks for a file manager (docs/archive-marker.md) ---------------------------
// Cheap and asynchronous: one low-priority worker runs a bounded Quick detection (head, tail and container structure,
// no volume lookup, no full scan) for each requested file and reports the files that hold an archive under another
// face (a video, an image, a renamed or obfuscated file). Results are cached by path + size + mtime, so re-listing
// a folder costs nothing; a folder change drops what is still queued. Listing never waits on it.

struct ArchiveMark {
    QString path;
    Format format = Format::Unknown;
    Disguise disguise = Disguise::None;
    QString carrierMime;        // what the file pretends to be (video/mp4); empty for renamed/obfuscated
    QString description;        // Detection::description, for a tooltip
    bool volume = false;        // looks like a part of a multi-volume set (the full set is known after detect())
};

class ArchiveMarker : public QObject {
    Q_OBJECT
public:
    explicit ArchiveMarker(QObject *parent = nullptr);
    ~ArchiveMarker() override; // drops the queue and waits for the file in flight

    // Queue files (any order; duplicates and cached files are skipped). Directories, files under 64 bytes and plain
    // archives whose name already says so (guessFromName) are skipped: their icon comes from the name.
    void request(const QStringList &paths);
    // Forget everything queued (the view changed folder); results of the file in flight are still delivered
    void clearQueue();
    // Synchronous cache lookup (no I/O but one stat): nullopt = not checked yet or changed since; a value with
    // format Unknown = checked, holds no archive
    std::optional<ArchiveMark> cached(const QString &path) const;
    int pending() const;

    // Bytes scanned per carrier region (mp4 box, the bytes after a video, ...) besides the head/tail/structure
    // checks, which always run (default 1 MiB; detect() Quick uses 64 MiB)
    void setScanBudget(qint64 bytes);

Q_SIGNALS:
    // Batched (at most ~10 batches/s), only files that hold an archive; on the marker's thread
    void marked(const QList<erabu::archive::ArchiveMark> &marks);
    // Every requested file is checked (cache hits included)
    void idle();

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace erabu::archive

Q_DECLARE_METATYPE(erabu::archive::Detection)
Q_DECLARE_METATYPE(erabu::archive::ArchiveMark)
Q_DECLARE_METATYPE(erabu::archive::SniffResult)
Q_DECLARE_METATYPE(erabu::archive::Entry)
Q_DECLARE_METATYPE(erabu::archive::PasswordPrompt)
Q_DECLARE_METATYPE(erabu::archive::Result)
Q_DECLARE_METATYPE(erabu::archive::Progress)
Q_DECLARE_METATYPE(erabu::archive::Conflict)
