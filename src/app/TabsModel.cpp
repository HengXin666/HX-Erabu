#include "TabsModel.h"

#include <QDir>
#include <QSet>

namespace erabu {

namespace {

// the same folder spelled differently (a trailing slash, "..") counts as one (Arke explorer::same_folder)
QString key(const QString &folder)
{
    return folder.startsWith(QLatin1String("recent:")) ? folder : QDir::cleanPath(folder);
}

} // namespace

TabsModel::TabsModel(QObject *parent)
    : QAbstractListModel(parent)
{
    // any row that changes, comes, goes or moves may change the pins
    connect(this, &QAbstractItemModel::dataChanged, this, &TabsModel::pinsChanged);
    connect(this, &QAbstractItemModel::rowsInserted, this, &TabsModel::pinsChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &TabsModel::pinsChanged);
    connect(this, &QAbstractItemModel::rowsMoved, this, &TabsModel::pinsChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &TabsModel::pinsChanged);
}

int TabsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_tabs.size());
}

QVariant TabsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_tabs.size())
        return {};
    const Tab &t = m_tabs.at(index.row());
    switch (role) {
    case IdRole:
        return t.id;
    case FolderRole:
        return t.folder();
    case Qt::DisplayRole:
    case TitleRole:
        return t.name.isEmpty() ? titleOf(t.folder()) : t.name;
    case PinnedRole:
        return t.pinned;
    case CurrentRole:
        return index.row() == m_current;
    case CanBackRole:
        return t.canBack();
    case CanForwardRole:
        return t.canForward();
    default:
        return {};
    }
}

QHash<int, QByteArray> TabsModel::roleNames() const
{
    return {{IdRole, "tabId"},          {FolderRole, "folder"},   {TitleRole, "title"},         {PinnedRole, "pinned"},
            {CurrentRole, "current"},   {CanBackRole, "canBack"}, {CanForwardRole, "canForward"}};
}

QString TabsModel::currentFolder() const
{
    return m_current >= 0 && m_current < m_tabs.size() ? m_tabs.at(m_current).folder() : QString();
}

int TabsModel::indexOfId(quint64 id) const
{
    for (int i = 0; i < m_tabs.size(); ++i)
        if (m_tabs.at(i).id == id)
            return i;
    return -1;
}

QString TabsModel::titleOf(const QString &folder)
{
    if (folder.isEmpty())
        return {};
    if (folder.startsWith(QLatin1String("recent:")))
        return tr("最近");
    if (folder == QLatin1String("/"))
        return folder;
    const QString clean = QDir::cleanPath(folder);
    return clean.mid(clean.lastIndexOf(QLatin1Char('/')) + 1);
}

int TabsModel::pinnedCount() const
{
    int n = 0;
    while (n < m_tabs.size() && m_tabs.at(n).pinned)
        ++n;
    return n;
}

int TabsModel::put(Tab tab, int at)
{
    const int pins = pinnedCount();
    at = tab.pinned ? qBound(0, at, pins) : qBound(pins, at, qMax(pins, int(m_tabs.size())));
    beginInsertRows({}, at, at);
    m_tabs.insert(at, tab);
    endInsertRows();
    if (m_current < 0) {
        m_current = at;
        emit currentChanged();
        emit currentFolderChanged();
        changed(at);
    } else if (at <= m_current) {
        ++m_current; // the same tab stays in front
        emit currentChanged();
    }
    emit countChanged();
    return at;
}

int TabsModel::open(const QString &folder, int at, bool show, quint64 id)
{
    Tab t;
    t.id = id;
    if (!folder.isEmpty()) {
        t.history.append(key(folder));
        t.pos = 0;
    }
    const int i = put(t, at);
    if (show)
        setCurrent(i);
    return i;
}

TabsModel::Tab TabsModel::take(int i)
{
    if (i < 0 || i >= m_tabs.size())
        return {};
    const quint64 wasId = m_current >= 0 ? m_tabs.at(m_current).id : 0;
    const QString wasFolder = currentFolder();
    const bool wasCurrent = i == m_current;
    beginRemoveRows({}, i, i);
    Tab t = m_tabs.takeAt(i);
    endRemoveRows();
    if (m_tabs.isEmpty())
        m_current = -1;
    else if (wasCurrent)
        m_current = qBound(0, i, int(m_tabs.size()) - 1); // the next one, else the last one
    else if (m_current > i)
        --m_current;
    emit countChanged();
    emit currentChanged();
    if (wasCurrent && m_current >= 0)
        changed(m_current);
    currentMaybeChanged(wasId, wasFolder);
    return t;
}

void TabsModel::clear()
{
    if (m_tabs.isEmpty())
        return;
    beginResetModel();
    m_tabs.clear();
    m_current = -1;
    endResetModel();
    emit countChanged();
    emit currentChanged();
    emit currentFolderChanged();
}

void TabsModel::setCurrent(int i)
{
    if (i < 0 || i >= m_tabs.size() || i == m_current)
        return;
    const int was = m_current;
    m_current = i;
    if (was >= 0)
        changed(was);
    changed(i);
    emit currentChanged();
    // also for another tab on the same folder: its own history, the pane follows it
    emit currentFolderChanged();
}

int TabsModel::clampMove(int from, int to) const
{
    const int pins = pinnedCount();
    to = qBound(0, to, qMax(0, int(m_tabs.size()) - 1));
    if (from >= 0 && from < m_tabs.size() && m_tabs.at(from).pinned)
        return qMin(to, qMax(0, pins - 1));
    return qMax(to, pins);
}

int TabsModel::indexAfterMove(int ix, int from, int to)
{
    if (ix == from)
        return to;
    if (from < ix && ix <= to)
        return ix - 1;
    if (to <= ix && ix < from)
        return ix + 1;
    return ix;
}

int TabsModel::move(int from, int to)
{
    if (from < 0 || from >= m_tabs.size())
        return from;
    to = clampMove(from, to);
    if (from == to)
        return from;
    // beginMoveRows counts the destination before the move: moving down it is one past the place
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_tabs.move(from, to);
    endMoveRows();
    const int now = indexAfterMove(m_current, from, to);
    if (now != m_current) {
        m_current = now;
        emit currentChanged();
    }
    return to;
}

int TabsModel::togglePin(int i)
{
    if (i < 0 || i >= m_tabs.size())
        return i;
    m_tabs[i].pinned = !m_tabs.at(i).pinned;
    if (!m_tabs.at(i).pinned)
        m_tabs[i].name.clear(); // the name goes with the pin
    changed(i);
    // the flag is already flipped: the count now includes (or leaves out) this tab
    int pinned = 0;
    for (const Tab &t : std::as_const(m_tabs))
        pinned += t.pinned ? 1 : 0;
    const int to = m_tabs.at(i).pinned ? pinned - 1 : pinned;
    if (to == i)
        return i;
    beginMoveRows({}, i, i, {}, to > i ? to + 1 : to);
    m_tabs.move(i, to);
    endMoveRows();
    const int now = indexAfterMove(m_current, i, to);
    if (now != m_current) {
        m_current = now;
        emit currentChanged();
    }
    return to;
}

void TabsModel::record(const QString &folder)
{
    if (m_current < 0)
        return;
    Tab &t = m_tabs[m_current];
    const QString clean = key(folder);
    t.history = t.history.mid(0, t.pos + 1);
    if (t.history.isEmpty() || t.history.constLast() != clean)
        t.history.append(clean);
    t.pos = t.history.size() - 1;
    changed(m_current);
    emit currentFolderChanged();
}

QString TabsModel::step(int n)
{
    if (m_current < 0 || n == 0)
        return {};
    const qsizetype to = m_tabs.at(m_current).pos + n;
    if (to < 0 || to >= m_tabs.at(m_current).history.size())
        return {};
    m_tabs[m_current].pos = to;
    changed(m_current);
    emit currentFolderChanged();
    return currentFolder();
}

QString TabsModel::back()
{
    if (m_current < 0 || !m_tabs.at(m_current).canBack())
        return {};
    --m_tabs[m_current].pos;
    changed(m_current);
    emit currentFolderChanged();
    return currentFolder();
}

QString TabsModel::forward()
{
    if (m_current < 0 || !m_tabs.at(m_current).canForward())
        return {};
    ++m_tabs[m_current].pos;
    changed(m_current);
    emit currentFolderChanged();
    return currentFolder();
}

void TabsModel::restore(int i, const QStringList &history, qsizetype pos)
{
    if (i < 0 || i >= m_tabs.size() || history.isEmpty())
        return;
    m_tabs[i].history = history;
    m_tabs[i].pos = qBound<qsizetype>(0, pos, history.size() - 1);
    changed(i);
    if (i == m_current)
        emit currentFolderChanged();
}

int TabsModel::showing(const QString &folder) const
{
    const QString k = key(folder);
    for (int i = 0; i < m_tabs.size(); ++i)
        if (!m_tabs.at(i).folder().isEmpty() && key(m_tabs.at(i).folder()) == k)
            return i;
    return -1;
}

QList<quint64> TabsModel::duplicates(int keep) const
{
    const auto stays = [&](int i) { return m_tabs.at(i).pinned || i == keep; };
    QSet<QString> held;
    for (int i = 0; i < m_tabs.size(); ++i)
        if (stays(i) && !m_tabs.at(i).folder().isEmpty())
            held.insert(key(m_tabs.at(i).folder()));
    QSet<QString> heldNow = held;
    QList<quint64> doomed;
    for (int i = 0; i < m_tabs.size(); ++i) {
        const QString folder = m_tabs.at(i).folder();
        if (folder.isEmpty() || stays(i))
            continue;
        const QString k = key(folder);
        if (held.contains(k) || heldNow.contains(k))
            doomed.append(m_tabs.at(i).id);
        else
            heldNow.insert(k);
    }
    return doomed;
}

void TabsModel::changed(int i)
{
    if (i >= 0 && i < m_tabs.size())
        emit dataChanged(index(i), index(i));
}

void TabsModel::currentMaybeChanged(quint64 wasId, const QString &wasFolder)
{
    const quint64 nowId = m_current >= 0 ? m_tabs.at(m_current).id : 0;
    if (nowId != wasId || currentFolder() != wasFolder)
        emit currentFolderChanged();
}

} // namespace erabu

namespace erabu {

void TabsModel::rename(int i, const QString &name)
{
    if (i < 0 || i >= m_tabs.size() || !m_tabs.at(i).pinned)
        return;
    const QString typed = name.trimmed();
    m_tabs[i].name = typed.isEmpty() || typed == titleOf(m_tabs.at(i).folder()) ? QString() : typed;
    changed(i);
}

} // namespace erabu
