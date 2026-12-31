// ArchiveMarker: "this file holds an archive" for a file manager. One low-priority worker thread runs a bounded
// Quick detection per requested file (no volume lookup, no full scan) and reports the files that hold an archive
// under another face. Cached by path + size + mtime; marks go out in batches. Idle = a thread blocked on a condition.
#include "Internal.h"

#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QMutex>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>

#include <deque>

namespace erabu::archive {

namespace {

struct Stamp {
    qint64 size = -1;
    qint64 mtime = 0;
    bool operator==(const Stamp &o) const { return size == o.size && mtime == o.mtime; }
};

Stamp stampOf(const QFileInfo &fi)
{
    return {fi.size(), fi.lastModified().toMSecsSinceEpoch()};
}

// Names that already say "archive": the icon comes from the name, a marker adds nothing
bool nameSaysArchive(const QString &fileName)
{
    return guessFromName(fileName) != Format::Unknown;
}

constexpr int kCacheMax = 20000;

} // namespace

struct ArchiveMarker::Private {
    ArchiveMarker *q = nullptr;
    mutable QMutex mutex;
    QWaitCondition wake;
    std::deque<QString> queue;
    QSet<QString> queued;
    struct Cached {
        Stamp stamp;
        ArchiveMark mark;
    };
    QHash<QString, Cached> cache;
    QList<ArchiveMark> outbox;
    bool flushPosted = false;
    bool busy = false;
    bool stop = false;
    qint64 budget = 1024 * 1024;
    QThread *thread = nullptr;

    void run();
    void post();
};

void ArchiveMarker::Private::post()
{
    // under mutex: one flush in flight at a time, at most ~10/s
    if (flushPosted)
        return;
    flushPosted = true;
    QPointer<ArchiveMarker> self(q);
    QMetaObject::invokeMethod(q, [self] {
        if (!self)
            return;
        QTimer::singleShot(100, self, [self] {
            if (!self)
                return;
            Private *d = self->d.get();
            QList<ArchiveMark> batch;
            bool idle;
            {
                QMutexLocker lock(&d->mutex);
                batch.swap(d->outbox);
                d->flushPosted = false;
                idle = d->queue.empty() && !d->busy;
            }
            if (!batch.isEmpty())
                Q_EMIT self->marked(batch);
            if (idle)
                Q_EMIT self->idle();
        });
    }, Qt::QueuedConnection);
}

void ArchiveMarker::Private::run()
{
    detail::lowerThreadPriority();
    for (;;) {
        QString path;
        qint64 budgetNow;
        {
            QMutexLocker lock(&mutex);
            while (queue.empty() && !stop)
                wake.wait(&mutex);
            if (stop)
                return;
            path = queue.front();
            queue.pop_front();
            queued.remove(path);
            busy = true;
            budgetNow = budget;
        }
        const QFileInfo fi(path);
        const Stamp st = stampOf(fi);
        DetectOptions opt;
        opt.depth = DetectDepth::Quick;
        opt.volumes = false;
        const Detection det = detail::detectImpl(path, opt, budgetNow);
        ArchiveMark mark;
        mark.path = path;
        if (det.isArchive() && det.disguise != Disguise::None) {
            mark.format = det.format;
            mark.disguise = det.disguise;
            mark.carrierMime = det.carrierMime;
            mark.description = det.description;
            static const QRegularExpression part(QStringLiteral("(\\.\\d{3}|part\\d+\\.[^.]+|\\.[rz]\\d\\d)$"),
                                                 QRegularExpression::CaseInsensitiveOption);
            mark.volume = part.match(fi.fileName()).hasMatch();
        }
        QMutexLocker lock(&mutex);
        busy = false;
        if (cache.size() >= kCacheMax)
            cache.clear();
        cache.insert(path, {st, mark});
        if (mark.format != Format::Unknown)
            outbox.append(mark);
        post();
    }
}

ArchiveMarker::ArchiveMarker(QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    qRegisterMetaType<ArchiveMark>();
    qRegisterMetaType<QList<ArchiveMark>>();
    d->q = this;
    Private *p = d.get();
    d->thread = QThread::create([p] { p->run(); });
    d->thread->setObjectName(QStringLiteral("hx-erabu-archive-marker"));
    d->thread->start(QThread::IdlePriority);
}

ArchiveMarker::~ArchiveMarker()
{
    {
        QMutexLocker lock(&d->mutex);
        d->stop = true;
        d->queue.clear();
        d->queued.clear();
        d->wake.wakeAll();
    }
    d->thread->wait();
    delete d->thread;
}

void ArchiveMarker::request(const QStringList &paths)
{
    bool any = false;
    QList<ArchiveMark> hits;
    QMutexLocker lock(&d->mutex);
    for (const QString &raw : paths) {
        const QFileInfo fi(raw);
        if (!fi.isFile() || fi.size() < 64 || nameSaysArchive(fi.fileName()))
            continue;
        const QString path = fi.absoluteFilePath();
        if (auto it = d->cache.constFind(path); it != d->cache.cend() && it->stamp == stampOf(fi)) {
            if (it->mark.format != Format::Unknown)
                hits.append(it->mark);
            continue;
        }
        if (d->queued.contains(path))
            continue;
        d->queue.push_back(path);
        d->queued.insert(path);
        any = true;
    }
    d->outbox += hits;
    if (any)
        d->wake.wakeAll();
    d->post(); // cached marks and the idle signal go out the same way as fresh ones
}

void ArchiveMarker::clearQueue()
{
    QMutexLocker lock(&d->mutex);
    d->queue.clear();
    d->queued.clear();
}

std::optional<ArchiveMark> ArchiveMarker::cached(const QString &path) const
{
    const QFileInfo fi(path);
    QMutexLocker lock(&d->mutex);
    auto it = d->cache.constFind(fi.absoluteFilePath());
    if (it == d->cache.cend() || !(it->stamp == stampOf(fi)))
        return std::nullopt;
    return it->mark;
}

int ArchiveMarker::pending() const
{
    QMutexLocker lock(&d->mutex);
    return int(d->queue.size()) + (d->busy ? 1 : 0);
}

void ArchiveMarker::setScanBudget(qint64 bytes)
{
    QMutexLocker lock(&d->mutex);
    d->budget = std::max<qint64>(0, bytes);
}

} // namespace erabu::archive
