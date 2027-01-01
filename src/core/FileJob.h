// File operations that run off the GUI thread: copy, move, trash, delete, rename, new folder / file, and undo.
// A job reports progress, can be cancelled between chunks (the file being written is removed, nothing is left
// half-copied), asks about each name conflict (keep both / overwrite / skip, optionally for all), and returns the
// steps that undo it. Overwritten targets go to the trash first, so undo can bring them back
#pragma once

#include "Conflicts.h"
#include "Trash.h"

#include <QHash>

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QStringList>

#include <atomic>
#include <functional>
#include <mutex>
#include <condition_variable>

namespace erabu {

enum class JobKind { Copy, Move, Trash, Delete, Rename, RenameMany, Mkdir, Touch, Undo };

enum class ConflictChoice { KeepBoth, Overwrite, Skip, Cancel };

struct ConflictAnswer
{
    ConflictChoice choice = ConflictChoice::Skip;
    bool applyToAll = false;
};

// one step of undoing a job, applied in list order. An undo job returns the steps that undo it in turn (redo):
// MoveBack <-> MoveBack, Remove <-> Restore (content went to the trash) or Make (it was empty), Restore <-> TrashAgain
struct UndoOp
{
    enum Kind { MoveBack, Remove, Restore, TrashAgain, Make };
    Kind kind = MoveBack;
    QString from;          // MoveBack: where it is now; Remove, TrashAgain: the item; Make: the path to make
    QString to;            // MoveBack: where it was
    TrashedItem trashed;   // Restore
    bool dir = false;      // Make: a folder (else an empty file)
};

struct JobSpec
{
    JobKind kind = JobKind::Copy;
    QStringList sources;   // Copy, Move, Trash, Delete; Rename: the one item; Touch: a template to fill it from
    QString target;        // Copy, Move: the folder; Rename: the new path; Mkdir, Touch: the wanted path
    QList<UndoOp> undo;    // Undo: the steps
    QStringList targets;   // RenameMany: the new path of each source (swaps and shifts within the batch allowed)
    // Move: target is a new folder to make first (a free name: "新建文件夹 (2)"), one undo with the move (移到新文件夹)
    bool makeTarget = false;
    // Copy, Move: settle every name conflict before anything runs (Arke conflicts.rs settle_with_user): the job scans
    // its destination, asks once with the whole list (FileJob::conflictsFound) and runs with the answers
    bool settleFirst = false;
    // the answers, by target: what a conflict meets that isn't here is kept as both (conflicts.rs:145-156)
    QHash<QString, ConflictChoice> decided;
    bool decidedAll = false;
};

struct JobProgress
{
    qint64 bytesDone = 0;
    qint64 bytesTotal = 0;
    int itemsDone = 0;
    int itemsTotal = 0;
    QString current;       // the file being worked on
};

struct JobError
{
    QString path;
    QString message;
};

struct JobResult
{
    bool cancelled = false;
    QList<JobError> errors;
    QStringList created;   // top-level paths the job made or moved into place (to select them)
    QStringList noTrash;   // Trash: items whose drive has no trash (offer to delete them for good)
    QList<UndoOp> undo;    // empty: nothing to undo
};

struct JobHooks
{
    std::function<ConflictAnswer(const QString &source, const QString &target)> ask; // unset: skip
    std::function<void(const JobProgress &)> progress;
    const std::atomic_bool *cancel = nullptr;
    const std::atomic_bool *pause = nullptr; // while set the job waits before its next chunk or item
};

// runs the job on the calling thread
JobResult runJob(const JobSpec &spec, const JobHooks &hooks = {});

// "name (2).ext" in the same folder: the first free one (".tar.gz" and other double extensions kept whole)
QString freeName(const QString &path);

struct TreeSize
{
    qint64 bytes = 0;
    int files = 0;
    int folders = 0;
};
// the size of these items and everything under them (symlinks not followed); stops early when cancel is set
TreeSize measure(const QStringList &paths, const std::atomic_bool *cancel = nullptr);

// a job on its own thread; signals arrive on the thread that made the FileJob
class FileJob : public QObject
{
    Q_OBJECT
public:
    explicit FileJob(JobSpec spec, QObject *parent = nullptr);
    ~FileJob() override;

    const JobSpec &spec() const { return m_spec; }
    bool running() const { return m_running; }
    void start();
    // stops at the next chunk; a pending conflict question is answered Cancel
    void cancel();
    // holds the job before its next chunk or item, and lets it go on
    void setPaused(bool paused) { m_pause = paused; }
    bool paused() const { return m_pause; }
    // the reply to conflictAsked
    void answer(const ConflictAnswer &a);
    // the reply to conflictsFound: ok false cancels the job before it does anything
    void settle(bool ok, const QHash<QString, ConflictChoice> &decided);

signals:
    void progressed(const erabu::JobProgress &progress);
    void conflictAsked(const QString &source, const QString &target);
    // settleFirst: the names taken in the destination, before anything runs (folders merged, at any depth)
    void conflictsFound(const QList<erabu::Conflict> &conflicts);
    void checking(); // settleFirst: it reads the destination
    void finished(const erabu::JobResult &result);

private:
    JobSpec m_spec;
    QThread *m_thread = nullptr;
    bool m_running = false;
    std::atomic_bool m_cancel{false};
    std::atomic_bool m_pause{false};
    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_answered = false;
    ConflictAnswer m_answer;
    bool m_settled = false;
    bool m_settleOk = false;
    QHash<QString, ConflictChoice> m_decided;
};

} // namespace erabu

Q_DECLARE_METATYPE(erabu::JobProgress)
Q_DECLARE_METATYPE(erabu::JobResult)
