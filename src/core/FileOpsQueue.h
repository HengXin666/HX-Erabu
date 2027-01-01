// Which copies, moves and deletes wait for one another before they start (Arke crates/app/src/op_queue.rs). Two large
// transfers on one physical drive run one after the other instead of at once; nothing else waits. A job waits for
// another only when they touch the same items (one's sources or targets are the other's, inside them or holding
// them), whatever the setting says, or when both are large transfers sharing a drive while "one job at a time per
// drive" is on (Arke's queue_same_drive, on by default). Deletes, trash, renames and moves within one drive are
// light. A copy, or a move to another drive, is large unless small (64 MiB, counted up to 2000 items), which is
// measured only when it would otherwise wait. A job also waits behind an earlier waiting job it would wait for, so
// the order stays fair. Pausing the queue holds jobs that haven't started; a running job paused on its card holds its
// items but not its drives.
//
// Single-threaded (the GUI thread): enter() takes a ticket, `started(ticket)` says when its job may run, leave() ends
// its turn. Pure of Qt widgets; tests drive it directly
#pragma once

#include "FileJob.h"

#include <QObject>
#include <QStringList>

#include <functional>

namespace erabu {

class FileOpsQueue : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY changed)
public:
    enum class Load { Light, Heavy, Sized };
    struct Claim
    {
        QStringList drives;  // physical drives (device ids) it reads or writes
        QStringList paths;   // its items: sources, where they land, what it makes or removes
        Load load = Load::Light;
    };
    static constexpr qint64 kSmallTransfer = 64LL << 20;
    static constexpr int kSmallTransferItems = 2000;

    explicit FileOpsQueue(QObject *parent = nullptr);

    // the claim of a job (op_queue.rs:103-151): drives by the device of the nearest existing folder
    static Claim claimOf(const JobSpec &spec);
    static QString driveOf(const QString &path);
    // whether copying these is small (op_queue.rs:204-244)
    static bool transferIsSmall(const QStringList &sources);
    // whether two item sets meet: a path the same, inside or holding another
    static bool meets(const QStringList &a, const QStringList &b);

    // a job arrives; `started` follows (at once when nothing is in its way, on a later call otherwise)
    quint64 enter(const Claim &claim);
    quint64 enter(const JobSpec &spec) { return enter(claimOf(spec)); }
    // its turn is over (done, failed or cancelled); a job still waiting is taken out of the line
    void leave(quint64 ticket);
    bool waiting(quint64 ticket) const;
    // 1-based place among the waiting jobs and how many wait (排队中（第 n / m）); 0 when it runs
    int place(quint64 ticket) const;
    int waitingCount() const { return int(m_waiting.size()); }
    bool paused() const { return m_paused; }
    void setPaused(bool paused);
    // paused on its card: holds its items, not its drives (op_queue.rs:498-517)
    void setJobPaused(quint64 ticket, bool paused);
    bool serialize() const { return m_serialize; }
    void setSerialize(bool on);
    // how `small` is asked (tests); default transferIsSmall of the claim's sources
    void setMeasure(std::function<bool(const Claim &)> measure) { m_measure = std::move(measure); }

signals:
    void started(quint64 ticket);
    void changed();

private:
    struct Job
    {
        quint64 ticket;
        Claim claim;
        QStringList sources;
        bool paused = false;
    };
    bool waitsFor(const Claim &me, const Claim &other, bool otherHoldsDrives) const;
    bool mayStart(int pos) const;
    void pump();
    QList<Job> m_waiting;
    QList<Job> m_running;
    quint64 m_next = 0;
    bool m_paused = false;
    bool m_serialize = true;
    bool m_pumping = false;
    std::function<bool(const Claim &)> m_measure;
};

} // namespace erabu
