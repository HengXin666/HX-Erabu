// Folder sizes for the Size column, the selection's total and the status row, as Arke works them out
// (crates/app/src/explorer/sizes.rs, crates/core/src/dirsize.rs):
//   - walked one by one on a background thread at idle priority, only for the folders asked for (the ones on screen,
//     the selected ones, all of them while sorted by size), and only on local disks (a network mount is never walked);
//   - everything below a folder, file sizes summed; links are not followed (dirsize.rs dir_size_with: a stack of
//     paths, so one folder is open at a time);
//   - the results go into one cache every FolderSizes shares (Arke's SharedSizes): the same folder in another pane
//     shows its size at once. A size is reused while the folder's modified time is unchanged and for as long as its
//     walk took (Arke's trusted_until where the volume's changes are not followed); after that the old value shows,
//     marked not fresh, while it is walked again. refresh() (F5) forgets them all.
// One FolderSizes per list (each pane has its own); nothing runs while nothing is asked, so it adds no idle CPU.
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QThread>

#include <atomic>
#include <memory>

namespace erabu {

class FolderSizes : public QObject
{
    Q_OBJECT
public:
    struct Size
    {
        enum State { Unknown, Computing, Known };
        State state = Unknown;
        qint64 bytes = 0;
        qint64 files = 0;
        bool fresh = false;   // false: an older value shown while walked again
        bool partial = false; // some subfolder could not be read
    };

    explicit FolderSizes(QObject *parent = nullptr);
    ~FolderSizes() override;

    // what is known of `path` now; never starts a walk
    Size size(const QString &path) const;
    // the folders (path, modified time as listed) to walk next, in this order, leaving out the ones known and still
    // trusted; replaces what was queued and not started. The caller asks only where walkable()
    void want(const QList<QPair<QString, qint64>> &folders);
    bool busy() const;
    // stop walking and forget what was queued (the folder changed)
    void cancel();
    // F5: every cached size is walked again when next asked
    static void refresh();
    // the walk itself, synchronous (tests, and the worker): the size below `path`
    static Size walk(const QString &path, const std::atomic_bool *stop = nullptr);
    // whether folders here are walked at all (not on a network mount)
    static bool walkable(const QString &path);
    // tests: drop the shared cache
    static void clearCache();

signals:
    void sized(const QString &path);
    void queued(); // the set of folders waiting changed: their rows show "…" or a value not fresh

private:
    void next();

    class Runner;
    QThread m_thread;
    Runner *m_runner = nullptr;
    QStringList m_queue;      // in the order asked
    QSet<QString> m_queued;   // the same, to look up (size() runs for every cell drawn)
    QString m_running;
    std::shared_ptr<std::atomic_bool> m_stop;
};

} // namespace erabu
