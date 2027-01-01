#include "SubfolderSearch.h"

#include "SearchQuery.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QQueue>
#include <QThread>

namespace erabu {

namespace {
std::atomic<int> s_live{0};
std::atomic<int> s_entryDelayUs{0};
} // namespace

int SubfolderSearch::liveWalks()
{
    return s_live.load();
}

void SubfolderSearch::setEntryDelayForTests(int microseconds)
{
    s_entryDelayUs = microseconds;
}

struct SubfolderSearch::Walk
{
    std::atomic<bool> cancel{false};
};

SubfolderSearch::SubfolderSearch(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<erabu::SearchHit>();
    qRegisterMetaType<QList<erabu::SearchHit>>();
}

SubfolderSearch::~SubfolderSearch()
{
    // the owner is going away (a closed window, the app quitting): give the walker a moment to see `cancel`, so no
    // thread outlives the QCoreApplication; a walk stuck on a slow mount is still left to finish on its own
    QThread *t = m_thread;
    if (m_walk)
        m_walk->cancel = true;
    if (t && !t->isFinished())
        t->wait(500);
    stop();
}

void SubfolderSearch::stop()
{
    if (m_walk)
        m_walk->cancel = true;
    m_walk.reset();
    if (m_thread) {
        // the walker checks `cancel` between entries; it is left to finish and delete itself
        if (m_thread->isFinished())
            m_thread->deleteLater();
        else
            QObject::connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
        m_thread = nullptr;
    }
    m_running = false;
}

quint64 SubfolderSearch::start(const QString &root, bool showHidden, const QString &queryText, bool similar)
{
    stop();
    const quint64 gen = ++m_gen;
    const SearchQuery query = SearchQuery::parse(queryText);
    if (query.isEmpty() || root.isEmpty() || (similar && !query.hasSimilar())) {
        emit done(gen, false, false);
        return gen;
    }
    auto walk = std::make_shared<Walk>();
    m_walk = walk;
    m_running = true;
    QPointer<SubfolderSearch> self(this);
    const QString base = QDir::cleanPath(root);
    ++s_live;
    m_thread = QThread::create([self, walk, gen, base, showHidden, query, similar] {
        struct Live { ~Live() { --s_live; } } live;
        auto send = [&](QList<SearchHit> &batch) {
            if (batch.isEmpty() || walk->cancel || !QCoreApplication::instance())
                return;
            QList<SearchHit> out;
            out.swap(batch);
            QMetaObject::invokeMethod(
                QCoreApplication::instance(), [self, gen, out] { if (self && self->m_gen == gen) emit self->found(gen, out); }, Qt::QueuedConnection);
        };
        QQueue<QString> dirs;
        dirs.enqueue(base);
        QList<SearchHit> batch;
        QElapsedTimer sinceSent;
        sinceSent.start();
        int count = 0;
        // a slow mount (sshfs, smb, a sleeping disk) can take seconds per call: `cancel` is checked before every call
        // that touches the disk (opening a folder, each entry read, each stat), so a closed search or window stops at
        // the next one instead of walking on (cancelled() is what tests count)
        auto cancelled = [&] { return walk->cancel.load(std::memory_order_relaxed); };
        bool failed = false;
        if (!cancelled()) {
            const QFileInfo rootInfo(base);
            failed = !rootInfo.isDir() || !rootInfo.isReadable();
        }
        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
        if (showHidden)
            filters |= QDir::Hidden;
        while (!failed && !dirs.isEmpty() && !cancelled() && count < maxHits) {
            const QString dir = dirs.dequeue();
            const QString location = dir == base ? QString() : dir.mid(base.size() + 1);
            // entry by entry rather than entryInfoList(), which reads (and stats) the whole folder before returning
            QDirIterator it(dir, filters);
            while (!cancelled() && count < maxHits && it.hasNext()) {
                it.next();
                if (const int us = s_entryDelayUs.load(std::memory_order_relaxed))
                    QThread::usleep(us);
                if (cancelled())
                    break;
                const QFileInfo fi = it.fileInfo();
                const QString name = fi.fileName();
                const bool isDir = fi.isDir();
                // no symbolic link is entered (core/src/search.rs:7-8)
                if (isDir && !fi.isSymLink())
                    dirs.enqueue(fi.absoluteFilePath());
                if (!(similar ? query.similarMatches(name) : query.nameMatches(name)) || cancelled())
                    continue; // the name decides first: no stat for the size and date of a name that does not match
                const qint64 size = isDir ? 0 : fi.size();
                const qint64 modified = fi.lastModified().isValid() ? fi.lastModified().toSecsSinceEpoch() : 0;
                if (!query.accepts(name, isDir, size, modified))
                    continue;
                batch.append({fi.absoluteFilePath(), name, location, isDir, size, modified});
                ++count;
                if (batch.size() >= 256 || sinceSent.elapsed() > 100) {
                    send(batch);
                    sinceSent.restart();
                }
            }
        }
        send(batch);
        const bool full = count >= maxHits;
        if (!walk->cancel && QCoreApplication::instance())
            QMetaObject::invokeMethod(
                QCoreApplication::instance(), [self, gen, full, failed] { if (self) self->finish(gen, full, failed); }, Qt::QueuedConnection);
    });
    m_thread->setObjectName(QStringLiteral("erabu-search"));
    m_thread->start(QThread::LowPriority);
    return gen;
}

void SubfolderSearch::finish(quint64 gen, bool full, bool failed)
{
    if (gen != m_gen)
        return;
    m_running = false;
    if (m_thread) {
        if (m_thread->isFinished())
            m_thread->deleteLater();
        else
            QObject::connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
        m_thread = nullptr;
    }
    m_walk.reset();
    emit done(gen, full, failed);
}

} // namespace erabu
