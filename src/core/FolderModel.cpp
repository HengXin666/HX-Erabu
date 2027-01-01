#include "FolderModel.h"

#include "FolderSizes.h"
#include "FolderWorker.h"
#include "ListText.h"
#include "TagColors.h"
#include "IconTheme.h"
#include "ThumbnailCache.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QDir>
#include <QLocale>
#include <QMimeDatabase>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace erabu {

namespace {

QString themeIconUrl(const QString &name)
{
    return QStringLiteral("image://erabu-icon/") + name;
}

// Arke's Size column (crates/core/src/format.rs:41-52 format_size_column, base 1024): "17 KB", "1.8 KB", "0 B"
QString sizeText(qint64 bytes)
{
    return listtext::size(bytes);
}

QDateTime timeOf(qint64 ms)
{
    return ms == kUnknownTime ? QDateTime() : QDateTime::fromMSecsSinceEpoch(ms);
}

QString mimeIconName(const QString &mime)
{
    static const QMimeDatabase db;
    return db.mimeTypeForName(mime).iconName();
}

constexpr qsizetype kLazyCap = 4096;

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
    m_thread.setObjectName(QStringLiteral("erabu-folder"));
    m_worker = new FolderWorker([this](Update u) {
        // worker thread: hand the update to this object's thread; dropped if this model is gone by then
        QMetaObject::invokeMethod(
            this, [this, u = std::move(u)]() mutable { applyUpdate(std::move(u)); }, Qt::QueuedConnection);
    });
    m_worker->moveToThread(&m_thread);
    m_sizes = new FolderSizes(this);
    connect(m_sizes, &FolderSizes::sized, this, &FolderModel::onSized);
    connect(m_sizes, &FolderSizes::queued, this, [this] {
        // rows whose folders wait show "…" or their older size dimmed (cells.rs:823-837 size_text)
        if (rowCount() > 0)
            emit dataChanged(index(0), index(rowCount() - 1), {SizeTextRole, SizeSubtleRole, SubtitleRole});
    });
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start(QThread::LowPriority);
}

FolderModel::~FolderModel()
{
    // the rows are freed on the worker (100k entries took 59 ms on the GUI thread)
    QMetaObject::invokeMethod(m_worker, [w = m_worker, t = &m_thread, v = std::exchange(m_view, nullptr)]() mutable {
        v.reset();
        w->close();
        t->quit(); // after the frees above, in this queue's order
    }, Qt::QueuedConnection);
    m_thread.wait();
}

int FolderModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() || !m_view ? 0 : m_view->size();
}

const Entry *FolderModel::entry(int row) const
{
    return m_view && row >= 0 && row < m_view->size() ? &m_view->at(row) : nullptr;
}

QString FolderModel::pathOf(int row) const
{
    return entry(row) ? m_view->store->path(m_view->rows[size_t(row)]) : QString();
}

FolderModel::Lazy &FolderModel::lazy(int row) const
{
    const QString path = pathOf(row);
    if (auto it = m_lazy.find(path); it != m_lazy.end())
        return *it;
    if (m_lazy.size() >= kLazyCap)
        m_lazy.clear();
    const Entry &e = m_view->at(row);
    Lazy l;
    l.mime = mimeForName(e.name, e.isDir);
    if (e.isDir) {
        const QString svg = m_theme ? m_theme->folderIcon(e.name) : QString();
        l.icon = svg.isEmpty() ? themeIconUrl(QStringLiteral("folder")) : QUrl::fromLocalFile(svg).toString();
    } else {
        const QString svg = m_theme ? m_theme->fileIcon(e.name) : QString();
        l.icon = svg.isEmpty() ? themeIconUrl(mimeIconName(l.mime)) : QUrl::fromLocalFile(svg).toString();
        // a thumbnail only where one can be shown: images Qt decodes, else a cached thumbnail (videos, PDFs);
        // probed here, for rows a view shows, instead of for every file while listing
        l.thumbable = !m_external && (decodableMimes().contains(l.mime) || !thumbnailFile(path).isEmpty());
    }
    return *m_lazy.insert(path, std::move(l));
}

QVariant FolderModel::data(const QModelIndex &index, int role) const
{
    const Entry *e = entry(index.row());
    if (!e)
        return {};
    const int row = index.row();
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
    case TitleRole: return e->name;
    case PathRole: return pathOf(row);
    case UrlRole: return QUrl::fromLocalFile(pathOf(row));
    case IsDirRole: return e->isDir;
    case SizeRole: return e->size;
    case SizeTextRole:
    case SubtitleRole: return sizeCell(row, false);
    case SizeSubtleRole: return sizeCell(row, true);
    case ModifiedRole: return timeOf(e->mtime);
    // Arke's date cells (details.rs:537-546, 867-917 DateTexts): the short form ("昨天 17:40") unless full dates are on
    case ModifiedTextRole: return listtext::shortTime(timeOf(e->mtime), QDateTime::currentDateTime());
    case ModifiedFullTextRole: return listtext::fullTime(timeOf(e->mtime));
    case CreatedRole: return timeOf(e->btime);
    case CreatedTextRole: return listtext::shortTime(timeOf(e->btime), QDateTime::currentDateTime());
    case CreatedFullTextRole: return listtext::fullTime(timeOf(e->btime));
    case TypeTextRole: return listtext::typeLabel(e->name, e->isDir, e->isLink);
    case ExtensionTextRole: return listtext::extension(e->name, e->isDir);
    case PermissionsTextRole: return m_external ? QString() : listtext::permissions(e->mode);
    case IsLinkRole: return e->isLink;
    case LinkTargetRole: {
        // the Link target column (details.rs:712-804); Arke reads it in the background, here on first show
        if (!e->isLink || m_external)
            return QString();
        Lazy &l = lazy(row);
        if (!l.linkRead) {
            l.linkRead = true;
            l.linkTarget = QFile::symLinkTarget(pathOf(row));
        }
        return l.linkTarget;
    }
    case TagsRole: {
        // the tags' bookmarks after the name (view/tag_marks.rs), read from user.xdg.tags when the row first shows
        if (m_external)
            return QVariantList();
        Lazy &l = lazy(row);
        if (!l.tagsRead) {
            l.tagsRead = true;
            l.tags = TagColors::readNames(pathOf(row));
        }
        QVariantList out;
        for (const QString &t : std::as_const(l.tags))
            out << QVariantMap{{QStringLiteral("name"), t},
                               {QStringLiteral("color"), m_tagColors ? m_tagColors->colorOf(t) : TagColors::set().first()}};
        return out;
    }
    case GroupRole: return m_grouped ? groupOf(*e) : QString();
    case MimeRole: return lazy(row).mime;
    case IconRole: return e->locked ? themeIconUrl(QStringLiteral("object-locked")) : lazy(row).icon;
    case ThumbRole:
    case SourceRole: {
        const Lazy &l = lazy(row);
        if (e->locked)
            return themeIconUrl(QStringLiteral("object-locked"));
        return l.thumbable ? QStringLiteral("image://erabu-thumb/") + QString::fromUtf8(QUrl::toPercentEncoding(pathOf(row), "/"))
                           : l.icon;
    }
    case DimRole: return e->hidden || e->noise;
    case CompactRole: return !lazy(row).thumbable;
    case PackedTextRole: return e->isDir || e->packed < 0 ? QString() : sizeText(e->packed);
    case RatioTextRole:
        // what compressing saves, as Arke's (and File Explorer's) "Ratio" column has it (Arke archive_fs.rs saved_percent)
        return e->isDir || e->packed < 0 || e->size <= 0
                   ? QString()
                   : QString::number((std::max<qint64>(0, e->size - e->packed) * 100) / e->size) + u'%';
    case LockedRole: return e->locked;
    case MarkRole: return m_marks.value(e->name);
    case MarkTextRole: {
        const QString m = m_marks.value(e->name);
        return m == QLatin1String("unique") ? tr("仅此侧") : m == QLatin1String("newer") ? tr("较新")
             : m == QLatin1String("older") ? tr("较旧") : m == QLatin1String("differs") ? tr("不同") : QString();
    }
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
            {LockedRole, "locked"},     {CreatedRole, "created"}, {CreatedTextRole, "createdText"},
            {TypeTextRole, "typeText"}, {ExtensionTextRole, "extensionText"}, {PermissionsTextRole, "permissionsText"},
            {IsLinkRole, "isLink"},     {LinkTargetRole, "linkTarget"}, {TagsRole, "tags"},
            {SizeSubtleRole, "sizeSubtle"}, {GroupRole, "group"}, {ModifiedFullTextRole, "modifiedFullText"},
            {CreatedFullTextRole, "createdFullText"},
            {MarkRole, "mark"},       {MarkTextRole, "markText"}};
}

QList<Entry> FolderModel::list(const QString &folder, const IconTheme *, const HideRules &rules, QString *error)
{
    std::vector<Entry> v = listFolder(folder, rules, error);
    return QList<Entry>(std::make_move_iterator(v.begin()), std::make_move_iterator(v.end()));
}

void FolderModel::release(std::vector<ViewPtr> views)
{
    if (views.empty())
        return;
    QMetaObject::invokeMethod(m_worker, [v = std::move(views)]() mutable { v.clear(); }, Qt::QueuedConnection);
}

void FolderModel::setFolder(const QString &folder)
{
    const QString clean = folder.isEmpty() || folder == QLatin1String(kRecentFolder) ? folder : QDir::cleanPath(folder);
    if (clean == m_folder && !m_external)
        return;
    m_external = false;
    m_folder = clean;
    m_sizes->cancel();
    if (m_total)
        m_total->cancel();
    m_walkable = -1;
    m_marks.clear();
    m_params.text.clear();
    m_params.dirSizes.reset();
    ++m_session;
    ++m_paramsSeq;
    emit filterTextChanged();
    emit folderChanged();
    beginResetModel();
    release({std::exchange(m_view, nullptr)});
    m_lazy.clear();
    endResetModel();
    emit countChanged();
    m_error.clear();
    m_loading = !m_folder.isEmpty();
    m_settled = m_folder.isEmpty();
    emit loadingChanged();
    QMetaObject::invokeMethod(m_worker, [w = m_worker, s = m_session, f = m_folder, p = m_params, q = m_paramsSeq] {
        w->open(s, f, p, q);
    }, Qt::QueuedConnection);
}

void FolderModel::showEntries(const QString &folder, std::vector<Entry> entries, bool loading, const QString &error)
{
    if (folder != m_folder || !m_external) {
        m_external = true;
        m_folder = folder;
        m_params.text.clear();
        ++m_session;
        ++m_paramsSeq;
        emit filterTextChanged();
        emit folderChanged();
        beginResetModel();
        release({std::exchange(m_view, nullptr)});
        m_lazy.clear();
        endResetModel();
        emit countChanged();
    }
    m_settled = false;
    QMetaObject::invokeMethod(m_worker, [w = m_worker, s = m_session, f = m_folder, e = std::move(entries), p = m_params,
                                         q = m_paramsSeq, loading, error]() mutable {
        w->show(s, f, std::move(e), p, q, loading, error);
    }, Qt::QueuedConnection);
}

void FolderModel::reload()
{
    if (m_folder.isEmpty())
        return;
    // F5 works every folder size out again (sizes.rs: "F5 recomputes everything")
    FolderSizes::refresh();
    m_settled = false;
    QMetaObject::invokeMethod(m_worker, &FolderWorker::reload, Qt::QueuedConnection);
}

void FolderModel::pushParams()
{
    ++m_paramsSeq;
    if (m_folder.isEmpty())
        return;
    m_settled = false;
    QMetaObject::invokeMethod(m_worker, [w = m_worker, p = m_params, q = m_paramsSeq] { w->setParams(q, p); },
                              Qt::QueuedConnection);
}

// Replays the worker's steps. Each step's model signals go out with the View it names, so a view never reads a row
// that does not exist yet. Updates of an older folder are dropped whole; the views replaced are freed on the worker
void FolderModel::applyUpdate(Update u)
{
    std::vector<ViewPtr> garbage;
    if (u.session != m_session) {
        for (Step &s : u.steps)
            garbage.push_back(std::move(s.after));
        release(std::move(garbage));
        return;
    }
    const int before = rowCount();
    const int hiddenBefore = hiddenCount();
    if (u.base != m_view.get() && !u.steps.empty()) {
        // not the View the worker planned from (it never happens in order; be safe): start over from its result
        const ViewPtr last = u.steps.back().after;
        u.steps = {{Step::Reset, 0, last->size() - 1, last}};
    }
    if (u.changedNames)
        m_lazy.clear();
    const bool moves = std::any_of(u.steps.cbegin(), u.steps.cend(), [](const Step &s) {
        return s.kind == Step::Insert || s.kind == Step::Remove || s.kind == Step::Layout;
    });
    if (moves)
        emit aboutToReorder();
    for (Step &s : u.steps) {
        garbage.push_back(m_view);
        switch (s.kind) {
        case Step::Swap: m_view = std::move(s.after); break;
        case Step::Reset:
            beginResetModel();
            m_view = std::move(s.after);
            endResetModel();
            break;
        case Step::Insert:
            beginInsertRows({}, s.first, s.last);
            m_view = std::move(s.after);
            endInsertRows();
            break;
        case Step::Remove:
            beginRemoveRows({}, s.first, s.last);
            m_view = std::move(s.after);
            endRemoveRows();
            break;
        case Step::Layout:
            emit layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
            m_view = std::move(s.after);
            emit layoutChanged({}, QAbstractItemModel::VerticalSortHint);
            break;
        case Step::Changed:
            m_view = std::move(s.after);
            if (s.last >= s.first) {
                // a listing's sizes and dates come in after its names: a grid of thumbnails shows neither, so it
                // rebinds nothing (an empty role list rebinds every role of every visible delegate)
                static const QList<int> statRoles{SizeRole, SizeTextRole, SubtitleRole, ModifiedRole, ModifiedTextRole,
                                                  CreatedRole, CreatedTextRole, PermissionsTextRole, GroupRole,
                                                  ModifiedFullTextRole, CreatedFullTextRole, TypeTextRole, IsLinkRole};
                emit dataChanged(index(s.first), index(s.last), s.statOnly ? statRoles : QList<int>{});
            }
            break;
        }
    }
    release(std::move(garbage));
    if (moves)
        emit reordered();
    if (rowCount() != before || hiddenCount() != hiddenBefore)
        emit countChanged();
    if (u.loading != m_loading || u.error != m_error) {
        m_loading = u.loading;
        m_error = u.error;
        emit loadingChanged();
    }
    if (u.listed) {
        emit listed();
        resortLater(); // a listing carries no folder sizes (sort_filter.rs:160-162)
    }
    const bool nowSettled = u.idle && u.paramsSeq == m_paramsSeq;
    if (nowSettled && !m_settled) {
        m_settled = true;
        emit settled();
    }
}

void FolderModel::setShowHidden(bool on)
{
    if (on == m_params.showHidden)
        return;
    m_params.showHidden = on;
    emit showHiddenChanged();
    pushParams();
}

void FolderModel::setShowNoise(bool on)
{
    if (on == m_params.showNoise)
        return;
    m_params.showNoise = on;
    emit showNoiseChanged();
    pushParams();
}

void FolderModel::setDirectoriesOnly(bool on)
{
    if (on == m_params.dirsOnly)
        return;
    m_params.dirsOnly = on;
    emit directoriesOnlyChanged();
    pushParams();
}

void FolderModel::setFilterText(const QString &text)
{
    if (text == m_params.text)
        return;
    m_params.text = text;
    emit filterTextChanged();
    pushParams();
}

void FolderModel::setTypeFilter(const FileFilter &filter)
{
    if (filter == m_params.type)
        return;
    m_params.type = filter;
    pushParams();
}

void FolderModel::sortBy(const QString &key, bool ascending)
{
    if (key == m_params.sortKey && ascending == m_params.ascending)
        return;
    m_params.sortKey = key;
    m_params.ascending = ascending;
    if (key != QLatin1String("size"))
        m_params.dirSizes.reset();
    emit sortChanged();
    pushParams();
    resortLater();
    if (m_grouped && rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {GroupRole});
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
    for (int i = 0; i < rowCount(); ++i) {
        if (m_view->at(i).name == name)
            return i;
    }
    return -1;
}

QStringList FolderModel::namesOf(const QVariantList &rows) const
{
    QStringList out;
    out.reserve(rows.size());
    for (const QVariant &r : rows) {
        if (const Entry *e = entry(r.toInt()))
            out << e->name;
    }
    return out;
}

QVariantList FolderModel::rowsOfNames(const QStringList &names) const
{
    QVariantList out;
    if (names.isEmpty())
        return out;
    QSet<QString> want(names.cbegin(), names.cend());
    for (int i = 0; i < rowCount() && !want.isEmpty(); ++i) {
        if (want.remove(m_view->at(i).name))
            out << i;
    }
    return out;
}

QVariant FolderModel::sizeCell(int row, bool subtle) const
{
    const Entry *e = entry(row);
    if (!e->isDir)
        return subtle ? QVariant(false) : QVariant(e->statted ? sizeText(e->size) : QString());
    // cells.rs:823-837 size_text: a folder's size once known (dimmed while worked out again), "…" while computing
    const FolderSizes::Size s = m_folderSizes && !m_external ? m_sizes->size(pathOf(row)) : FolderSizes::Size{};
    switch (s.state) {
    case FolderSizes::Size::Known: return subtle ? QVariant(!s.fresh) : QVariant(sizeText(s.bytes));
    case FolderSizes::Size::Computing: return subtle ? QVariant(true) : QVariant(QStringLiteral("…"));
    case FolderSizes::Size::Unknown: break;
    }
    return subtle ? QVariant(false) : QVariant(QString());
}

QString FolderModel::groupOf(const Entry &e) const
{
    // groups.rs:440-466 group_of: folders make a group of their own (Arke's "Folders as their own group"; Erabu's
    // folders always lead as a block, so they cannot join the groups of their letters or dates)
    if (e.isDir)
        return listtext::typeLabel(e.name, true, e.isLink);
    const QString &k = m_params.sortKey;
    if (k == QLatin1String("name"))
        return listtext::nameGroup(e.name).label;
    if (k == QLatin1String("modified"))
        return listtext::dateGroup(timeOf(e.mtime), QDateTime::currentDateTime()).label;
    if (k == QLatin1String("created"))
        return listtext::dateGroup(timeOf(e.btime), QDateTime::currentDateTime()).label;
    if (k == QLatin1String("size"))
        return listtext::sizeGroup(e.size).label;
    if (k == QLatin1String("extension")) {
        const QString ext = listtext::extensionKey(e.name, false);
        return ext.isEmpty() ? QCoreApplication::translate("ListText", "无扩展名") : ext.toUpper();
    }
    if (k == QLatin1String("attributes")) {
        const QString p = listtext::permissions(e.mode);
        return p.isEmpty() ? QCoreApplication::translate("ListText", "无属性") : p;
    }
    return listtext::typeLabel(e.name, false, e.isLink);
}

void FolderModel::setFolderSizes(bool on)
{
    if (on == m_folderSizes)
        return;
    m_folderSizes = on;
    if (!on)
        m_sizes->cancel();
    emit folderSizesChanged();
    resortLater();
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {SizeTextRole, SizeSubtleRole, SubtitleRole});
    emit totalsChanged();
}

void FolderModel::setGrouped(bool on)
{
    if (on == m_grouped)
        return;
    m_grouped = on;
    emit groupedChanged();
    m_params.nameGroups = on;
    if (m_params.sortKey == QLatin1String("name"))
        pushParams();
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {GroupRole});
}

void FolderModel::wantSizes(const QVariantList &rows)
{
    if (!m_folderSizes || m_external || m_folder.isEmpty() || m_folder == QLatin1String(kRecentFolder))
        return;
    if (m_walkable < 0)
        m_walkable = FolderSizes::walkable(m_folder) ? 1 : 0;
    if (!m_walkable)
        return;
    QList<QPair<QString, qint64>> folders;
    const auto add = [&](int r) {
        if (const Entry *e = entry(r); e && e->isDir)
            folders.append({pathOf(r), e->mtime == kUnknownTime ? 0 : e->mtime});
    };
    // sizes.rs: all of them when sorting by size, else the ones asked for
    if (m_params.sortKey == QLatin1String("size")) {
        for (int r = 0; r < rowCount(); ++r)
            add(r);
    } else {
        for (const QVariant &r : rows)
            add(r.toInt());
    }
    m_sizes->want(folders);
}

void FolderModel::onSized(const QString &path)
{
    const QString name = path.mid(path.lastIndexOf(u'/') + 1);
    const int r = indexOfName(name);
    if (r >= 0 && pathOf(r) == path)
        emit dataChanged(index(r), index(r), {SizeTextRole, SizeSubtleRole, SubtitleRole});
    emit totalsChanged();
    // sizes.rs:1366-1368: "Re-sort when sorting by size"
    resortLater();
}

void FolderModel::resortLater()
{
    if (m_resortQueued || m_params.sortKey != QLatin1String("size"))
        return;
    m_resortQueued = true;
    QMetaObject::invokeMethod(this, [this] {
        m_resortQueued = false;
        resortBySize();
    }, Qt::QueuedConnection);
}

void FolderModel::resortBySize()
{
    // sort_filter.rs:157-215 ensure_sorted: by size, folders sort by the sizes known; any new size sorts again, the
    // same sizes leave the order as it is (sizes.rs:1343-1346)
    if (m_params.sortKey != QLatin1String("size") || !m_view || m_external || m_folder == QLatin1String(kRecentFolder))
        return;
    QHash<QString, qint64> known;
    if (m_folderSizes) {
        const Store &store = *m_view->store;
        for (quint32 i = 0; i < store.items.size(); ++i) {
            const Entry &e = store.items[i];
            if (!e.isDir)
                continue;
            const FolderSizes::Size s = m_sizes->size(store.path(i));
            if (s.state == FolderSizes::Size::Known)
                known.insert(e.name, s.bytes);
        }
    }
    const bool had = m_params.dirSizes && !m_params.dirSizes->isEmpty();
    if (known.isEmpty() ? !had : (had && known == *m_params.dirSizes))
        return;
    m_params.dirSizes = known.isEmpty() ? nullptr : std::make_shared<const QHash<QString, qint64>>(std::move(known));
    pushParams();
}

void FolderModel::stopTotal()
{
    if (m_total)
        m_total->cancel();
}

QVariantMap FolderModel::totals(const QVariantList &rows) const
{
    // selection_totals.rs: one pass over the selection; folders add their size once it is known
    qint64 bytes = 0, files = 0, dirs = 0, unsized = 0, computing = 0;
    qint64 modified = 0, created = 0;
    for (const QVariant &v : rows) {
        const int r = v.toInt();
        const Entry *e = entry(r);
        if (!e)
            continue;
        if (e->isDir) {
            ++dirs;
            const FolderSizes::Size s = m_folderSizes && !m_external ? m_sizes->size(pathOf(r)) : FolderSizes::Size{};
            if (s.state == FolderSizes::Size::Known)
                bytes += s.bytes;
            else if (s.state == FolderSizes::Size::Computing)
                ++computing;
            else
                ++unsized;
        } else {
            ++files;
            bytes += e->size;
        }
        if (rows.size() == 1) {
            modified = e->mtime == kUnknownTime ? 0 : e->mtime;
            created = e->btime == kUnknownTime ? 0 : e->btime;
        }
    }
    return {{QStringLiteral("count"), qint64(rows.size())}, {QStringLiteral("files"), files},
            {QStringLiteral("folders"), dirs},           {QStringLiteral("bytes"), bytes},
            {QStringLiteral("unsized"), unsized},        {QStringLiteral("computing"), computing},
            {QStringLiteral("modified"), modified},      {QStringLiteral("created"), created}};
}

QVariantMap FolderModel::folderTotal(bool walk)
{
    // status_total.rs: the files directly in the folder from its listing, then everything below once walked
    qint64 files = 0;
    bool hasFolders = false;
    for (int r = 0; r < rowCount(); ++r) {
        const Entry *e = entry(r);
        if (e->isDir)
            hasFolders = true;
        else
            files += e->size;
    }
    QVariantMap out{{QStringLiteral("files"), files}, {QStringLiteral("hasFolders"), hasFolders}};
    if (hasFolders && !m_external && !m_folder.isEmpty() && m_folder != QLatin1String(kRecentFolder)) {
        // its own walk (sizes.rs TotalWalk), beside the rows' queue
        if (!m_total) {
            m_total = new FolderSizes(this);
            connect(m_total, &FolderSizes::sized, this, &FolderModel::totalsChanged);
        }
        FolderSizes::Size s = m_total->size(m_folder);
        if (walk && s.state == FolderSizes::Size::Unknown) {
            m_total->want({{m_folder, 0}});
            s = m_total->size(m_folder);
        }
        out.insert(QStringLiteral("state"), s.state == FolderSizes::Size::Known ? QStringLiteral("known")
                                            : s.state == FolderSizes::Size::Computing ? QStringLiteral("computing")
                                                                                      : QStringLiteral("unknown"));
        out.insert(QStringLiteral("total"), s.bytes);
    }
    return out;
}

void FolderModel::setMarks(const QHash<QString, QString> &marks)
{
    if (marks == m_marks)
        return;
    m_marks = marks;
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {MarkRole, MarkTextRole});
}

QVariantList FolderModel::markedRows() const
{
    QVariantList rows;
    if (m_marks.isEmpty())
        return rows;
    for (int i = 0; i < rowCount(); ++i)
        if (m_marks.contains(data(index(i), NameRole).toString()))
            rows.append(i);
    return rows;
}

} // namespace erabu
