#include "ConflictResolver.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>

#include <sys/stat.h>

namespace erabu {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("ConflictResolver", text);
}

QByteArray enc(const QString &p)
{
    return QFile::encodeName(p);
}

ConflictSide sideOf(const QString &path)
{
    ConflictSide s;
    struct stat st{};
    if (::lstat(enc(path).constData(), &st) != 0)
        return s;
    s.known = true;
    s.link = S_ISLNK(st.st_mode);
    s.dir = S_ISDIR(st.st_mode);
    s.size = S_ISREG(st.st_mode) ? qint64(st.st_size) : 0;
    s.modified = QDateTime::fromSecsSinceEpoch(qint64(st.st_mtime));
    return s;
}

bool realDir(const QString &p)
{
    struct stat st{};
    return ::lstat(enc(p).constData(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool there(const QString &p)
{
    struct stat st{};
    return ::lstat(enc(p).constData(), &st) == 0;
}

QStringList childrenOf(const QString &dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
}

struct Scanner
{
    bool move;
    const std::atomic_bool *cancel;
    QList<Conflict> out;

    bool stopped() const { return cancel && cancel->load(); }

    // `src` landing in `dir` as `rel` (conflicts.rs:296-375)
    void meet(const QString &src, const QString &dir, const QString &rel)
    {
        if (stopped())
            return;
        const QString name = QFileInfo(src).fileName();
        const QString dst = dir + QLatin1Char('/') + name;
        if (QDir::cleanPath(src) == QDir::cleanPath(dst))
            return; // a copy into its own folder keeps both without asking; a move has nothing to do
        if (!there(dst))
            return;
        // a folder meeting a folder of its name merges: a link being copied is the link, never what it points at
        if (realDir(src) && realDir(dst)) {
            for (const QString &c : childrenOf(src))
                meet(src + QLatin1Char('/') + c, dst, rel + name + QLatin1Char('/'));
            return;
        }
        Conflict c;
        c.source = src;
        c.target = dst;
        c.rel = rel + name;
        c.incoming = sideOf(src);
        c.existing = sideOf(dst);
        out.append(c);
    }
};

} // namespace

bool Conflict::allowsReplace() const
{
    // a file against a file; anything with a folder or a link is only kept as both or skipped
    return !incoming.dir && !existing.dir && !incoming.link && !existing.link;
}

int Conflict::newer() const
{
    if (!incoming.known || !existing.known || !incoming.modified.isValid() || !existing.modified.isValid()
        || incoming.modified == existing.modified)
        return -1;
    return incoming.modified > existing.modified ? 1 : 0;
}

QList<Conflict> scanConflicts(const QStringList &sources, const QString &dest, bool move, const std::atomic_bool *cancel)
{
    Scanner s{move, cancel, {}};
    for (const QString &src : sources)
        s.meet(src, dest, {});
    return s.out;
}

QString conflictDetails(const ConflictSide &side)
{
    const QString what = side.dir ? tr("文件夹") : QLocale().formattedDataSize(side.size, 1, QLocale::DataSizeTraditionalFormat);
    if (!side.modified.isValid())
        return what;
    // ops.separator (" · ")
    return what + QStringLiteral(" · ") + QLocale().toString(side.modified, QLocale::ShortFormat);
}

ConflictResolver::ConflictResolver(QObject *parent) : QAbstractListModel(parent) {}

QVariant ConflictResolver::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    switch (role) {
    case NameRole: return QFileInfo(r.c.target).fileName();
    case RelRole: return r.c.rel;
    case IncomingRole: return tr("此项目：%1").arg(conflictDetails(r.c.incoming));
    case ExistingRole: return tr("已有的：%1").arg(conflictDetails(r.c.existing));
    case NewerRole: return r.c.newer();
    case ChoiceRole: return r.choice;
    case AllowsReplaceRole: return r.c.allowsReplace();
    case DirRole: return r.c.incoming.dir;
    }
    return {};
}

QHash<int, QByteArray> ConflictResolver::roleNames() const
{
    return {{NameRole, "name"},       {RelRole, "rel"},       {IncomingRole, "incoming"},           {ExistingRole, "existing"},
            {NewerRole, "newer"},     {ChoiceRole, "choice"}, {AllowsReplaceRole, "allowsReplace"}, {DirRole, "dir"}};
}

void ConflictResolver::ask(quint64 job, const QString &dest, const QList<Conflict> &conflicts)
{
    m_waiting.append({job, dest, conflicts});
    if (!m_open)
        openNext();
}

void ConflictResolver::openNext()
{
    if (m_waiting.isEmpty()) {
        beginResetModel();
        m_rows.clear();
        endResetModel();
        m_open = false;
        m_job = 0;
        emit changed();
        return;
    }
    const Waiting w = m_waiting.takeFirst();
    beginResetModel();
    m_rows.clear();
    for (const Conflict &c : w.conflicts)
        m_rows.append({c, KeepBoth});
    endResetModel();
    m_dest = w.dest;
    m_job = w.job;
    m_open = true;
    m_cursor = 0;
    emit cursorChanged();
    emit changed();
}

QString ConflictResolver::title() const
{
    return tr("有些名称已被占用");
}

QString ConflictResolver::text() const
{
    const QString dest = QFileInfo(m_dest).fileName().isEmpty() ? m_dest : QFileInfo(m_dest).fileName();
    QString body = m_rows.size() == 1 ? tr("“%1”中已有名为“%2”的项目。").arg(dest, m_rows.constFirst().c.rel)
                                      : tr("有 %1 个项目的名称在“%2”中已被占用。").arg(m_rows.size()).arg(dest);
    if (merges())
        body += tr("同名的文件夹会合并，其中同名的项目也列在下面。");
    return body;
}

bool ConflictResolver::merges() const
{
    return std::any_of(m_rows.begin(), m_rows.end(), [](const Row &r) { return r.c.rel.contains(QLatin1Char('/')); });
}

void ConflictResolver::setCursor(int row)
{
    row = std::clamp(row, 0, std::max<int>(0, int(m_rows.size()) - 1));
    if (row == m_cursor)
        return;
    m_cursor = row;
    emit cursorChanged();
}

QString ConflictResolver::choiceName(int choice)
{
    switch (choice) {
    case Replace: return tr("替换");
    case Skip: return tr("跳过");
    default: return tr("两者都保留");
    }
}

void ConflictResolver::say(const QString &text)
{
    m_spoken = text;
    emit spokenChanged();
}

void ConflictResolver::choose(int row, int choice)
{
    if (row < 0 || row >= m_rows.size() || choice < KeepBoth || choice > Skip)
        return;
    Row &r = m_rows[row];
    if (choice != Replace || r.c.allowsReplace()) {
        r.choice = choice;
        setCursor(row);
        emit dataChanged(index(row), index(row), {ChoiceRole});
    }
    say(r.c.rel + QStringLiteral(", ") + choiceName(r.choice));
}

void ConflictResolver::step(int row, int by)
{
    if (row < 0 || row >= m_rows.size())
        return;
    const Row &r = m_rows.at(row);
    QList<int> allowed{KeepBoth};
    if (r.c.allowsReplace())
        allowed.append(Replace);
    allowed.append(Skip);
    const int now = int(allowed.indexOf(r.choice));
    if (now < 0)
        return;
    const int next = std::clamp(now + by, 0, int(allowed.size()) - 1);
    choose(row, allowed.at(next));
}

void ConflictResolver::chooseAll(int choice)
{
    int set = 0;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (choice != Replace || m_rows.at(i).c.allowsReplace()) {
            m_rows[i].choice = choice;
            ++set;
        }
    }
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1), {ChoiceRole});
    const QString count = set == m_rows.size() ? QString::number(set) : QStringLiteral("%1 / %2").arg(set).arg(m_rows.size());
    say(tr("%1 项已设为“%2”，按“%3”开始").arg(count, choiceName(choice), tr("继续")));
}

void ConflictResolver::moveCursor(int by)
{
    setCursor(m_cursor + by);
}

QHash<QString, ConflictChoice> ConflictResolver::decisions() const
{
    QHash<QString, ConflictChoice> out;
    for (const Row &r : m_rows) {
        const int c = r.choice == Replace && !r.c.allowsReplace() ? KeepBoth : r.choice;
        out.insert(r.c.target, c == Replace ? ConflictChoice::Overwrite : c == Skip ? ConflictChoice::Skip : ConflictChoice::KeepBoth);
    }
    return out;
}

void ConflictResolver::proceed()
{
    if (!m_open)
        return;
    const quint64 job = m_job;
    const auto d = decisions();
    openNext();
    emit answered(job, true, d);
}

void ConflictResolver::cancel()
{
    if (!m_open)
        return;
    const quint64 job = m_job;
    openNext();
    emit answered(job, false, {});
}

void ConflictResolver::drop(quint64 job)
{
    m_waiting.removeIf([job](const Waiting &w) { return w.job == job; });
    if (m_open && m_job == job)
        openNext();
}

} // namespace erabu
