#include "FileJob.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <optional>
#include <thread>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace erabu {

namespace {

QByteArray enc(const QString &p)
{
    return QFile::encodeName(p);
}

bool exists(const QString &p)
{
    struct stat st{};
    return ::lstat(enc(p).constData(), &st) == 0;
}

bool isRealDir(const QString &p)
{
    struct stat st{};
    return ::lstat(enc(p).constData(), &st) == 0 && S_ISDIR(st.st_mode);
}

QString errnoText(int err)
{
    return QString::fromLocal8Bit(std::strerror(err));
}

QStringList children(const QString &dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
}

QString join(const QString &dir, const QString &name)
{
    return dir.endsWith(QLatin1Char('/')) ? dir + name : dir + QLatin1Char('/') + name;
}

bool removeTree(const QString &p)
{
    if (isRealDir(p)) {
        for (const QString &c : children(p))
            removeTree(join(p, c));
        return ::rmdir(enc(p).constData()) == 0;
    }
    return ::unlink(enc(p).constData()) == 0;
}

bool inside(const QString &child, const QString &parent)
{
    const QString c = QDir::cleanPath(child), p = QDir::cleanPath(parent);
    return c == p || c.startsWith(p == QLatin1String("/") ? p : p + QLatin1Char('/'));
}

class Runner
{
public:
    Runner(const JobSpec &spec, const JobHooks &hooks) : m_spec(spec), m_hooks(hooks) {}

    JobResult run()
    {
        m_clock.start();
        switch (m_spec.kind) {
        case JobKind::Copy:
        case JobKind::Move:
            transfer(m_spec.kind == JobKind::Move);
            break;
        case JobKind::Trash:
            trash();
            break;
        case JobKind::Delete:
            remove();
            break;
        case JobKind::Rename:
            rename();
            break;
        case JobKind::RenameMany:
            renameMany();
            break;
        case JobKind::Mkdir:
        case JobKind::Touch:
            make(m_spec.kind == JobKind::Mkdir);
            break;
        case JobKind::Undo:
            undo();
            break;
        }
        m_r.cancelled = cancelled();
        report(true);
        // undo steps run newest first
        std::reverse(m_r.undo.begin(), m_r.undo.end());
        return m_r;
    }

private:
    bool cancelled() const
    {
        while (m_hooks.pause && m_hooks.pause->load() && !(m_hooks.cancel && m_hooks.cancel->load()))
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return m_stop || (m_hooks.cancel && m_hooks.cancel->load());
    }

    void report(bool force)
    {
        if (!m_hooks.progress)
            return;
        if (!force && m_clock.elapsed() - m_lastReport < 50)
            return;
        m_lastReport = m_clock.elapsed();
        m_hooks.progress(m_p);
    }

    void fail(const QString &path, const QString &message) { m_r.errors.append({path, message}); }

    // Skip / KeepBoth / Overwrite for target; Cancel stops the job
    ConflictChoice resolve(const QString &source, const QString &target)
    {
        // settled before the job ran: the answer given, else 保留两者 (conflicts.rs:145-156)
        if (m_spec.decidedAll)
            return m_spec.decided.value(target, ConflictChoice::KeepBoth);
        if (m_all)
            return *m_all;
        if (!m_hooks.ask)
            return ConflictChoice::Skip;
        const ConflictAnswer a = m_hooks.ask(source, target);
        if (a.choice == ConflictChoice::Cancel || cancelled()) {
            m_stop = true;
            return ConflictChoice::Cancel;
        }
        if (a.applyToAll)
            m_all = a.choice;
        return a.choice;
    }

    // moves an existing target out of the way for an overwrite; into the trash when its drive has one
    bool clearTarget(const QString &target)
    {
        Trash::Error e = Trash::Error::None;
        if (auto t = Trash::move(target, &e)) {
            m_r.undo.append({UndoOp::Restore, {}, {}, *t});
            return true;
        }
        if (removeTree(target))
            return true;
        fail(target, QStringLiteral("cannot replace: %1").arg(errnoText(errno)));
        return false;
    }

    void count(const QString &p)
    {
        struct stat st{};
        if (::lstat(enc(p).constData(), &st) != 0)
            return;
        ++m_p.itemsTotal;
        if (S_ISDIR(st.st_mode)) {
            for (const QString &c : children(p))
                count(join(p, c));
        } else if (S_ISREG(st.st_mode)) {
            m_p.bytesTotal += st.st_size;
        }
    }

    void skipCounts(const QString &p)
    {
        const qint64 b = m_p.bytesTotal;
        const int i = m_p.itemsTotal;
        count(p);
        m_p.bytesDone += m_p.bytesTotal - b;
        m_p.itemsDone += m_p.itemsTotal - i;
        m_p.bytesTotal = b;
        m_p.itemsTotal = i;
        report(false);
    }

    bool copyFile(const QString &src, const QString &dst, const struct stat &st)
    {
        const int in = ::open(enc(src).constData(), O_RDONLY | O_CLOEXEC);
        if (in < 0) {
            fail(src, errnoText(errno));
            return false;
        }
        const int out = ::open(enc(dst).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, st.st_mode & 07777);
        if (out < 0) {
            fail(dst, errnoText(errno));
            ::close(in);
            return false;
        }
        bool ok = true, fallback = false, first = true;
        static constexpr size_t kChunk = 4 << 20;
        QByteArray buf;
        while (true) {
            if (cancelled()) {
                ok = false;
                break;
            }
            ssize_t n = -1;
            if (!fallback) {
                n = ::copy_file_range(in, nullptr, out, nullptr, kChunk, 0);
                if (n < 0 && (errno == EXDEV || errno == ENOSYS || errno == EINVAL || errno == EOPNOTSUPP || errno == EPERM)) {
                    fallback = true;
                    buf.resize(1 << 20);
                    continue;
                }
            } else {
                n = ::read(in, buf.data(), size_t(buf.size()));
                if (n > 0) {
                    for (ssize_t w = 0; w < n;) {
                        const ssize_t k = ::write(out, buf.constData() + w, size_t(n - w));
                        if (k < 0) {
                            if (errno == EINTR)
                                continue;
                            n = -1;
                            break;
                        }
                        w += k;
                    }
                }
            }
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                fail(dst, errnoText(errno));
                ok = false;
                break;
            }
            if (n == 0)
                break;
            m_p.bytesDone += n;
            // a big file reports its first chunk at once, so its progress shows (and cancel lands) early
            report(first && n == ssize_t(fallback ? buf.size() : kChunk));
            first = false;
        }
        if (ok) {
            const struct timespec times[2] = {st.st_atim, st.st_mtim};
            ::futimens(out, times);
        }
        ::close(in);
        if (::close(out) != 0 && ok) {
            fail(dst, errnoText(errno));
            ok = false;
        }
        if (!ok)
            ::unlink(enc(dst).constData()); // never leave half a file
        return ok;
    }

    // copies src to dst (dst free); records dst for undo when topLevel; false when cancelled or failed partway
    bool copyTree(const QString &src, const QString &dst, bool record)
    {
        struct stat st{};
        if (::lstat(enc(src).constData(), &st) != 0) {
            fail(src, errnoText(errno));
            return false;
        }
        m_p.current = src;
        bool ok = true;
        if (S_ISDIR(st.st_mode)) {
            if (::mkdir(enc(dst).constData(), 0700) != 0) {
                fail(dst, errnoText(errno));
                return false;
            }
            if (record)
                m_r.undo.append({UndoOp::Remove, dst, {}, {}});
            ++m_p.itemsDone;
            for (const QString &c : children(src)) {
                if (!copyTree(join(src, c), join(dst, c), false)) {
                    ok = false;
                    if (cancelled())
                        break;
                }
            }
            ::chmod(enc(dst).constData(), st.st_mode & 07777);
            const struct timespec times[2] = {st.st_atim, st.st_mtim};
            ::utimensat(AT_FDCWD, enc(dst).constData(), times, 0);
            return ok;
        }
        if (S_ISLNK(st.st_mode)) {
            QByteArray target(PATH_MAX, '\0');
            const ssize_t n = ::readlink(enc(src).constData(), target.data(), size_t(target.size()));
            if (n < 0 || ::symlink(target.left(n).constData(), enc(dst).constData()) != 0) {
                fail(dst, errnoText(errno));
                return false;
            }
        } else if (S_ISREG(st.st_mode)) {
            if (!copyFile(src, dst, st))
                return false;
        } else {
            fail(src, QStringLiteral("special file not copied"));
            ++m_p.itemsDone;
            return false;
        }
        if (record)
            m_r.undo.append({UndoOp::Remove, dst, {}, {}});
        ++m_p.itemsDone;
        report(false);
        return true;
    }

    // moves src to dst (dst free); a rename on one drive, else copy then delete the source
    bool moveTree(const QString &src, const QString &dst, bool record)
    {
        m_p.current = src;
        if (::rename(enc(src).constData(), enc(dst).constData()) == 0) {
            if (record)
                m_r.undo.append({UndoOp::MoveBack, dst, src, {}});
            skipCounts(dst);
            return true;
        }
        if (errno != EXDEV) {
            fail(src, errnoText(errno));
            return false;
        }
        const int errorsBefore = int(m_r.errors.size());
        const qsizetype undoBefore = m_r.undo.size();
        if (!copyTree(src, dst, false) || int(m_r.errors.size()) != errorsBefore) {
            removeTree(dst); // a partial copy: the source stays whole
            m_r.undo.resize(undoBefore);
            return false;
        }
        removeTree(src);
        if (record)
            m_r.undo.append({UndoOp::MoveBack, dst, src, {}});
        return true;
    }

    // one item into folder dir: conflicts asked, folders merged
    void place(const QString &src, const QString &dir, bool move, bool topLevel)
    {
        if (cancelled())
            return;
        QString dst = join(dir, QFileInfo(src).fileName());
        if (QDir::cleanPath(src) == QDir::cleanPath(dst)) {
            if (move) {
                skipCounts(src);
                return;
            }
            dst = freeName(dst); // a copy into its own folder sits beside it
        } else if (isRealDir(src) && inside(dir, src)) {
            fail(src, QStringLiteral("cannot put a folder inside itself"));
            skipCounts(src);
            return;
        } else if (exists(dst)) {
            if (isRealDir(src) && isRealDir(dst)) {
                ++m_p.itemsDone;
                for (const QString &c : children(src))
                    place(join(src, c), dst, move, false);
                if (move && children(src).isEmpty())
                    ::rmdir(enc(src).constData());
                if (topLevel)
                    m_r.created.append(dst);
                return;
            }
            switch (resolve(src, dst)) {
            case ConflictChoice::Cancel:
                return;
            case ConflictChoice::Skip:
                skipCounts(src);
                return;
            case ConflictChoice::KeepBoth:
                dst = freeName(dst);
                break;
            case ConflictChoice::Overwrite:
                if (!clearTarget(dst)) {
                    skipCounts(src);
                    return;
                }
                break;
            }
        }
        const bool ok = move ? moveTree(src, dst, true) : copyTree(src, dst, true);
        if (ok && topLevel)
            m_r.created.append(dst);
    }

    void transfer(bool move)
    {
        QString target = m_spec.target;
        if (m_spec.makeTarget) {
            const QString dir = exists(m_spec.target) ? freeName(m_spec.target) : m_spec.target;
            if (::mkdir(enc(dir).constData(), 0777) != 0) {
                fail(dir, errnoText(errno));
                return;
            }
            // undone last: the moves come back first, then the folder (empty by then) goes
            m_r.undo.append({UndoOp::Remove, dir, {}, {}});
            m_r.created.append(dir);
            target = dir;
        }
        if (!isRealDir(target)) {
            fail(target, QStringLiteral("not a folder"));
            return;
        }
        for (const QString &s : m_spec.sources)
            count(s);
        report(true);
        for (const QString &s : m_spec.sources) {
            if (cancelled())
                break;
            if (!exists(s)) {
                fail(s, QStringLiteral("not found"));
                continue;
            }
            place(s, target, move, true);
        }
    }

    void trash()
    {
        m_p.itemsTotal = int(m_spec.sources.size());
        for (const QString &s : m_spec.sources) {
            if (cancelled())
                break;
            m_p.current = s;
            Trash::Error e = Trash::Error::None;
            QString msg;
            if (auto t = Trash::move(s, &e, &msg))
                m_r.undo.append({UndoOp::Restore, {}, {}, *t});
            else if (e == Trash::Error::NoTrash)
                m_r.noTrash.append(s);
            else
                fail(s, msg);
            ++m_p.itemsDone;
            report(false);
        }
    }

    void remove()
    {
        for (const QString &s : m_spec.sources)
            count(s);
        for (const QString &s : m_spec.sources) {
            if (cancelled())
                break;
            m_p.current = s;
            if (!exists(s)) {
                fail(s, QStringLiteral("not found"));
                continue;
            }
            if (!removeTree(s))
                fail(s, errnoText(errno));
            skipCounts(s);
        }
    }

    void rename()
    {
        const QString src = m_spec.sources.value(0);
        QString dst = QDir::cleanPath(m_spec.target);
        m_p.itemsTotal = 1;
        m_p.current = src;
        if (!exists(src)) {
            fail(src, QStringLiteral("not found"));
            return;
        }
        if (QFileInfo(dst).fileName().isEmpty() || QFileInfo(dst).fileName().contains(QLatin1Char('/'))) {
            fail(src, QStringLiteral("invalid name"));
            return;
        }
        struct stat a{}, b{};
        const bool sameInode = ::lstat(enc(src).constData(), &a) == 0 && ::lstat(enc(dst).constData(), &b) == 0
                               && a.st_dev == b.st_dev && a.st_ino == b.st_ino; // a change of case only
        if (QDir::cleanPath(src) == dst)
            return;
        if (exists(dst) && !sameInode) {
            switch (resolve(src, dst)) {
            case ConflictChoice::Cancel:
            case ConflictChoice::Skip:
                return;
            case ConflictChoice::KeepBoth:
                dst = freeName(dst);
                break;
            case ConflictChoice::Overwrite:
                if (!clearTarget(dst))
                    return;
                break;
            }
        }
        if (::rename(enc(src).constData(), enc(dst).constData()) != 0) {
            fail(src, errnoText(errno));
            return;
        }
        m_r.undo.append({UndoOp::MoveBack, dst, src, {}});
        m_r.created.append(dst);
        m_p.itemsDone = 1;
    }

    // each source to its target in one job. A source that is also another item's target (a swap, or a shift such
    // as 1->2, 2->3) is first moved to a temporary name, so no item lands on one that has not moved yet
    void renameMany()
    {
        const QStringList &src = m_spec.sources;
        const QStringList &dst = m_spec.targets;
        if (src.size() != dst.size()) {
            fail(QString(), QStringLiteral("sources and targets differ in number"));
            return;
        }
        m_p.itemsTotal = int(src.size());
        QSet<QString> targets;
        for (qsizetype i = 0; i < src.size(); ++i) {
            if (QDir::cleanPath(src[i]) != QDir::cleanPath(dst[i]))
                targets.insert(QDir::cleanPath(dst[i]));
        }
        QStringList at = src; // where each item is now
        QList<bool> moved(src.size(), false);
        for (qsizetype i = 0; i < src.size() && !cancelled(); ++i) {
            const QString s = QDir::cleanPath(src[i]);
            if (s == QDir::cleanPath(dst[i]) || !targets.contains(s))
                continue;
            const QString tmp = freeName(QFileInfo(s).absolutePath() + QStringLiteral("/.hx-erabu-rename-") + QFileInfo(s).fileName());
            if (::rename(enc(s).constData(), enc(tmp).constData()) != 0) {
                fail(s, errnoText(errno));
                at[i].clear();
                continue;
            }
            m_r.undo.append({UndoOp::MoveBack, tmp, s, {}});
            at[i] = tmp;
        }
        for (qsizetype i = 0; i < src.size(); ++i) {
            if (cancelled())
                break;
            m_p.current = src[i];
            const QString from = at[i];
            QString to = QDir::cleanPath(dst[i]);
            if (from.isEmpty() || QDir::cleanPath(from) == to) {
                ++m_p.itemsDone;
                continue;
            }
            struct stat a{}, b{};
            const bool sameInode = ::lstat(enc(from).constData(), &a) == 0 && ::lstat(enc(to).constData(), &b) == 0
                                   && a.st_dev == b.st_dev && a.st_ino == b.st_ino; // a change of case only
            bool skip = false;
            if (exists(to) && !sameInode) {
                switch (resolve(from, to)) {
                case ConflictChoice::Cancel:
                case ConflictChoice::Skip:
                    skip = true;
                    break;
                case ConflictChoice::KeepBoth:
                    to = freeName(to);
                    break;
                case ConflictChoice::Overwrite:
                    skip = !clearTarget(to);
                    break;
                }
            }
            if (!skip && ::rename(enc(from).constData(), enc(to).constData()) != 0) {
                fail(src[i], errnoText(errno));
                skip = true;
            }
            if (!skip) { // a skipped item leaves its temporary name below
                m_r.undo.append({UndoOp::MoveBack, to, from, {}});
                m_r.created.append(to);
                moved[i] = true;
            }
            ++m_p.itemsDone;
            report(false);
        }
        // an item still on its temporary name (skipped, failed or the job cancelled) goes back to its own name, or
        // beside it when another item of the batch has taken that name; its undo step then starts from there
        for (qsizetype i = 0; i < src.size(); ++i) {
            const QString from = at[i];
            const QString own = QDir::cleanPath(src[i]);
            if (moved[i] || from.isEmpty() || QDir::cleanPath(from) == own)
                continue;
            const QString back = exists(own) ? freeName(own) : own;
            if (::rename(enc(from).constData(), enc(back).constData()) != 0) {
                fail(from, errnoText(errno));
                continue;
            }
            for (UndoOp &op : m_r.undo) {
                if (op.kind == UndoOp::MoveBack && op.from == from)
                    op.from = back;
            }
            m_r.undo.removeIf([](const UndoOp &op) { return op.kind == UndoOp::MoveBack && op.from == op.to; });
            if (back != own)
                m_r.created.append(back);
        }
    }

    void make(bool dir)
    {
        const QString path = exists(m_spec.target) ? freeName(m_spec.target) : m_spec.target;
        m_p.itemsTotal = 1;
        int rc = 0;
        if (dir) {
            rc = ::mkdir(enc(path).constData(), 0777);
        } else {
            const int fd = ::open(enc(path).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
            rc = fd < 0 ? -1 : 0;
            // from a template: its bytes (templates are small documents)
            if (fd >= 0 && !m_spec.sources.isEmpty()) {
                QFile in(m_spec.sources.constFirst());
                const QByteArray bytes = in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
                for (qsizetype done = 0; rc == 0 && done < bytes.size();) {
                    const ssize_t n = ::write(fd, bytes.constData() + done, size_t(bytes.size() - done));
                    if (n < 0 && errno != EINTR)
                        rc = -1;
                    else if (n > 0)
                        done += n;
                }
            }
            const int err = errno;
            if (fd >= 0 && ::close(fd) != 0 && rc == 0)
                rc = -1;
            if (rc != 0 && fd >= 0) {
                ::unlink(enc(path).constData());
                errno = err;
            }
        }
        if (rc != 0) {
            fail(path, errnoText(errno));
            return;
        }
        m_r.undo.append({UndoOp::Remove, path, {}, {}});
        m_r.created.append(path);
        m_p.itemsDone = 1;
    }

    void undo()
    {
        m_p.itemsTotal = int(m_spec.undo.size());
        for (const UndoOp &op : m_spec.undo) {
            if (cancelled())
                break;
            switch (op.kind) {
            case UndoOp::MoveBack: {
                m_p.current = op.from;
                if (!exists(op.from)) {
                    fail(op.from, QStringLiteral("not found"));
                    break;
                }
                QString to = op.to;
                if (exists(to)) {
                    const ConflictChoice c = resolve(op.from, to);
                    if (c == ConflictChoice::Cancel || c == ConflictChoice::Skip)
                        break;
                    if (c == ConflictChoice::KeepBoth)
                        to = freeName(to);
                    else if (!clearTarget(to))
                        break;
                }
                QDir().mkpath(QFileInfo(to).absolutePath());
                if (moveTree(op.from, to, false)) {
                    m_r.undo.append({UndoOp::MoveBack, to, op.from, {}});
                    m_r.created.append(to);
                }
                break;
            }
            case UndoOp::Remove: {
                m_p.current = op.from;
                if (!exists(op.from))
                    break;
                const QFileInfo fi(op.from);
                const bool dir = isRealDir(op.from);
                const bool empty = dir ? children(op.from).isEmpty() : fi.size() == 0 && !fi.isSymLink();
                if (empty) {
                    if (removeTree(op.from))
                        m_r.undo.append({UndoOp::Make, op.from, {}, {}, dir});
                    else
                        fail(op.from, errnoText(errno));
                } else if (auto t = Trash::move(op.from)) {
                    m_r.undo.append({UndoOp::Restore, {}, {}, *t});
                } else {
                    fail(op.from, QStringLiteral("no trash on this drive; left in place"));
                }
                break;
            }
            case UndoOp::Restore: {
                m_p.current = op.trashed.originalPath;
                TrashedItem item = op.trashed;
                if (exists(item.originalPath)) {
                    const ConflictChoice c = resolve(item.trashedPath, item.originalPath);
                    if (c == ConflictChoice::Cancel || c == ConflictChoice::Skip)
                        break;
                    if (c == ConflictChoice::KeepBoth)
                        item.originalPath = freeName(item.originalPath);
                    else if (!clearTarget(item.originalPath))
                        break;
                }
                QString msg;
                if (Trash::restore(item, &msg)) {
                    m_r.created.append(item.originalPath);
                    m_r.undo.append({UndoOp::TrashAgain, item.originalPath, {}, {}});
                } else {
                    fail(item.originalPath, msg);
                }
                break;
            }
            case UndoOp::TrashAgain: {
                m_p.current = op.from;
                if (!exists(op.from)) {
                    fail(op.from, QStringLiteral("not found"));
                    break;
                }
                if (auto t = Trash::move(op.from))
                    m_r.undo.append({UndoOp::Restore, {}, {}, *t});
                else
                    fail(op.from, QStringLiteral("no trash on this drive; left in place"));
                break;
            }
            case UndoOp::Make: {
                m_p.current = op.from;
                if (exists(op.from)) {
                    fail(op.from, QStringLiteral("already exists"));
                    break;
                }
                int rc = 0;
                if (op.dir) {
                    rc = ::mkdir(enc(op.from).constData(), 0777);
                } else {
                    const int fd = ::open(enc(op.from).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
                    rc = fd < 0 ? -1 : ::close(fd);
                }
                if (rc != 0) {
                    fail(op.from, errnoText(errno));
                    break;
                }
                m_r.undo.append({UndoOp::Remove, op.from, {}, {}});
                m_r.created.append(op.from);
                break;
            }
            }
            ++m_p.itemsDone;
            report(false);
        }
    }

    const JobSpec &m_spec;
    const JobHooks &m_hooks;
    JobResult m_r;
    JobProgress m_p;
    std::optional<ConflictChoice> m_all;
    bool m_stop = false;
    QElapsedTimer m_clock;
    qint64 m_lastReport = -1000;
};

} // namespace

QString freeName(const QString &path)
{
    const QFileInfo fi(path);
    const QString dir = fi.absolutePath();
    const QString name = fi.fileName();
    QString stem = name, ext;
    if (!isRealDir(path)) {
        static const char *const doubles[] = {".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tar.lz", ".tar.lzma"};
        for (const char *d : doubles) {
            if (name.endsWith(QLatin1String(d), Qt::CaseInsensitive) && name.size() > int(qstrlen(d))) {
                ext = name.right(int(qstrlen(d)));
                break;
            }
        }
        if (ext.isEmpty()) {
            const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
            if (dot > 0)
                ext = name.mid(dot);
        }
        stem = name.left(name.size() - ext.size());
    }
    int n = 2;
    // "a (3)" → keep counting from 4
    const qsizetype open = stem.lastIndexOf(QLatin1String(" ("));
    if (open > 0 && stem.endsWith(QLatin1Char(')'))) {
        bool ok = false;
        const int k = stem.mid(open + 2, stem.size() - open - 3).toInt(&ok);
        if (ok && k >= 1) {
            stem = stem.left(open);
            n = k + 1;
        }
    }
    for (;; ++n) {
        const QString candidate = join(dir, stem + QStringLiteral(" (") + QString::number(n) + QLatin1Char(')') + ext);
        if (!exists(candidate))
            return candidate;
    }
}

TreeSize measure(const QStringList &paths, const std::atomic_bool *cancel)
{
    TreeSize t;
    std::function<void(const QString &, bool)> walk = [&](const QString &p, bool top) {
        if (cancel && cancel->load())
            return;
        struct stat st{};
        if (::lstat(enc(p).constData(), &st) != 0)
            return;
        if (S_ISDIR(st.st_mode)) {
            if (!top)
                ++t.folders;
            for (const QString &c : children(p))
                walk(join(p, c), false);
        } else {
            ++t.files;
            if (S_ISREG(st.st_mode))
                t.bytes += st.st_size;
        }
    };
    for (const QString &p : paths)
        walk(p, paths.size() == 1);
    return t;
}

JobResult runJob(const JobSpec &spec, const JobHooks &hooks)
{
    return Runner(spec, hooks).run();
}

FileJob::FileJob(JobSpec spec, QObject *parent) : QObject(parent), m_spec(std::move(spec))
{
    qRegisterMetaType<erabu::JobProgress>();
    qRegisterMetaType<erabu::JobResult>();
    qRegisterMetaType<QList<erabu::Conflict>>();
}

FileJob::~FileJob()
{
    if (m_thread) {
        cancel();
        m_thread->wait();
        delete m_thread;
    }
}

void FileJob::start()
{
    if (m_thread)
        return;
    m_running = true;
    m_thread = QThread::create([this] {
        JobHooks hooks;
        hooks.cancel = &m_cancel;
        hooks.pause = &m_pause;
        hooks.progress = [this](const JobProgress &p) { emit progressed(p); };
        hooks.ask = [this](const QString &source, const QString &target) {
            {
                std::lock_guard lock(m_mutex);
                m_answered = false;
            }
            emit conflictAsked(source, target);
            std::unique_lock lock(m_mutex);
            m_cv.wait(lock, [this] { return m_answered || m_cancel.load(); });
            return m_answered ? m_answer : ConflictAnswer{ConflictChoice::Cancel, false};
        };
        JobSpec spec = m_spec;
        if (spec.settleFirst && (spec.kind == JobKind::Copy || spec.kind == JobKind::Move) && !spec.makeTarget) {
            emit checking();
            const QList<Conflict> found = scanConflicts(spec.sources, spec.target, spec.kind == JobKind::Move, &m_cancel);
            if (!found.isEmpty() && !m_cancel) {
                {
                    std::lock_guard lock(m_mutex);
                    m_settled = false;
                }
                emit conflictsFound(found);
                std::unique_lock lock(m_mutex);
                m_cv.wait(lock, [this] { return m_settled || m_cancel.load(); });
                if (!m_settled || !m_settleOk)
                    m_cancel = true;
                spec.decided = m_decided;
            }
            spec.decidedAll = true;
        }
        if (m_cancel) {
            JobResult r;
            r.cancelled = true;
            QMetaObject::invokeMethod(this, [this, r] {
                m_running = false;
                emit finished(r);
            }, Qt::QueuedConnection);
            return;
        }
        const JobResult r = runJob(spec, hooks);
        QMetaObject::invokeMethod(this, [this, r] {
            m_running = false;
            emit finished(r);
        }, Qt::QueuedConnection);
    });
    m_thread->setObjectName(QStringLiteral("erabu-filejob"));
    m_thread->start(QThread::LowPriority);
}

void FileJob::cancel()
{
    m_cancel = true;
    std::lock_guard lock(m_mutex);
    m_cv.notify_all();
}

void FileJob::settle(bool ok, const QHash<QString, ConflictChoice> &decided)
{
    std::lock_guard lock(m_mutex);
    m_settleOk = ok;
    m_decided = decided;
    m_settled = true;
    m_cv.notify_all();
}

void FileJob::answer(const ConflictAnswer &a)
{
    std::lock_guard lock(m_mutex);
    m_answer = a;
    m_answered = true;
    m_cv.notify_all();
}

} // namespace erabu
