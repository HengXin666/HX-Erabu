// The worker side of FolderModel: one per model, living in the model's own thread, the single owner of the folder's
// mutable state. It reads the directory in chunks (readdir, then one statx per entry), filters and sorts, follows
// the folder with inotify, and publishes immutable Views with the steps to reach them (see FolderListing.h).
// Without inotify (the user's 1024 instances used up, a watch refused, the folder not there yet) it polls the
// folder once a second instead and tries inotify again on each poll.
// Every public slot is called through a queued invocation from the GUI thread; nothing here is shared.
#pragma once

#include "FolderListing.h"
#include "HideRules.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>

#include <functional>

class QSocketNotifier;
class QTimer;

namespace erabu {

class FolderWorker : public QObject
{
    Q_OBJECT
public:
    using Sink = std::function<void(Update)>; // runs on the worker thread; posts to the GUI

    // pacing, public for tests
    static constexpr int kFirstBatch = 256;     // entries, or kFirstBatchMs, whichever comes first
    static constexpr int kFirstBatchMs = 16;
    static constexpr int kChunkMs = 8;          // one turn of the worker's event loop
    static constexpr int kPaceMs = 50;          // later batches of names
    static constexpr int kStatPaceMs = 150;     // size and date fill-ins
    static constexpr int kFsDelayMs = 50;       // inotify events are coalesced this long
    static constexpr int kFsRelistAbove = 2000; // more changed names than this: list again
    static constexpr int kPollMs = 1000;        // no inotify: look at the folder this often
    static constexpr int kPollStatAll = 2048;   // ... and stat this many entries (sizes, dates) per look, in turn
    static constexpr int kPollHot = 256;        // ... plus up to this many written lately, on every look
    static constexpr qint64 kPollHotMs = 600000; // "lately": a modification date this recent

    // tests: act as if inotify_init1 failed (EMFILE), as when the user's inotify instances are used up
    static void setInotifyAvailable(bool on);

    explicit FolderWorker(Sink sink);
    ~FolderWorker() override;

    void open(quint64 session, const QString &folder, const ViewParams &params, quint64 paramsSeq);
    // entries listed elsewhere (inside an archive): no disk, no watch; called again as more arrive or change
    void show(quint64 session, const QString &folder, std::vector<Entry> items, const ViewParams &params, quint64 paramsSeq,
              bool loading, const QString &error);
    void setParams(quint64 paramsSeq, const ViewParams &params);
    void reload();
    void close();

private:
    enum class Phase { Idle, Names, Stat };

    void schedule();
    void pump();
    bool readNames(qint64 deadlineNs);
    bool statSome(qint64 deadlineNs);
    void finishRelist();
    void publish(bool listed, const std::vector<qint32> &remap = {}, bool rebuild = false, bool changedNames = false);
    void startListing(bool relist);
    void closeDir();
    void watch();
    void unwatch();
    bool watchKernel();
    void poll();
    void pollEntries();
    void onInotify();
    void applyFsChanges();
    void ensureIndex();
    const std::vector<Entry> &items() const;
    std::vector<Entry> &ownItems();

    Sink m_sink;
    HideRules m_rules;
    quint64 m_session = 0;
    QString m_folder;
    bool m_recent = false;
    bool m_external = false;        // show(): the items are given, not read
    bool m_externalLoading = false; // ... and more are coming
    ViewParams m_params;
    quint64 m_paramsSeq = 0;
    bool m_paramsDirty = false;

    // the folder as read so far; only this thread touches it. Once the folder is read they move into the published
    // Store (m_shared) instead of staying here as a second copy, and come back on the next change (ownItems)
    std::vector<Entry> m_items;
    std::vector<QString> m_paths;   // recent:/// only
    bool m_shared = false;
    std::vector<QString> m_mimes;   // lazily, for the type sort and MIME filters
    QHash<QString, quint32> m_index; // name -> item, built for the first inotify diff
    bool m_indexValid = false;
    Phase m_phase = Phase::Idle;
    void *m_dir = nullptr;          // DIR*
    QByteArray m_prefix;            // "folder/" in the file system's encoding
    size_t m_statNext = 0;
    bool m_statChanged = false;     // sizes or dates changed since the last publish
    bool m_relisting = false;       // a full re-read whose result is diffed against what the GUI shows
    QString m_error;

    // what the GUI was last sent
    ViewPtr m_published;
    quint32 m_publishedCount = 0;
    bool m_firstOut = false;
    QElapsedTimer m_clock;
    qint64 m_lastPublishMs = 0;
    bool m_scheduled = false;

    // inotify
    int m_ino = -1;
    int m_wd = -1;
    QString m_watchName; // recent:/// watches the recent file's folder for this name
    QSocketNotifier *m_notifier = nullptr;
    QTimer *m_fsTimer = nullptr;
    QSet<QString> m_pendingNames;
    bool m_pendingRelist = false;
    bool m_rewatch = false; // the watched folder itself went away: watch again after the re-read

    // polling, while there is no inotify watch
    struct Stamp
    {
        bool exists = false;
        quint64 dev = 0, ino = 0;
        qint64 mtimeNs = 0, ctimeNs = 0;
        bool operator==(const Stamp &) const = default;
    };
    Stamp stampNow() const;
    QTimer *m_pollTimer = nullptr;
    Stamp m_stamp;
    size_t m_pollNext = 0;          // the next entry of the turn
    std::vector<quint32> m_hot;     // entries written lately, by index into items()
    bool m_hotStale = true;         // the entries changed since m_hot was found
};

} // namespace erabu
