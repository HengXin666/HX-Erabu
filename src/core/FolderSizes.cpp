#include "FolderSizes.h"

#include "Mounts.h"

#include <QDateTime>
#include <QFile>
#include <QMutex>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <vector>

namespace erabu {

namespace {

// sizes.rs:68-103 Known: a size, the folder's modified time then, and until when it is used without walking again
struct Known
{
    qint64 bytes = 0;
    qint64 files = 0;
    bool partial = false;
    qint64 mtime = 0;
    qint64 until = 0;   // ms since the epoch
    quint64 generation = 0;
};

QMutex g_lock;
QHash<QString, Known> g_cache;
quint64 g_generation = 1;
constexpr qsizetype kCacheMax = 100000; // sizes.rs:66 CACHE_MAX

// the lowest I/O priority for the walking thread (sizes.rs: "at lowest CPU and I/O priority")
void idleIo()
{
#ifdef SYS_ioprio_set
    constexpr int whoProcess = 1, classIdle = 3, classShift = 13;
    syscall(SYS_ioprio_set, whoProcess, 0, classIdle << classShift);
#endif
}

} // namespace

class FolderSizes::Runner : public QObject
{
public:
    using QObject::QObject;
};

FolderSizes::FolderSizes(QObject *parent) : QObject(parent)
{
    m_thread.setObjectName(QStringLiteral("erabu-dirsize"));
}

FolderSizes::~FolderSizes()
{
    if (m_stop)
        m_stop->store(true);
    m_thread.quit();
    m_thread.wait();
}

bool FolderSizes::walkable(const QString &path)
{
    // sizes.rs: only on local disks (network locations are skipped, like thumbnails; arke_core::site::off_disk)
    static const QString gvfs = gvfsRoot();
    if (!gvfs.isEmpty() && path.startsWith(gvfs))
        return false;
    const QList<Mount> mounts = currentMounts();
    const Mount *best = nullptr;
    for (const Mount &m : mounts)
        if ((path == m.path || path.startsWith(m.path.endsWith(u'/') ? m.path : m.path + u'/'))
            && (!best || m.path.size() >= best->path.size()))
            best = &m;
    return !best || !best->isNetwork();
}

FolderSizes::Size FolderSizes::walk(const QString &path, const std::atomic_bool *stop)
{
    // dirsize.rs: everything below, file sizes summed, links not followed; checked for a stop once per directory
    Size out;
    out.state = Size::Known;
    out.fresh = true;
    const int root = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) {
        out.partial = true;
        return out;
    }
    struct stat rs;
    if (fstat(root, &rs) != 0) {
        ::close(root);
        out.partial = true;
        return out;
    }
    const dev_t dev = rs.st_dev;
    std::vector<int> todo{root};
    while (!todo.empty()) {
        if (stop && stop->load(std::memory_order_relaxed)) {
            for (int fd : todo)
                ::close(fd);
            out.state = Size::Unknown;
            return out;
        }
        const int fd = todo.back();
        todo.pop_back();
        DIR *d = fdopendir(fd);
        if (!d) {
            ::close(fd);
            out.partial = true;
            continue;
        }
        while (const dirent *de = readdir(d)) {
            const char *n = de->d_name;
            if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)))
                continue;
            struct stat st;
            if (fstatat(dirfd(d), n, &st, AT_SYMLINK_NOFOLLOW) != 0)
                continue;
            if (S_ISDIR(st.st_mode)) {
                if (st.st_dev != dev)
                    continue; // another file system mounted below
                const int sub = openat(dirfd(d), n, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                if (sub < 0)
                    out.partial = true;
                else
                    todo.push_back(sub);
            } else if (S_ISREG(st.st_mode)) {
                out.bytes += st.st_size;
                ++out.files;
            }
        }
        closedir(d);
    }
    return out;
}

namespace {

// sizes.rs:100-102 Known::recent: reused without walking again
bool recent(const QString &path, qint64 dirMtime)
{
    QMutexLocker hold(&g_lock);
    const auto it = g_cache.constFind(path);
    return it != g_cache.cend() && it->generation == g_generation && (dirMtime == 0 || it->mtime == dirMtime)
           && QDateTime::currentMSecsSinceEpoch() < it->until;
}

} // namespace

FolderSizes::Size FolderSizes::size(const QString &path) const
{
    // sizes.rs:1418-1440 folder_size: the known size, shown as not fresh while it is walked again
    Size s;
    const bool pending = path == m_running || m_queue.contains(path);
    {
        QMutexLocker hold(&g_lock);
        const auto it = g_cache.constFind(path);
        if (it != g_cache.cend()) {
            s.state = Size::Known;
            s.bytes = it->bytes;
            s.files = it->files;
            s.partial = it->partial;
            s.fresh = !pending;
        }
    }
    if (s.state == Size::Unknown && pending)
        s.state = Size::Computing;
    return s;
}

void FolderSizes::want(const QList<QPair<QString, qint64>> &folders)
{
    // what is queued and not started yet gives way to this ask (sizes.rs: the ones on screen, the selected ones)
    QStringList queue;
    for (const auto &[p, mtime] : folders) {
        if (p == m_running || queue.contains(p) || recent(p, mtime))
            continue;
        queue.append(p);
    }
    const bool changed = queue != m_queue;
    m_queue = queue;
    if (changed)
        emit queued();
    if (!m_queue.isEmpty())
        QMetaObject::invokeMethod(this, &FolderSizes::next, Qt::QueuedConnection);
}

bool FolderSizes::busy() const
{
    return !m_running.isEmpty() || !m_queue.isEmpty();
}

void FolderSizes::cancel()
{
    m_queue.clear();
    if (m_stop)
        m_stop->store(true);
}

void FolderSizes::refresh()
{
    QMutexLocker hold(&g_lock);
    ++g_generation;
}

void FolderSizes::clearCache()
{
    QMutexLocker hold(&g_lock);
    g_cache.clear();
    ++g_generation;
}

void FolderSizes::next()
{
    if (!m_running.isEmpty() || m_queue.isEmpty())
        return;
    if (!m_thread.isRunning()) {
        m_thread.start(QThread::IdlePriority);
        m_runner = new Runner;
        m_runner->moveToThread(&m_thread);
        connect(&m_thread, &QThread::finished, m_runner, &QObject::deleteLater);
        QMetaObject::invokeMethod(m_runner, [] { idleIo(); }, Qt::QueuedConnection);
    }
    m_running = m_queue.takeFirst();
    m_stop = std::make_shared<std::atomic_bool>(false);
    QMetaObject::invokeMethod(
        m_runner,
        [this, path = m_running, stop = m_stop] {
            QElapsedTimer took;
            took.start();
            struct stat st;
            const qint64 mtime = ::stat(QFile::encodeName(path).constData(), &st) == 0
                                     ? qint64(st.st_mtim.tv_sec) * 1000 + st.st_mtim.tv_nsec / 1000000
                                     : 0;
            const Size s = walk(path, stop.get());
            const qint64 ms = took.elapsed();
            QMetaObject::invokeMethod(
                this,
                [this, path, s, mtime, ms, stop] {
                    if (path != m_running)
                        return;
                    m_running.clear();
                    if (!stop->load() && s.state == Size::Known) {
                        {
                            QMutexLocker hold(&g_lock);
                            if (g_cache.size() >= kCacheMax)
                                g_cache.clear();
                            Known k;
                            k.bytes = s.bytes;
                            k.files = s.files;
                            k.partial = s.partial;
                            k.mtime = mtime;
                            // sizes.rs:105-112 trusted_until: for as long as the walk took
                            k.until = QDateTime::currentMSecsSinceEpoch() + ms;
                            k.generation = g_generation;
                            g_cache.insert(path, k);
                        }
                        emit sized(path);
                    }
                    next();
                },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
}

} // namespace erabu
