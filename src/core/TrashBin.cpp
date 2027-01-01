#include "TrashBin.h"

#include "NaturalSort.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <QStorageInfo>
#include <QUrl>

#include <algorithm>

#include <unistd.h>

namespace erabu {

namespace {

qint64 sizeOf(const QString &path)
{
    const QFileInfo fi(path);
    if (fi.isSymLink() || !fi.isDir())
        return fi.isSymLink() ? 0 : fi.size();
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (!it.fileInfo().isSymLink())
            total += it.fileInfo().size();
    }
    return total;
}

QString topdirOf(const QString &trash)
{
    // $topdir/.Trash/$uid or $topdir/.Trash-$uid; the home trash's paths are absolute
    const QFileInfo fi(trash);
    if (fi.fileName().startsWith(QLatin1String(".Trash-")))
        return fi.absolutePath();
    if (QFileInfo(fi.absolutePath()).fileName() == QLatin1String(".Trash"))
        return QFileInfo(fi.absolutePath()).absolutePath();
    return {};
}

} // namespace

TrashBin::TrashBin(QObject *parent) : QAbstractListModel(parent) {}

QStringList TrashBin::trashDirs()
{
    QStringList out{Trash::homeTrash()};
    const QString uid = QString::number(::getuid());
    for (const QStorageInfo &s : QStorageInfo::mountedVolumes()) {
        const QString root = s.rootPath();
        if (root == QLatin1String("/"))
            continue;
        for (const QString &d : {root + QStringLiteral("/.Trash/") + uid, root + QStringLiteral("/.Trash-") + uid}) {
            if (QFileInfo(d + QStringLiteral("/info")).isDir() && !out.contains(d))
                out.append(d);
        }
    }
    return out;
}

bool TrashBin::parseInfo(const QByteArray &text, const QString &topdir, QString *path, QDateTime *when)
{
    bool inGroup = false;
    QString p;
    QDateTime d;
    for (const QByteArray &raw : text.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) {
            inGroup = line == "[Trash Info]";
            continue;
        }
        if (!inGroup)
            continue;
        if (line.startsWith("Path="))
            p = QUrl::fromPercentEncoding(line.mid(5));
        else if (line.startsWith("DeletionDate="))
            d = QDateTime::fromString(QString::fromLatin1(line.mid(13)), Qt::ISODate);
    }
    if (p.isEmpty())
        return false;
    if (!p.startsWith(QLatin1Char('/')))
        p = QDir::cleanPath(topdir + QLatin1Char('/') + p);
    *path = p;
    *when = d;
    return true;
}

void TrashBin::reload()
{
    beginResetModel();
    m_items.clear();
    for (const QString &trash : m_dirs.isEmpty() ? trashDirs() : m_dirs) {
        const QString top = topdirOf(trash);
        const QDir info(trash + QStringLiteral("/info"));
        for (const QFileInfo &fi : info.entryInfoList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden)) {
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly))
                continue;
            Item it;
            if (!parseInfo(f.readAll(), top, &it.t.originalPath, &it.deleted))
                continue;
            it.t.infoPath = fi.absoluteFilePath();
            it.t.trashedPath = trash + QStringLiteral("/files/") + fi.completeBaseName();
            const QFileInfo item(it.t.trashedPath);
            if (!item.exists() && !item.isSymLink())
                continue;
            it.name = QFileInfo(it.t.originalPath).fileName();
            it.dir = item.isDir() && !item.isSymLink();
            it.size = sizeOf(it.t.trashedPath);
            m_items.append(it);
        }
    }
    m_shown.clear();
    endResetModel();
    arrange();
}

void TrashBin::arrange()
{
    beginResetModel();
    m_shown.clear();
    const QString f = m_filter.trimmed();
    for (int i = 0; i < m_items.size(); ++i) {
        const Item &it = m_items.at(i);
        if (f.isEmpty() || it.name.contains(f, Qt::CaseInsensitive) || it.t.originalPath.contains(f, Qt::CaseInsensitive))
            m_shown.append(i);
    }
    const auto less = [&](int a, int b) {
        const Item &x = m_items.at(a), &y = m_items.at(b);
        int c = 0;
        if (m_sortKey == QLatin1String("name"))
            c = naturalCompare(x.name, y.name);
        else if (m_sortKey == QLatin1String("from"))
            c = naturalCompare(QFileInfo(x.t.originalPath).absolutePath(), QFileInfo(y.t.originalPath).absolutePath());
        else if (m_sortKey == QLatin1String("size"))
            c = x.size < y.size ? -1 : x.size > y.size ? 1 : 0;
        else
            c = x.deleted < y.deleted ? -1 : x.deleted > y.deleted ? 1 : 0;
        if (c == 0)
            c = naturalCompare(x.name, y.name);
        return m_ascending ? c < 0 : c > 0;
    };
    std::stable_sort(m_shown.begin(), m_shown.end(), less);
    endResetModel();
    emit countChanged();
}

void TrashBin::setFilter(const QString &f)
{
    if (m_filter == f)
        return;
    m_filter = f;
    arrange();
}

void TrashBin::sortBy(const QString &key)
{
    if (key == m_sortKey)
        m_ascending = !m_ascending;
    else {
        m_sortKey = key;
        m_ascending = key == QLatin1String("name") || key == QLatin1String("from");
    }
    emit sortChanged();
    arrange();
}

QString TrashBin::summary() const
{
    qint64 bytes = 0;
    for (int i : m_shown)
        bytes += m_items.at(i).size;
    return tr("%1 个项目，共 %2").arg(m_shown.size()).arg(QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat));
}

QVariant TrashBin::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_shown.size())
        return {};
    const Item &it = m_items.at(m_shown.at(index.row()));
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return it.name;
    case FromRole: return QFileInfo(it.t.originalPath).absolutePath();
    case DeletedRole: return it.deleted;
    case DeletedTextRole: return QLocale().toString(it.deleted, QLocale::ShortFormat);
    case SizeRole: return it.size;
    case SizeTextRole: return it.dir ? QString() : QLocale().formattedDataSize(it.size, 1, QLocale::DataSizeTraditionalFormat);
    case PathRole: return it.t.trashedPath;
    case IsDirRole: return it.dir;
    case OriginalRole: return it.t.originalPath;
    case IconNameRole: return it.dir ? QStringLiteral("folder") : QStringLiteral("file");
    }
    return {};
}

QHash<int, QByteArray> TrashBin::roleNames() const
{
    return {{NameRole, "name"}, {FromRole, "from"}, {DeletedRole, "deleted"}, {DeletedTextRole, "deletedText"},
            {SizeRole, "size"}, {SizeTextRole, "sizeText"}, {PathRole, "path"}, {IsDirRole, "isDir"}, {OriginalRole, "original"}, {IconNameRole, "iconName"}};
}

QStringList TrashBin::pathsOf(const QList<int> &rows) const
{
    QStringList out;
    for (int r : rows) {
        if (r >= 0 && r < m_shown.size())
            out.append(m_items.at(m_shown.at(r)).t.trashedPath);
    }
    return out;
}

int TrashBin::act(const QStringList &paths, bool back)
{
    int ok = 0;
    QStringList failed;
    // restore_undo.rs Restoring::of: nothing in any of the places, each place once, its folder there
    const auto gone = [](const QString &p) { const QFileInfo f(p); return !f.exists() && !f.isSymLink(); };
    QList<std::pair<QString, QString>> moving; // (in the trash, the place)
    bool allNew = true;
    if (back) {
        QSet<QString> places;
        for (const Item &it : std::as_const(m_items)) {
            if (!paths.contains(it.t.trashedPath))
                continue;
            const QString place = QDir::cleanPath(it.t.originalPath);
            moving.append({it.t.trashedPath, place});
            if (places.contains(place) || !gone(place) || !QFileInfo(QFileInfo(place).absolutePath()).isDir())
                allNew = false;
            places.insert(place);
        }
    }
    for (const Item &it : std::as_const(m_items)) {
        if (!paths.contains(it.t.trashedPath))
            continue;
        bool done = false;
        if (back) {
            done = Trash::restore(it.t);
        } else {
            const QFileInfo fi(it.t.trashedPath);
            done = fi.isDir() && !fi.isSymLink() ? QDir(it.t.trashedPath).removeRecursively() : QFile::remove(it.t.trashedPath);
            if (done)
                QFile::remove(it.t.infoPath);
        }
        if (done)
            ++ok;
        else
            failed.append(it.name);
    }
    QString text = back ? tr("已还原 %1 个项目").arg(ok) : tr("已永久删除 %1 个项目").arg(ok);
    if (!failed.isEmpty())
        text += back ? tr("；%1 个无法还原").arg(failed.size()) : tr("；%1 个无法删除").arg(failed.size());
    emit done(text, failed.isEmpty());
    if (back) {
        // Restoring::over: what left the trash was restored; undoable when it was all new and is all there
        QStringList restored;
        for (const auto &[now, place] : std::as_const(moving)) {
            if (gone(now))
                restored.append(place);
        }
        if (!restored.isEmpty())
            emit this->restored(restored, allNew && std::none_of(restored.cbegin(), restored.cend(), gone));
    }
    reload();
    return ok;
}

int TrashBin::restore(const QStringList &paths) { return act(paths, true); }
int TrashBin::purge(const QStringList &paths) { return act(paths, false); }

int TrashBin::restoreAll()
{
    QStringList all;
    for (const Item &it : std::as_const(m_items))
        all.append(it.t.trashedPath);
    return act(all, true);
}

int TrashBin::empty()
{
    QStringList all;
    for (const Item &it : std::as_const(m_items))
        all.append(it.t.trashedPath);
    return act(all, false);
}

QString TrashBin::originalFolder(const QString &trashedPath) const
{
    for (const Item &it : m_items) {
        if (it.t.trashedPath == trashedPath)
            return QFileInfo(it.t.originalPath).absolutePath();
    }
    return {};
}

} // namespace erabu
