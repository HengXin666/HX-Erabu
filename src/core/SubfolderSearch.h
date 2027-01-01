// The search below a folder (Arke's "Subfolders" scope, core/src/search.rs:5-38): a walker thread goes breadth first
// from the root, does not enter symbolic links (cycles), skips hidden items unless they are shown, and hands on what
// the query matches (SearchQuery: every name term as typed, and the filters) in batches, at most maxHits
// (search.rs:63 MAX_HITS). Every start() bumps the generation; hits of an older one are dropped, so typing never
// shows a stale result. stop() ends the walk (the thread is joined off the caller's thread)
#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include <atomic>
#include <memory>

class QThread;

namespace erabu {

struct SearchHit
{
    QString path;
    QString name;
    QString location; // the folder it is in, below the root ("" for the root itself)
    bool isDir = false;
    qint64 size = 0;
    qint64 modified = 0; // Unix seconds
};

class SubfolderSearch : public QObject
{
    Q_OBJECT
public:
    explicit SubfolderSearch(QObject *parent = nullptr);
    ~SubfolderSearch() override;

    static constexpr int maxHits = 5000;

    // walks `root` for `query` (SearchQuery syntax); an empty query walks nothing. `similar`: the names that only
    // match fuzzily instead (SearchQuery::similarMatches, Arke's "相近结果")
    quint64 start(const QString &root, bool showHidden, const QString &query, bool similar = false);
    void stop();
    bool running() const { return m_running; }
    quint64 generation() const { return m_gen; }

    // walker threads still running, of every SubfolderSearch (a stopped walk counts until its thread sees `cancel`)
    static int liveWalks();
    // tests: every entry read takes this long, as on a slow mount
    static void setEntryDelayForTests(int microseconds);

signals:
    void found(quint64 generation, const QList<erabu::SearchHit> &hits);
    // the walk is over: `full` when it reached maxHits, `failed` when the root could not be read
    void done(quint64 generation, bool full, bool failed);

private:
    struct Walk;
    void finish(quint64 gen, bool full, bool failed);

    std::shared_ptr<Walk> m_walk;
    QThread *m_thread = nullptr;
    quint64 m_gen = 0;
    bool m_running = false;
};

} // namespace erabu

Q_DECLARE_METATYPE(erabu::SearchHit)
