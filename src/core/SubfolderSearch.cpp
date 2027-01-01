#include "SubfolderSearch.h"

#include "SearchQuery.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QQueue>
#include <QThread>

namespace erabu {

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

quint64 SubfolderSearch::start(const QString &root, bool showHidden, const QString &queryText)
{
    stop();
    const quint64 gen = ++m_gen;
    const SearchQuery query = SearchQuery::parse(queryText);
    if (query.isEmpty() || root.isEmpty()) {
        emit done(gen, false, false);
        return gen;
    }
    auto walk = std::make_shared<Walk>();
    m_walk = walk;
    m_running = true;
    QPointer<SubfolderSearch> self(this);
    const QString base = QDir::cleanPath(root);
    m_thread = QThread::create([self, walk, gen, base, showHidden, query] {
        auto send = [&](QList<SearchHit> &batch) {
            if (batch.isEmpty() || walk->cancel)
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
        bool failed = !QFileInfo(base).isDir() || !QFileInfo(base).isReadable();
        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
        if (showHidden)
            filters |= QDir::Hidden;
        while (!failed && !dirs.isEmpty() && !walk->cancel && count < maxHits) {
            const QString dir = dirs.dequeue();
            const QFileInfoList entries = QDir(dir).entryInfoList(filters, QDir::NoSort);
            const QString location = dir == base ? QString() : dir.mid(base.size() + 1);
            for (const QFileInfo &fi : entries) {
                if (walk->cancel || count >= maxHits)
                    break;
                const bool isDir = fi.isDir();
                // no symbolic link is entered (core/src/search.rs:7-8)
                if (isDir && !fi.isSymLink())
                    dirs.enqueue(fi.absoluteFilePath());
                const QString name = fi.fileName();
                const qint64 modified = fi.lastModified().isValid() ? fi.lastModified().toSecsSinceEpoch() : 0;
                if (!query.matches(name, isDir, isDir ? 0 : fi.size(), modified))
                    continue;
                batch.append({fi.absoluteFilePath(), name, location, isDir, isDir ? 0 : fi.size(), modified});
                ++count;
                if (batch.size() >= 256 || sinceSent.elapsed() > 100) {
                    send(batch);
                    sinceSent.restart();
                }
            }
        }
        send(batch);
        const bool full = count >= maxHits;
        if (!walk->cancel)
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
