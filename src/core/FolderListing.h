// The data shape of one listed folder, shared by the worker thread that builds it and the GUI thread that shows it.
//
// Who owns what:
//   - the worker (FolderWorker, one thread per FolderModel) owns the only mutable state: the folder's entries as it
//     reads them, the current view parameters, and the inotify watch. It is the single writer.
//   - everything that crosses to the GUI thread is immutable once made: a Store (every entry of the folder at one
//     moment) and a View (a Store plus the rows to show, filtered and sorted). The GUI thread only holds the
//     current View and swaps it for the next; it never sorts, filters, or touches the disk for the row set.
//   - an Update carries the steps that turn the GUI's current View into the next one (reset, tail insert, precise
//     insert/remove runs, a sort-only layout change, data changes), each step with the View the model shows once
//     the step's signals are out. The GUI replays the steps; the worker did all the counting.
//   - versions: a session number per setFolder (updates of an older session are dropped whole), and a params
//     number per filter/sort request (the GUI is "settled" only when the worker answered the newest one).
#pragma once

#include "FileFilter.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace erabu {

class HideRules;

// the folder value that lists recently used files instead of a directory
inline constexpr char kRecentFolder[] = "recent:///";

inline constexpr qint64 kUnknownTime = std::numeric_limits<qint64>::min();

// One directory entry. Everything a sort or filter needs is here and was computed on the worker; what only a
// visible row needs (mime, icon, thumbnail) is not, the model works it out when a view asks for that row
struct Entry
{
    QString name;
    QString key;               // naturalSortKey(name)
    qint64 size = 0;           // bytes; 0 for folders and until stat'ed
    qint64 mtime = kUnknownTime; // ms since the epoch, UTC; kUnknownTime until stat'ed
    bool isDir = false;        // from d_type, a symlink by its target
    bool hidden = false;       // dot file
    bool noise = false;        // HideRules
    bool statted = false;      // size and mtime are real
    bool locked = false;       // inside an archive: encrypted, no password known yet
    qint64 packed = -1;        // inside an archive: compressed size, -1 unknown
    qint64 btime = kUnknownTime; // creation (birth) time, ms since the epoch; kUnknownTime where the file system has none
    quint32 mode = 0;          // st_mode of what the entry points to (permissions, the Permissions column); 0 unknown
    bool isLink = false;       // a symlink (d_type or lstat), drawn with a link arrow and typed 文件夹快捷方式 for a folder

    bool sameData(const Entry &o) const
    {
        return size == o.size && mtime == o.mtime && isDir == o.isDir && statted == o.statted && locked == o.locked
               && packed == o.packed && btime == o.btime && mode == o.mode && isLink == o.isLink;
    }
};

// every entry of one folder at one moment; immutable once published
struct Store
{
    QString folder;                // cleaned path, or kRecentFolder
    std::vector<Entry> items;
    std::vector<QString> paths;    // full paths, only for recent:/// (its entries live in many folders)

    QString path(quint32 i) const;
};

// what decides the rows: filters and sort
struct ViewParams
{
    bool showHidden = false;
    bool showNoise = false;
    bool dirsOnly = false;
    QString text;
    QString sortKey = QStringLiteral("name"); // name | size | modified | type | created | extension | attributes
    bool ascending = true;
    // grouped while sorted by name: the letter groups lead, so a Chinese name sits with the Latin names of its pinyin
    // initial (sort_filter.rs:106-116, #1403)
    bool nameGroups = false;
    FileFilter type;
    // sorting by size: the folders' sizes worked out so far, by name (Arke sort.rs:680-705 sorted_with_dir_sizes,
    // "missing counts as 0"); null when not sorting by size
    std::shared_ptr<const QHash<QString, qint64>> dirSizes;
};

// the rows the model shows: indices into an immutable Store, filtered and sorted
struct View
{
    std::shared_ptr<const Store> store;
    std::vector<quint32> rows;
    int hidden = 0; // entries hidden by the hidden or noise toggles (the "N hidden, Ctrl+H" hint)

    const Entry &at(int row) const { return store->items[rows[size_t(row)]]; }
    int size() const { return int(rows.size()); }
};
using ViewPtr = std::shared_ptr<const View>;

// one model change and the View the model shows once its signals are out
struct Step
{
    enum Kind : quint8 {
        Swap,    // same rows, same data: no signal
        Reset,   // beginResetModel/endResetModel (empty -> rows, or a fallback)
        Insert,  // beginInsertRows(first, last)
        Remove,  // beginRemoveRows(first, last)
        Layout,  // layoutChanged with VerticalSortHint: same count, new order (QML views rebind visible delegates)
        Changed, // dataChanged(first, last)
    };
    Kind kind = Swap;
    int first = 0;
    int last = -1;
    ViewPtr after;
    bool statOnly = false; // Changed: only sizes and dates moved, so views rebind just those roles
};

// worker -> GUI
struct Update
{
    quint64 session = 0;
    quint64 paramsSeq = 0;  // newest params request this view answers
    const View *base = nullptr; // the View these steps start from (identity only, never dereferenced)
    std::vector<Step> steps;
    QString error;          // "", "not-found", "denied"
    bool listed = false;    // a complete listing (or an inotify diff) is in: emit listed()
    bool loading = true;    // still reading the folder or stat'ing it
    bool idle = false;      // nothing else queued on the worker for this session
    bool changedNames = false; // entries changed on disk: drop the per-row caches
};

// Pure functions: unit tested without threads

// the Entry for a name in a folder, without the size and mtime (isDir from the caller)
Entry makeEntry(const QString &name, bool isDir, const HideRules &rules);
// fills size, mtime and isDir (a symlink by its target) with one statx; path is relative to dirFd (AT_FDCWD: to
// the working directory, or absolute); false when the entry is gone
bool statEntry(Entry &e, const char *path, int dirFd = -100 /* AT_FDCWD */);

// the rows of a store under params; mimes (by store index, may be empty) are needed only for the type sort and
// MIME type filters, mimeFor() fills them lazily
ViewPtr buildView(const std::shared_ptr<const Store> &store, const ViewParams &params, std::vector<QString> &mimes);
// as buildView, when store is prev->store plus entries appended from firstNew on and nothing else changed:
// sorts only the new entries and merges them in
ViewPtr extendView(const ViewPtr &prev, const std::shared_ptr<const Store> &store, quint32 firstNew,
                   const ViewParams &params, std::vector<QString> &mimes);

// the steps from old to next; remap[i] is where old->store entry i is in next->store (-1: gone), empty when the
// stores index the same entries the same way (next's may have more at the end)
std::vector<Step> planSteps(const ViewPtr &old, const ViewPtr &next, const std::vector<qint32> &remap);

// the MIME type name for a file name, by extension only (thread-safe, never touches the disk)
QString mimeForName(const QString &name, bool isDir);

// a whole folder synchronously, entries in directory order, stat'ed (tests, bench)
std::vector<Entry> listFolder(const QString &folder, const HideRules &rules, QString *error, std::vector<QString> *paths = nullptr);

} // namespace erabu
