#include "FileOpsQueue.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <sys/stat.h>

namespace erabu {

namespace {

QByteArray enc(const QString &p)
{
    return QFile::encodeName(p);
}

QString clean(const QString &p)
{
    return QDir::cleanPath(p);
}

bool within(const QString &inner, const QString &outer)
{
    return inner == outer || inner.startsWith(outer.endsWith(QLatin1Char('/')) ? outer : outer + QLatin1Char('/'));
}

// what a copy or move of sources into dest reads and writes: the sources and the items of their names there
QStringList landing(const QStringList &sources, const QString &dest)
{
    QStringList out;
    for (const QString &s : sources) {
        out.append(clean(s));
        out.append(clean(dest + QLatin1Char('/') + QFileInfo(s).fileName()));
    }
    return out;
}

} // namespace

FileOpsQueue::FileOpsQueue(QObject *parent) : QObject(parent)
{
    m_measure = [](const Claim &c) { return transferIsSmall(c.paths); };
}

QString FileOpsQueue::driveOf(const QString &path)
{
    QString p = clean(path);
    struct stat st{};
    while (!p.isEmpty()) {
        if (::stat(enc(p).constData(), &st) == 0)
            return QString::number(quint64(st.st_dev));
        const qsizetype cut = p.lastIndexOf(QLatin1Char('/'));
        if (cut <= 0)
            p = cut == 0 && p != QLatin1String("/") ? QStringLiteral("/") : QString();
        else
            p = p.left(cut);
    }
    return {};
}

FileOpsQueue::Claim FileOpsQueue::claimOf(const JobSpec &spec)
{
    Claim c;
    QStringList paths;
    switch (spec.kind) {
    case JobKind::Copy:
        paths = landing(spec.sources, spec.target);
        c.load = Load::Sized;
        break;
    case JobKind::Move: {
        paths = landing(spec.sources, spec.target);
        const QString to = driveOf(spec.target);
        const bool sameDrive = std::all_of(spec.sources.begin(), spec.sources.end(), [&](const QString &s) { return driveOf(s) == to; });
        c.load = sameDrive ? Load::Light : Load::Sized;
        break;
    }
    case JobKind::Trash:
    case JobKind::Delete:
        paths = spec.sources;
        break;
    case JobKind::Rename:
        paths = {spec.sources.value(0), spec.target};
        break;
    case JobKind::RenameMany:
        paths = spec.sources + spec.targets;
        break;
    case JobKind::Mkdir:
    case JobKind::Touch:
        paths = {spec.target};
        break;
    case JobKind::Undo:
        for (const UndoOp &op : spec.undo) {
            paths.append(op.from);
            if (!op.to.isEmpty())
                paths.append(op.to);
            if (op.kind == UndoOp::MoveBack && driveOf(op.from) != driveOf(op.to))
                c.load = Load::Sized;
        }
        break;
    }
    for (const QString &p : std::as_const(paths)) {
        if (p.isEmpty())
            continue;
        c.paths.append(clean(p));
        const QString d = driveOf(p);
        if (!d.isEmpty() && !c.drives.contains(d))
            c.drives.append(d);
    }
    return c;
}

bool FileOpsQueue::transferIsSmall(const QStringList &sources)
{
    qint64 bytes = 0;
    int items = 0;
    QStringList todo = sources;
    while (!todo.isEmpty()) {
        const QString p = todo.takeLast();
        struct stat st{};
        if (::lstat(enc(p).constData(), &st) != 0)
            continue; // the landing names that aren't there yet
        if (++items > kSmallTransferItems)
            return false;
        if (S_ISDIR(st.st_mode)) {
            const QStringList kids = QDir(p).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            for (const QString &k : kids)
                todo.append(p + QLatin1Char('/') + k);
        } else if (S_ISREG(st.st_mode)) {
            bytes += st.st_size;
            if (bytes > kSmallTransfer)
                return false;
        }
    }
    return true;
}

bool FileOpsQueue::meets(const QStringList &a, const QStringList &b)
{
    for (const QString &x : a) {
        for (const QString &y : b) {
            if (within(x, y) || within(y, x))
                return true;
        }
    }
    return false;
}

bool FileOpsQueue::waitsFor(const Claim &me, const Claim &other, bool otherHoldsDrives) const
{
    if (meets(me.paths, other.paths))
        return true;
    const auto heavy = [](Load l) { return l != Load::Light; };
    if (!m_serialize || !otherHoldsDrives || !heavy(me.load) || !heavy(other.load))
        return false;
    return std::any_of(me.drives.begin(), me.drives.end(), [&](const QString &d) { return other.drives.contains(d); });
}

bool FileOpsQueue::mayStart(int pos) const
{
    if (m_paused)
        return false;
    const Claim &me = m_waiting.at(pos).claim;
    for (const Job &r : m_running) {
        if (waitsFor(me, r.claim, !r.paused))
            return false;
    }
    for (int i = 0; i < pos; ++i) {
        if (waitsFor(me, m_waiting.at(i).claim, true))
            return false;
    }
    return true;
}

quint64 FileOpsQueue::enter(const Claim &claim)
{
    const quint64 ticket = ++m_next;
    m_waiting.append({ticket, claim, {}, false});
    pump();
    return ticket;
}

void FileOpsQueue::pump()
{
    if (m_pumping)
        return;
    m_pumping = true;
    QList<quint64> go;
    for (int pos = 0; pos < m_waiting.size();) {
        if (mayStart(pos)) {
            Job j = m_waiting.takeAt(pos);
            go.append(j.ticket);
            m_running.append(j);
            continue; // the next one is now at pos
        }
        // it would wait: a transfer of unknown size is measured now, once (op_queue.rs:450-464)
        Job &w = m_waiting[pos];
        if (w.claim.load == Load::Sized && !m_paused) {
            w.claim.load = m_measure(w.claim) ? Load::Light : Load::Heavy;
            if (mayStart(pos))
                continue;
        }
        ++pos;
    }
    m_pumping = false;
    emit changed();
    for (quint64 t : go)
        emit started(t);
}

void FileOpsQueue::leave(quint64 ticket)
{
    m_waiting.removeIf([ticket](const Job &j) { return j.ticket == ticket; });
    m_running.removeIf([ticket](const Job &j) { return j.ticket == ticket; });
    pump();
}

bool FileOpsQueue::waiting(quint64 ticket) const
{
    return std::any_of(m_waiting.begin(), m_waiting.end(), [ticket](const Job &j) { return j.ticket == ticket; });
}

int FileOpsQueue::place(quint64 ticket) const
{
    for (int i = 0; i < m_waiting.size(); ++i) {
        if (m_waiting.at(i).ticket == ticket)
            return i + 1;
    }
    return 0;
}

void FileOpsQueue::setPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    pump();
}

void FileOpsQueue::setJobPaused(quint64 ticket, bool paused)
{
    for (Job &j : m_running) {
        if (j.ticket == ticket)
            j.paused = paused;
    }
    pump();
}

void FileOpsQueue::setSerialize(bool on)
{
    m_serialize = on;
    pump();
}

} // namespace erabu
