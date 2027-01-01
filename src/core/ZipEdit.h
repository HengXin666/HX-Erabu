// Changing a zip that is open as a folder: putting files and folders in, deleting, renaming and moving items inside
// it, and making folders, as Arke does (crates/core/src/archive/edit.rs, the callers in
// crates/app/src/remote_shell/archive_ops.rs). All changes of one operation are one rewrite of the file:
// - the original is never written to. A copy beside it takes the changes (7zz d / rn / a, which carry the entries
//   that are not touched over as they are, packed data and raw names included); once every change is in and the
//   copy lists again, it takes the original's place by a rename, with the original's permission bits. On an error or
//   a cancel the copy is deleted (edit.rs:16-28);
// - it has to be the file that was listed (Stamp, Arke ArchiveStamp): one changed since is refused (edit.rs:21-22);
// - what cannot be carried over is refused with the reason (Unchangeable, Arke archive.rs:368-401): not a zip, a set
//   of several files, something before the zip in the file (a self-extractor, or HX-Erabu's disguised / repaired
//   archives), an archive inside another.
// Links are left out of what is put in, as in compressing (edit.rs ZipChange::Add). 7zz is the one writer; without it
// nothing can be changed.
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <optional>

namespace erabu::archive {
struct Detection;
}

namespace erabu::zipedit {

// why an archive cannot be changed (Arke archive.rs Unchangeable), None when it can
enum class Unchangeable { None, Format, Split, Program, Nested };

// by the name alone (Arke Unchangeable::by_name): a split part, or anything but a zip
Unchangeable byName(const QString &fileName);
// what the engine found in the file: a zip of one part whose bytes are the file's own (no carrier, no repair)
Unchangeable of(const archive::Detection &d);
// Arke's words for it (archive.fixed_*), for the message that refuses a change
QString reason(Unchangeable u);

// the file as it was listed (Arke ArchiveStamp)
struct Stamp
{
    qint64 size = -1;
    QDateTime modified;
    static Stamp of(const QString &file);
    bool operator==(const Stamp &o) const { return size == o.size && modified == o.modified; }
};

// what happens when something by the same name is in the way (Arke edit.rs:90-103 Clash; names compared without
// case): Fail changes nothing at all ("已存在"); Skip leaves the item in the zip and keeps the other out (Summary::kept),
// two folders become one; Replace replaces a file, two folders become one in which files are replaced, a folder is
// never replaced by a file
enum class Clash { Fail, Skip, Replace };

// one change (Arke ZipChange); paths inside the zip are '/'-separated, no leading '/'. A later change sees what the
// ones before it did
struct Change
{
    enum class Kind { Add, Move, NewFolder, Delete };
    Kind kind = Kind::Delete;
    QString from; // Add: the file or folder on the disk; Move: the item in the zip
    QString to;   // Add / Move: what it becomes, its name included; NewFolder / Delete: the item
    Clash clash = Clash::Fail; // Add / Move
    static Change add(const QString &from, const QString &to, Clash c = Clash::Fail) { return {Kind::Add, from, to, c}; }
    static Change move(const QString &from, const QString &to, Clash c = Clash::Fail) { return {Kind::Move, from, to, c}; }
    static Change newFolder(const QString &path) { return {Kind::NewFolder, {}, path, Clash::Fail}; }
    static Change remove(const QString &path) { return {Kind::Delete, {}, path, Clash::Fail}; }
};

struct Summary
{
    bool ok = false;
    bool cancelled = false; // nothing was changed
    QString error;          // why not, for the user
    int files = 0;          // files put in
    int dirs = 0;           // folders put in or made
    int moved = 0;          // items renamed or moved
    int deleted = 0;        // items deleted
    QStringList skipped;    // on the disk and not in the zip now: links and what could not be read
    QStringList kept;       // items of the zip that stayed and kept another of their name out (Clash::Skip)
};

// Changes the zip `zip`, all of `changes` at once or nothing. `listed` is the file as it was listed; a file that
// differs from it is not touched. `password` is only needed to put files into a protected zip. Blocking: a worker.
Summary change(const QString &zip, const QList<Change> &changes, const Stamp &listed, const QString &password = {},
               const std::atomic_bool *cancel = nullptr);

} // namespace erabu::zipedit
