// ArchiveWriter: files and folders into a new archive. The other half of ArchiveEngine (which only reads).
//
//   zip       libarchive in process; a password means WinZip AES-256, names carry the UTF-8 flag, zip64 past 4 GiB.
//             When this libarchive has no AES (built without a crypto library) an encrypted zip goes through 7zz.
//   7z        7zz as a child process; a password encrypts the data, encryptNames the headers too (-mhe=on: nothing
//             can be listed without it). The password goes to 7zz's stdin, never into argv, the environment or a log.
//   tar.zst   libarchive (pax), no password.
//   tar.gz    libarchive (pax), no password.
//
// Each source becomes a top-level entry under its own name; folders bring everything below them (hidden files,
// empty folders), symlinks are stored as links and never followed. Nothing appears at `output` until the archive is
// complete: it is written into a hidden folder beside the output (same filesystem) and renamed into place, so a
// cancel, an error or a crash leaves no half-written archive. An output that exists already is handled by
// `conflicts`: KeepBoth (default) gives "name (2).zip", Overwrite replaces it, Skip writes nothing (Ok, written
// empty), Ask calls `resolve` once before any work starts.
#pragma once

#include "ArchiveEngine.h"

namespace erabu::archive {

enum class WriteFormat { Zip, SevenZip, TarZst, TarGz };

// One row per format: the table the CLI, the menu and the dialog read
struct WriteFormatInfo {
    WriteFormat format;
    QString id;        // "zip", "7z", "tar.zst", "tar.gz" (CLI --format, QML)
    QString suffix;    // ".zip", ".7z", ".tar.zst", ".tar.gz"
    bool password;     // can be encrypted
    bool encryptNames; // can hide the names
    bool needs7zz;     // made by the 7zz child process
};
const QList<WriteFormatInfo> &writeFormats();
const WriteFormatInfo &writeFormatInfo(WriteFormat f);
std::optional<WriteFormat> writeFormatFromId(const QString &id);
// by the output's suffix (.zip .7z .tar.zst .tzst .tar.gz .tgz); nullopt for anything else
std::optional<WriteFormat> writeFormatForPath(const QString &path);
// "photos" + 7z -> "photos.7z"; a name already ending in the suffix is kept
QString withSuffix(const QString &name, WriteFormat f);
// what the menu proposes for these sources: one item -> its name without its extension (a folder: its name),
// several -> the folder they are in ("归档" when that has no name)
QString suggestedBaseName(const QStringList &sources);
// "a.tar.gz" in its folder -> "a (2).tar.gz", "a (3).tar.gz", ... the first name not taken
QString freeName(const QString &path);

struct CompressOptions {
    QStringList sources;               // files and folders (absolute or relative to the working directory)
    QString output;                    // the archive to make
    WriteFormat format = WriteFormat::Zip;
    std::optional<QString> password;   // zip (AES-256) and 7z only; empty string = none
    bool encryptNames = false;         // 7z only: encrypt the headers too
    int level = -1;                    // 0 (store) .. 9; -1 = the format's default
    ConflictPolicy conflicts = ConflictPolicy::KeepBoth;
    ConflictResolver resolve;          // Ask: called once (Conflict::incoming is null), worker thread
};

// Blocking (a worker thread or the CLI). Progress: totalBytes / totalFiles are known after the walk of the sources;
// doneBytes counts source bytes read. Result::written holds the archive's final path; Result::message says why it
// failed (never the password). Status: Ok, Cancelled, IoError (a source or the output folder), NoSpace,
// Unsupported (a password for tar, 7z without 7zz), Corrupt (7zz failed otherwise).
Result compress(const CompressOptions &opt, const ProgressSink &progress, Control *control = nullptr);

// compress() on QThreadPool for the UI; signals arrive on the owner's thread
class CompressJob : public QObject {
    Q_OBJECT
public:
    CompressJob(CompressOptions opt, QObject *parent = nullptr);
    ~CompressJob() override; // cancels and waits
    void start();
    void pause();
    void resume();
    void cancel();
    bool isPaused() const;
    void answerConflict(ConflictAnswer answer); // after conflict(); Cancel stops

Q_SIGNALS:
    void progress(const erabu::archive::Progress &p); // throttled to ~10/s
    void conflict(const QString &target);              // the output exists and conflicts == Ask
    void finished(const erabu::archive::Result &result);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace erabu::archive
