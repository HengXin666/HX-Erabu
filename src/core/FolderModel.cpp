#include "FolderModel.h"

#include "DesktopFiles.h"
#include "IconTheme.h"
#include "NaturalSort.h"
#include "ThumbnailCache.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QThreadPool>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace erabu {

namespace {

QString themeIconUrl(const QString &name)
{
    return QStringLiteral("image://erabu-icon/") + name;
}

QString sizeText(qint64 bytes)
{
    return QLocale::system().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

} // namespace

QSet<QString> &FolderModel::decodableMimes()
{
    static QSet<QString> mimes;
    return mimes;
}

void FolderModel::setDecodableMimes(const QStringList &mimes)
{
    decodableMimes() = QSet<QString>(mimes.cbegin(), mimes.cend());
}

FolderModel::FolderModel(QObject *parent) : QAbstractListModel(parent)
{
    m_relist.setSingleShot(true);
    m_relist.setInterval(120);
    connect(&m_relist, &QTimer::timeout, this, &FolderModel::startListing);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_relist.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_relist.start(); });
}

FolderModel::~FolderModel() = default;

int FolderModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

const Entry *FolderModel::entry(int row) const
{
    return row >= 0 && row < m_rows.size() ? &m_rows.at(row) : nullptr;
}

QVariant FolderModel::data(const QModelIndex &index, int role) const
{
    const Entry *e = entry(index.row());
    if (!e)
        return {};
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
    case TitleRole: return e->name;
    case PathRole: return e->path;
    case UrlRole: return QUrl::fromLocalFile(e->path);
    case IsDirRole: return e->isDir;
    case SizeRole: return e->size;
    case SizeTextRole: return e->isDir ? QString() : sizeText(e->size);
    case ModifiedRole: return e->modified;
    case ModifiedTextRole: return QLocale::system().toString(e->modified, QStringLiteral("yyyy-MM-dd HH:mm"));
    case MimeRole: return e->mime;
    case IconRole: return e->icon;
    case ThumbRole:
    case SourceRole:
        return e->thumbable ? QStringLiteral("image://erabu-thumb/") + QString::fromUtf8(QUrl::toPercentEncoding(e->path, "/"))
                            : e->icon;
    case SubtitleRole: return e->isDir ? QString() : sizeText(e->size);
    case DimRole: return e->hidden || e->noise;
    case CompactRole: return !e->thumbable;
    case PackedTextRole: return e->isDir || e->packedSize < 0 ? QString() : sizeText(e->packedSize);
    case RatioTextRole:
        return e->isDir || e->packedSize < 0 || e->size <= 0 ? QString()
                                                              : QString::number(qRound(100.0 * double(e->packedSize) / double(e->size))) + u'%';
    case LockedRole: return e->locked;
    default: return {};
    }
}

QHash<int, QByteArray> FolderModel::roleNames() const
{
    return {{NameRole, "name"},         {PathRole, "path"},       {UrlRole, "url"},
            {IsDirRole, "isDir"},       {SizeRole, "size"},       {SizeTextRole, "sizeText"},
            {ModifiedRole, "modified"}, {ModifiedTextRole, "modifiedText"}, {MimeRole, "mime"},
            {IconRole, "icon"},         {ThumbRole, "thumb"},     {DimRole, "dim"},
            {SourceRole, "source"},     {TitleRole, "title"},     {SubtitleRole, "subtitle"},
            {CompactRole, "compact"},   {PackedTextRole, "packedText"}, {RatioTextRole, "ratioText"},
            {LockedRole, "locked"}};
}

QList<Entry> FolderModel::list(const QString &folder, const IconTheme *theme, const HideRules &rules, QString *error)
{
    QList<Entry> out;
    QFileInfoList infos;
    if (folder == QLatin1String(kRecentFolder)) {
        for (const RecentFile &r : readRecent(recentFile())) {
            const QFileInfo fi(r.path);
            if (fi.exists())
                infos.append(fi);
        }
    } else {
        const QDir dir(folder);
        if (!dir.exists()) {
            if (error)
                *error = QStringLiteral("not-found");
            return out;
        }
        infos = dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::NoSort);
        if (infos.isEmpty() && !dir.isReadable() && error)
            *error = QStringLiteral("denied");
    }
    out.reserve(infos.size());
    for (const QFileInfo &fi : infos) {
        Entry e;
        e.name = fi.fileName();
        e.path = fi.absoluteFilePath();
        e.isDir = fi.isDir();
        e.size = e.isDir ? 0 : fi.size();
        e.modified = fi.lastModified();
        e.hidden = e.name.startsWith(QLatin1Char('.'));
        e.noise = rules.hides(e.name);
        describe(e, theme);
        // a thumbnail only where one can be shown: images Qt decodes, else a cached thumbnail (videos, PDFs)
        e.thumbable = !e.isDir && (decodableMimes().contains(e.mime) || !thumbnailFile(e.path).isEmpty());
        out.append(std::move(e));
    }
    return out;
}

void FolderModel::describe(Entry &e, const IconTheme *theme)
{
    static const QMimeDatabase db;
    if (e.isDir) {
        e.mime = QStringLiteral("inode/directory");
        const QString svg = theme ? theme->folderIcon(e.name) : QString();
        e.icon = svg.isEmpty() ? themeIconUrl(QStringLiteral("folder")) : QUrl::fromLocalFile(svg).toString();
        return;
    }
    const QMimeType mt = db.mimeTypeForFile(e.name, QMimeDatabase::MatchExtension);
    e.mime = mt.name();
    const QString svg = theme ? theme->fileIcon(e.name) : QString();
    e.icon = svg.isEmpty() ? themeIconUrl(mt.iconName()) : QUrl::fromLocalFile(svg).toString();
}

void FolderModel::showEntries(const QString &folder, const QList<Entry> &entries, bool loading, const QString &error)
{
    if (folder != m_folder || !m_external) {
        if (!m_watcher.directories().isEmpty())
            m_watcher.removePaths(m_watcher.directories());
        if (!m_watcher.files().isEmpty())
            m_watcher.removePaths(m_watcher.files());
        m_relist.stop();
        ++m_generation; // a disk listing still running for the old folder is dropped
        m_external = true;
        m_folder = folder;
        m_text.clear();
        emit filterTextChanged();
        emit folderChanged();
        beginResetModel();
        m_all.clear();
        m_rows.clear();
        endResetModel();
    }
    m_all = entries;
    m_error = error;
    const bool was = m_loading;
    m_loading = loading;
    apply(false);
    if (was != loading)
        emit loadingChanged();
    if (!loading)
        emit listed();
}

void FolderModel::setFolder(const QString &folder)
{
    const QString clean = folder.isEmpty() || folder == QLatin1String(kRecentFolder) ? folder : QDir::cleanPath(folder);
    if (clean == m_folder && !m_external)
        return;
    m_external = false;
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    m_folder = clean;
    m_text.clear();
    emit filterTextChanged();
    emit folderChanged();
    beginResetModel();
    m_all.clear();
    m_rows.clear();
    endResetModel();
    emit countChanged();
    if (!m_folder.isEmpty()) {
        m_watcher.addPath(m_folder == QLatin1String(kRecentFolder) ? recentFile() : m_folder);
        startListing();
    }
}

void FolderModel::reload()
{
    startListing();
}

void FolderModel::startListing()
{
    if (m_folder.isEmpty() || m_external)
        return;
    const quint64 gen = ++m_generation;
    if (!m_loading) {
        m_loading = true;
        emit loadingChanged();
    }
    QPointer<FolderModel> self(this);
    const QString folder = m_folder;
    const HideRules rules = m_rules;
    QSharedPointer<const IconTheme> theme = m_theme;
    QThreadPool::globalInstance()->start([self, gen, folder, rules, theme] {
        QString error;
        QList<Entry> entries = list(folder, theme.data(), rules, &error);
        QMetaObject::invokeMethod(
            qApp, [self, gen, entries = std::move(entries), error] {
                if (self)
                    self->finishListing(gen, entries, error);
            },
            Qt::QueuedConnection);
    });
}

void FolderModel::finishListing(quint64 generation, const QList<Entry> &entries, const QString &error)
{
    if (generation != m_generation)
        return;
    m_all = entries;
    m_error = error;
    m_loading = false;
    apply(false);
    emit loadingChanged();
    emit listed();
}

bool FolderModel::accepts(const Entry &e) const
{
    if (e.hidden && !m_showHidden)
        return false;
    if (e.noise && !m_showNoise)
        return false;
    if (m_dirsOnly && !e.isDir)
        return false;
    if (!e.isDir && !m_type.matches(e.name, e.mime))
        return false;
    return m_text.isEmpty() || e.name.contains(m_text, Qt::CaseInsensitive);
}

QList<Entry> FolderModel::sorted(QList<Entry> rows) const
{
    const QString key = m_sortKey;
    const bool asc = m_ascending;
    std::stable_sort(rows.begin(), rows.end(), [&](const Entry &a, const Entry &b) {
        if (a.isDir != b.isDir)
            return a.isDir;
        int c = 0;
        if (key == QLatin1String("size"))
            c = a.size < b.size ? -1 : a.size > b.size ? 1 : 0;
        else if (key == QLatin1String("modified"))
            c = a.modified < b.modified ? -1 : a.modified > b.modified ? 1 : 0;
        else if (key == QLatin1String("type"))
            c = a.mime.compare(b.mime);
        if (c == 0)
            c = naturalCompare(a.name, b.name);
        return asc ? c < 0 : c > 0;
    });
    return rows;
}

// Moves m_rows to the filtered and sorted m_all with row inserts and removals, so views keep their scroll
// position and selection; falls back to a reset when the surviving rows changed order
void FolderModel::apply(bool forceReset)
{
    QList<Entry> next;
    int hidden = 0;
    for (const Entry &e : m_all) {
        if (accepts(e))
            next.append(e);
        else if (e.hidden || e.noise)
            ++hidden;
    }
    next = sorted(std::move(next));
    m_hiddenCount = hidden;

    QHash<QString, qsizetype> nextPos;
    for (qsizetype i = 0; i < next.size(); ++i)
        nextPos.insert(next[i].path, i);
    bool reset = forceReset || m_rows.isEmpty();
    if (!reset) {
        qsizetype last = -1;
        for (const Entry &e : std::as_const(m_rows)) {
            const qsizetype p = nextPos.value(e.path, -1);
            if (p < 0)
                continue;
            if (p < last) {
                reset = true;
                break;
            }
            last = p;
        }
    }
    if (reset) {
        beginResetModel();
        m_rows = std::move(next);
        endResetModel();
        emit countChanged();
        return;
    }
    for (qsizetype i = m_rows.size() - 1; i >= 0; --i) {
        if (!nextPos.contains(m_rows[i].path)) {
            beginRemoveRows({}, static_cast<int>(i), static_cast<int>(i));
            m_rows.removeAt(i);
            endRemoveRows();
        }
    }
    for (qsizetype i = 0; i < next.size(); ++i) {
        if (i < m_rows.size() && m_rows[i].path == next[i].path) {
            const Entry &o = m_rows[i];
            if (o.size != next[i].size || o.modified != next[i].modified || o.icon != next[i].icon || o.locked != next[i].locked) {
                m_rows[i] = next[i];
                emit dataChanged(index(static_cast<int>(i)), index(static_cast<int>(i)));
            }
            continue;
        }
        beginInsertRows({}, static_cast<int>(i), static_cast<int>(i));
        m_rows.insert(i, next[i]);
        endInsertRows();
    }
    emit countChanged();
}

void FolderModel::setShowHidden(bool on)
{
    if (on == m_showHidden)
        return;
    m_showHidden = on;
    emit showHiddenChanged();
    apply(false);
}

void FolderModel::setShowNoise(bool on)
{
    if (on == m_showNoise)
        return;
    m_showNoise = on;
    emit showNoiseChanged();
    apply(false);
}

void FolderModel::setDirectoriesOnly(bool on)
{
    if (on == m_dirsOnly)
        return;
    m_dirsOnly = on;
    emit directoriesOnlyChanged();
    apply(false);
}

void FolderModel::setFilterText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    emit filterTextChanged();
    apply(false);
}

void FolderModel::setTypeFilter(const FileFilter &filter)
{
    m_type = FilterMatcher(filter);
    apply(false);
}

void FolderModel::sortBy(const QString &key, bool ascending)
{
    if (key == m_sortKey && ascending == m_ascending)
        return;
    m_sortKey = key;
    m_ascending = ascending;
    emit sortChanged();
    apply(true);
}

QVariantMap FolderModel::get(int row) const
{
    QVariantMap m;
    if (!entry(row))
        return m;
    const QModelIndex i = index(row);
    const auto roles = roleNames();
    for (auto it = roles.constBegin(); it != roles.constEnd(); ++it)
        m.insert(QString::fromUtf8(it.value()), data(i, it.key()));
    return m;
}

int FolderModel::indexOfName(const QString &name) const
{
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].name == name)
            return static_cast<int>(i);
    }
    return -1;
}

} // namespace erabu
