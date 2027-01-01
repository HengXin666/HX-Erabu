#include "FolderWorker.h"

#include "DesktopFiles.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSocketNotifier>
#include <QTimer>

#include <atomic>

#include <dirent.h>
#include <fcntl.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

namespace erabu {

namespace {

DIR *asDir(void *p) { return static_cast<DIR *>(p); }

std::atomic<bool> g_inotify{true};

bool sortsByStat(const ViewParams &p)
{
    return p.sortKey == QLatin1String("size") || p.sortKey == QLatin1String("modified");
}

} // namespace

void FolderWorker::setInotifyAvailable(bool on)
{
    g_inotify.store(on, std::memory_order_relaxed);
}

FolderWorker::FolderWorker(Sink sink) : m_sink(std::move(sink))
{
    m_clock.start();
}

FolderWorker::~FolderWorker()
{
    close();
    if (m_ino >= 0)
        ::close(m_ino);
}

void FolderWorker::schedule()
{
    if (m_scheduled)
        return;
    m_scheduled = true;
    QMetaObject::invokeMethod(this, &FolderWorker::pump, Qt::QueuedConnection);
}

void FolderWorker::open(quint64 session, const QString &folder, const ViewParams &params, quint64 paramsSeq)
{
    close();
    m_session = session;
    m_folder = folder;
    m_recent = folder == QLatin1String(kRecentFolder);
    m_params = params;
    m_paramsSeq = paramsSeq;
    if (m_folder.isEmpty())
        return;
    watch();
    startListing(false);
}

void FolderWorker::show(quint64 session, const QString &folder, std::vector<Entry> items, const ViewParams &params,
                        quint64 paramsSeq, bool loading, const QString &error)
{
    std::vector<qint32> remap;
    if (session != m_session || !m_external) {
        close();
        m_session = session;
        m_folder = folder;
        m_external = true;
    } else if (m_published) {
        // the same folder again: rows keep their place by name, changed ones (a lock gone) are data changes
        QHash<QString, quint32> at;
        at.reserve(qsizetype(items.size()));
        for (quint32 i = 0; i < items.size(); ++i)
            at.insert(items[i].name, i);
        const auto &old = m_published->store->items;
        remap.resize(old.size());
        for (size_t i = 0; i < old.size(); ++i)
            remap[i] = qint32(at.value(old[i].name, quint32(-1)));
        if (remap.empty())
            remap.push_back(-1);
    }
    m_params = params;
    m_paramsSeq = paramsSeq;
    m_items = std::move(items);
    m_paths = {};
    m_shared = false; // new entries: publish() makes a new Store (the last one was handed over whole when idle)
    m_mimes.clear();
    m_error = error;
    m_externalLoading = loading;
    m_phase = Phase::Idle;
    publish(!loading, remap, true, !remap.empty());
}

void FolderWorker::close()
{
    closeDir();
    unwatch();
    m_phase = Phase::Idle;
    m_relisting = false;
    m_paramsDirty = false;
    m_items = {};
    m_paths = {};
    m_shared = false;
    m_mimes = {};
    m_index = {};
    m_indexValid = false;
    m_published.reset();
    m_publishedCount = 0;
    m_folder.clear();
    m_external = false;
    m_externalLoading = false;
}

void FolderWorker::setParams(quint64 paramsSeq, const ViewParams &params)
{
    m_params = params;
    m_paramsSeq = paramsSeq;
    m_paramsDirty = true;
    schedule();
}

void FolderWorker::reload()
{
    if (m_external)
        return; // its owner lists it
    if (!m_folder.isEmpty())
        startListing(m_published != nullptr);
}

void FolderWorker::closeDir()
{
    if (m_dir)
        closedir(asDir(m_dir));
    m_dir = nullptr;
}

void FolderWorker::startListing(bool relist)
{
    closeDir();
    m_items.clear();
    m_paths.clear();
    m_shared = false;
    m_mimes.clear();
    m_index.clear();
    m_indexValid = false;
    m_error.clear();
    m_statNext = 0;
    m_pollNext = 0;
    m_hotStale = true;
    m_statChanged = false;
    m_relisting = relist;
    if (!relist) {
        m_published.reset();
        m_publishedCount = 0;
        m_firstOut = false;
    }
    m_clock.restart();
    m_lastPublishMs = 0;

    if (m_recent) {
        m_items = listFolder(m_folder, m_rules, &m_error, &m_paths);
        m_phase = Phase::Idle;
        if (relist)
            finishRelist();
        else
            publish(true, {}, true);
        return;
    }
    const QByteArray native = QFile::encodeName(m_folder);
    m_dir = opendir(native.constData());
    if (!m_dir) {
        m_error = errno == EACCES || errno == EPERM ? QStringLiteral("denied") : QStringLiteral("not-found");
        m_phase = Phase::Idle;
        if (relist)
            finishRelist();
        else
            publish(true, {}, true);
        return;
    }
    m_prefix = native.endsWith('/') ? native : native + '/';
    m_phase = Phase::Names;
    schedule();
}

// one chunk of readdir: names, the natural sort key, d_type; a stat only where d_type does not say if it is a folder
bool FolderWorker::readNames(qint64 deadlineNs)
{
    DIR *d = asDir(m_dir);
    const int fd = dirfd(d);
    int n = 0;
    while (true) {
        if (!m_firstOut && !m_relisting && m_items.size() >= size_t(kFirstBatch))
            return false; // the first screenful goes out now
        if ((++n & 63) == 0 && m_clock.nsecsElapsed() > deadlineNs)
            return false;
        errno = 0;
        const dirent *de = readdir(d);
        if (!de)
            return true;
        const char *name = de->d_name;
        if (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0)))
            continue;
        Entry e = makeEntry(QFile::decodeName(name), de->d_type == DT_DIR, m_rules);
        e.isLink = de->d_type == DT_LNK;
        if (de->d_type == DT_LNK || de->d_type == DT_UNKNOWN)
            statEntry(e, name, fd);
        m_items.push_back(std::move(e));
    }
}

// one chunk of statx, relative to the open folder
bool FolderWorker::statSome(qint64 deadlineNs)
{
    const int fd = m_dir ? dirfd(asDir(m_dir)) : AT_FDCWD;
    int n = 0;
    for (; m_statNext < m_items.size(); ++m_statNext) {
        if ((++n & 31) == 0 && m_clock.nsecsElapsed() > deadlineNs)
            return false;
        Entry &e = m_items[m_statNext];
        if (e.statted)
            continue;
        const QByteArray native = QFile::encodeName(e.name);
        statEntry(e, fd == AT_FDCWD ? (m_prefix + native).constData() : native.constData(), fd);
        m_statChanged = true;
    }
    return true;
}

void FolderWorker::pump()
{
    m_scheduled = false;
    if (m_folder.isEmpty())
        return;
    const qint64 deadline = m_clock.nsecsElapsed() + qint64(kChunkMs) * 1000000;
    bool namesDone = false;
    bool statDone = false;
    if (m_phase == Phase::Names) {
        namesDone = readNames(deadline);
        if (namesDone) {
            m_phase = Phase::Stat;
            m_statNext = 0;
        }
    } else if (m_phase == Phase::Stat) {
        statDone = statSome(deadline);
        if (statDone) {
            closeDir();
            m_phase = Phase::Idle;
        }
    }
    const qint64 now = m_clock.elapsed();

    if (m_relisting) {
        if (m_phase == Phase::Idle) {
            finishRelist();
        } else if (m_paramsDirty && m_published) {
            // a new sort or filter during a re-read: apply it to what the GUI shows now
            std::vector<QString> mimes;
            const ViewPtr v = buildView(m_published->store, m_params, mimes);
            Update u;
            u.session = m_session;
            u.paramsSeq = m_paramsSeq;
            u.base = m_published.get();
            u.steps = planSteps(m_published, v, {});
            u.error = m_error;
            m_published = v;
            m_paramsDirty = false;
            m_sink(std::move(u));
        }
    } else if (statDone) {
        publish(true);
    } else if (m_phase == Phase::Names) {
        const bool first = !m_firstOut && (m_items.size() >= size_t(kFirstBatch) || now >= kFirstBatchMs);
        const bool paced = m_firstOut && now - m_lastPublishMs >= kPaceMs;
        if (first || paced || m_paramsDirty)
            publish(false);
    } else if (m_phase == Phase::Stat) {
        if (namesDone || m_paramsDirty || now - m_lastPublishMs >= kStatPaceMs)
            publish(false);
    } else if (m_paramsDirty) {
        publish(false);
    }
    if (m_phase != Phase::Idle)
        schedule();
}

const std::vector<Entry> &FolderWorker::items() const
{
    return m_shared ? m_published->store->items : m_items;
}

std::vector<Entry> &FolderWorker::ownItems()
{
    if (m_shared) {
        m_items = m_published->store->items;
        m_paths = m_published->store->paths;
        m_shared = false;
    }
    return m_items;
}

void FolderWorker::publish(bool listed, const std::vector<qint32> &remap, bool rebuild, bool changedNames)
{
    const quint32 count = quint32(items().size());
    std::shared_ptr<const Store> store;
    if (m_shared) {
        store = m_published->store; // the entries did not change, only the params
    } else {
        auto s = std::make_shared<Store>();
        s->folder = m_folder;
        if (m_phase == Phase::Idle && !m_relisting) {
            // read: the published Store becomes the only copy (100k entries are 7 MB), without the growth slack
            m_items.shrink_to_fit();
            s->items = std::exchange(m_items, {});
            s->paths = std::exchange(m_paths, {});
            m_shared = true;
        } else {
            s->items = m_items;
            s->paths = m_paths;
        }
        store = std::move(s);
    }
    const bool full = rebuild || m_paramsDirty || !remap.empty() || !m_published
                      || (m_statChanged && sortsByStat(m_params));
    ViewPtr v = full ? buildView(store, m_params, m_mimes)
                     : extendView(m_published, store, m_publishedCount, m_params, m_mimes);
    Update u;
    u.session = m_session;
    u.paramsSeq = m_paramsSeq;
    u.base = m_published.get();
    u.steps = planSteps(m_published, v, remap);
    u.error = m_error;
    u.listed = listed;
    u.loading = m_phase != Phase::Idle || m_relisting || m_externalLoading;
    u.idle = m_phase == Phase::Idle && !m_relisting && !m_externalLoading && m_pendingNames.isEmpty() && !m_pendingRelist;
    u.changedNames = changedNames;
    m_published = std::move(v);
    m_publishedCount = count;
    m_hotStale = true;
    m_paramsDirty = false;
    m_statChanged = false;
    m_firstOut = true;
    m_lastPublishMs = m_clock.elapsed();
    m_sink(std::move(u));
}

void FolderWorker::finishRelist()
{
    std::vector<qint32> remap;
    if (m_published) {
        const auto &old = m_published->store->items;
        QHash<QString, quint32> at;
        at.reserve(qsizetype(m_items.size()));
        for (quint32 i = 0; i < m_items.size(); ++i)
            at.insert(m_recent ? m_paths[i] : m_items[i].name, i);
        remap.resize(old.size());
        for (size_t i = 0; i < old.size(); ++i)
            remap[i] = qint32(at.value(m_recent ? m_published->store->paths[i] : old[i].name, quint32(-1)));
        if (remap.empty())
            remap.push_back(-1); // non-empty: "not the same store" (an empty old store has no entry to map)
    }
    m_relisting = false;
    publish(true, remap, true, true);
}

void FolderWorker::watch()
{
    if (!m_fsTimer) {
        m_fsTimer = new QTimer(this);
        m_fsTimer->setSingleShot(true);
        m_fsTimer->setInterval(kFsDelayMs);
        connect(m_fsTimer, &QTimer::timeout, this, &FolderWorker::applyFsChanges);
    }
    if (watchKernel()) {
        if (m_pollTimer)
            m_pollTimer->stop();
        return;
    }
    // No inotify for this folder. Seen on the owner's machine: inotify_init1 failed with EMFILE while other programs
    // held most of the user's 1024 instances, and the model then never followed the disk. Poll instead
    m_stamp = stampNow();
    if (!m_pollTimer) {
        m_pollTimer = new QTimer(this);
        m_pollTimer->setInterval(kPollMs);
        connect(m_pollTimer, &QTimer::timeout, this, &FolderWorker::poll);
    }
    m_pollTimer->start();
}

// an inotify watch on the folder (recent:///: on the folder of the recent file); false when there is none
bool FolderWorker::watchKernel()
{
    if (m_ino < 0) {
        if (!g_inotify.load(std::memory_order_relaxed))
            return false;
        m_ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (m_ino < 0)
            return false;
        m_notifier = new QSocketNotifier(m_ino, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, &FolderWorker::onInotify);
    }
    QString path = m_folder;
    uint32_t mask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB | IN_CLOSE_WRITE | IN_DELETE_SELF
                    | IN_MOVE_SELF | IN_ONLYDIR | IN_EXCL_UNLINK;
    if (m_recent) {
        const QFileInfo rf(recentFile());
        path = rf.absolutePath();
        m_watchName = rf.fileName();
        mask = IN_CREATE | IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE | IN_ONLYDIR;
    }
    m_wd = inotify_add_watch(m_ino, QFile::encodeName(path).constData(), mask);
    return m_wd >= 0;
}

void FolderWorker::unwatch()
{
    if (m_wd >= 0 && m_ino >= 0)
        inotify_rm_watch(m_ino, m_wd);
    m_wd = -1;
    m_watchName.clear();
    m_pendingNames.clear();
    m_pendingRelist = false;
    m_rewatch = false;
    if (m_fsTimer)
        m_fsTimer->stop();
    if (m_pollTimer)
        m_pollTimer->stop();
}

FolderWorker::Stamp FolderWorker::stampNow() const
{
    Stamp s;
    struct statx sx;
    const QByteArray path = QFile::encodeName(m_recent ? recentFile() : m_folder);
    if (statx(AT_FDCWD, path.constData(), AT_STATX_DONT_SYNC, STATX_INO | STATX_MTIME | STATX_CTIME, &sx) != 0)
        return s;
    s.exists = true;
    s.dev = (quint64(sx.stx_dev_major) << 32) | sx.stx_dev_minor;
    s.ino = sx.stx_ino;
    s.mtimeNs = qint64(sx.stx_mtime.tv_sec) * 1000000000 + sx.stx_mtime.tv_nsec;
    s.ctimeNs = qint64(sx.stx_ctime.tv_sec) * 1000000000 + sx.stx_ctime.tv_nsec;
    return s;
}

// one look at the folder while there is no inotify watch: a new date on the folder (a name added, removed or
// renamed; the folder gone or back) re-reads it; else the entries whose size or date moved (pollEntries)
void FolderWorker::poll()
{
    if (m_folder.isEmpty()) {
        m_pollTimer->stop();
        return;
    }
    const bool kernel = watchKernel(); // instances freed, or the folder exists again: inotify from here on
    const Stamp now = stampNow();
    if (!(now == m_stamp)) {
        m_stamp = now;
        m_pendingRelist = true;
    } else if (!m_recent && m_phase == Phase::Idle && !m_relisting) {
        pollEntries();
    }
    if (kernel)
        m_pollTimer->stop();
    if ((m_pendingRelist || !m_pendingNames.isEmpty()) && !m_fsTimer->isActive())
        m_fsTimer->start();
}

// A file written in place changes its own size and date, not the folder's. Up to kPollStatAll entries: all of them on
// every look. Above: the next kPollStatAll in turn, so each entry is looked at within n / kPollStatAll looks (100k:
// about 50 s), plus the ones written in the last kPollHotMs on every look (a download or a log growing), so the
// cost of a look stays at most kPollStatAll + kPollHot statx calls
void FolderWorker::pollEntries()
{
    const std::vector<Entry> &all = items();
    const size_t n = all.size();
    const auto look = [&](size_t i) {
        const Entry &e = all[i];
        Entry probe = e;
        if (!statEntry(probe, (m_prefix + QFile::encodeName(e.name)).constData()) || !probe.sameData(e))
            m_pendingNames.insert(e.name);
    };
    if (n <= size_t(kPollStatAll)) {
        for (size_t i = 0; i < n; ++i)
            look(i);
        return;
    }
    if (m_pollNext >= n)
        m_pollNext = 0;
    if (m_hotStale || m_pollNext == 0) {
        m_hot.clear();
        const qint64 since = QDateTime::currentMSecsSinceEpoch() - kPollHotMs;
        for (quint32 i = 0; i < n && m_hot.size() < size_t(kPollHot); ++i) {
            if (all[i].mtime >= since)
                m_hot.push_back(i);
        }
        m_hotStale = false;
    }
    for (const quint32 i : m_hot)
        look(i);
    for (const size_t end = std::min(n, m_pollNext + kPollStatAll); m_pollNext < end; ++m_pollNext)
        look(m_pollNext);
}

void FolderWorker::onInotify()
{
    alignas(inotify_event) char buf[16384];
    while (true) {
        const ssize_t len = ::read(m_ino, buf, sizeof buf);
        if (len <= 0)
            break;
        for (char *p = buf; p < buf + len;) {
            const auto *ev = reinterpret_cast<const inotify_event *>(p);
            p += sizeof(inotify_event) + ev->len;
            if (ev->mask & IN_Q_OVERFLOW) {
                m_pendingRelist = true;
                continue;
            }
            if (m_wd < 0 || ev->wd != m_wd)
                continue; // a folder we left
            if (ev->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED | IN_UNMOUNT)) {
                m_pendingRelist = true;
                m_rewatch = true; // the watch is gone or follows the folder elsewhere
                continue;
            }
            if (ev->len == 0)
                continue;
            const QString name = QFile::decodeName(ev->name);
            if (m_recent) {
                if (name == m_watchName)
                    m_pendingRelist = true;
                continue;
            }
            m_pendingNames.insert(name);
        }
    }
    if (m_pendingNames.size() > kFsRelistAbove)
        m_pendingRelist = true;
    if ((m_pendingRelist || !m_pendingNames.isEmpty()) && m_fsTimer && !m_fsTimer->isActive())
        m_fsTimer->start();
}

void FolderWorker::ensureIndex()
{
    if (m_indexValid)
        return;
    const std::vector<Entry> &all = items();
    m_index.clear();
    m_index.reserve(qsizetype(all.size()));
    for (quint32 i = 0; i < all.size(); ++i)
        m_index.insert(all[i].name, i);
    m_indexValid = true;
}

// inotify names -> one statx each -> entries changed in place, appended or removed -> one publish with the remap
void FolderWorker::applyFsChanges()
{
    if (m_folder.isEmpty())
        return;
    if (m_phase != Phase::Idle || m_relisting) {
        m_fsTimer->start(); // after the listing in progress
        return;
    }
    if (m_pendingRelist) {
        m_pendingRelist = false;
        m_pendingNames.clear();
        if (std::exchange(m_rewatch, false)) {
            // watch the path again: polls while the folder is not there, so it is seen when it comes back
            if (m_wd >= 0 && m_ino >= 0)
                inotify_rm_watch(m_ino, m_wd);
            m_wd = -1;
            watch();
        }
        startListing(m_published != nullptr);
        return;
    }
    const QSet<QString> names = std::exchange(m_pendingNames, {});
    ensureIndex();
    // what changed, read against the published entries; they are copied back for writing only when something did
    struct Change
    {
        Entry probe;
        qint64 at;  // the entry's index, -1 for a new name
        bool exists;
    };
    std::vector<Change> todo;
    {
        const std::vector<Entry> &cur = items();
        for (const QString &name : names) {
            Entry probe = makeEntry(name, false, m_rules);
            const QByteArray native = m_prefix + QFile::encodeName(name);
            struct statx lx;
            probe.isLink = statx(AT_FDCWD, native.constData(), AT_STATX_DONT_SYNC | AT_SYMLINK_NOFOLLOW, STATX_TYPE, &lx) == 0
                           && S_ISLNK(lx.stx_mode);
            const bool exists = statEntry(probe, native.constData());
            const auto it = m_index.constFind(name);
            const qint64 at = it == m_index.cend() ? -1 : qint64(*it);
            if (exists ? at < 0 || !cur[size_t(at)].sameData(probe) : at >= 0)
                todo.push_back({std::move(probe), at, exists});
        }
    }
    if (todo.empty())
        return;
    ownItems();
    const size_t before = m_items.size();
    std::vector<char> gone(before, 0);
    bool removed = false;
    for (Change &c : todo) {
        if (c.exists && c.at >= 0) {
            Entry &e = m_items[size_t(c.at)];
            e.size = c.probe.size;
            e.mtime = c.probe.mtime;
            e.isDir = c.probe.isDir;
            e.statted = true;
            if (size_t(c.at) < m_mimes.size())
                m_mimes[size_t(c.at)].clear();
        } else if (c.exists) {
            m_index.insert(c.probe.name, quint32(m_items.size()));
            m_items.push_back(std::move(c.probe));
        } else {
            gone[size_t(c.at)] = 1;
            removed = true;
        }
    }
    std::vector<qint32> remap;
    if (removed) {
        remap.assign(m_publishedCount, -1);
        std::vector<Entry> kept;
        std::vector<QString> keptMimes;
        kept.reserve(m_items.size());
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (i < before && gone[i])
                continue;
            if (i < remap.size())
                remap[i] = qint32(kept.size());
            if (i < m_mimes.size()) {
                keptMimes.resize(kept.size());
                keptMimes.push_back(m_mimes[i]);
            }
            kept.push_back(std::move(m_items[i]));
        }
        m_items = std::move(kept);
        m_mimes = std::move(keptMimes);
        m_indexValid = false;
    }
    publish(true, remap, true, true);
}

} // namespace erabu
