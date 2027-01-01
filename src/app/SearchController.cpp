#include "SearchController.h"

#include "SearchQuery.h"

#include <QDateTime>
#include <QUrl>
#include <QDir>
#include <QLocale>
#include <QMimeDatabase>
#include <QRegularExpression>

#include <algorithm>

namespace erabu {

namespace {

// Arke's key.with (locales/browse.yml:2898): "%{label}（%{shortcut}）"
QString withKey(const QString &label, const QString &key)
{
    return SearchController::tr("%1（%2）").arg(label, key);
}

QString nameOf(const QString &path)
{
    return path == QLatin1String("/") ? path : path.section(QLatin1Char('/'), -1);
}

// the facet a typed term belongs to (index_query.rs:562 `Facet`)
QString facetOf(const QString &term)
{
    const QString t = term.toLower();
    if (t.startsWith(QLatin1String("type:")) || t == QLatin1String("folder:") || t == QLatin1String("file:")
        || t.startsWith(QLatin1String("ext:")) || t.startsWith(QLatin1String("*.")))
        return QStringLiteral("type");
    if (t.startsWith(QLatin1String("size:")))
        return QStringLiteral("size");
    if (t.startsWith(QLatin1String("dm:")) || t.startsWith(QLatin1String("datemodified:")))
        return QStringLiteral("date");
    return {};
}

} // namespace

int SearchResultsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_hits.size());
}

QVariant SearchResultsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_hits.size())
        return {};
    const SearchHit &h = m_hits.at(index.row());
    switch (role) {
    case NameRole: return h.name;
    case PathRole: return h.path;
    case LocationRole: return h.location;
    case IsDirRole: return h.isDir;
    case SizeRole: return h.size;
    case SizeTextRole: return h.isDir ? QString() : QLocale::system().formattedDataSize(h.size, 1, QLocale::DataSizeTraditionalFormat);
    case ModifiedRole: return h.modified;
    case ModifiedTextRole:
        return h.modified ? QLocale::system().toString(QDateTime::fromSecsSinceEpoch(h.modified), QStringLiteral("yyyy-MM-dd HH:mm"))
                          : QString();
    case IconRole: {
        if (h.isDir)
            return QStringLiteral("image://erabu-icon/folder");
        static QMimeDatabase db;
        return QStringLiteral("image://erabu-icon/") + db.mimeTypeForFile(h.name, QMimeDatabase::MatchExtension).iconName();
    }
    case UrlRole: return QUrl::fromLocalFile(h.path);
    default: return {};
    }
}

QHash<int, QByteArray> SearchResultsModel::roleNames() const
{
    return {{NameRole, "name"},       {PathRole, "path"},   {LocationRole, "location"}, {IsDirRole, "isDir"},
            {SizeRole, "size"},       {SizeTextRole, "sizeText"}, {ModifiedRole, "modified"},
            {ModifiedTextRole, "modifiedText"}, {IconRole, "icon"}, {UrlRole, "url"}};
}

QVariantMap SearchResultsModel::get(int row) const
{
    QVariantMap out;
    if (row < 0 || row >= m_hits.size())
        return out;
    const QHash<int, QByteArray> names = roleNames();
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        out.insert(QString::fromLatin1(it.value()), data(index(row), it.key()));
    return out;
}

void SearchResultsModel::clear()
{
    if (m_hits.isEmpty())
        return;
    beginResetModel();
    m_hits.clear();
    endResetModel();
    emit countChanged();
}

void SearchResultsModel::append(const QList<SearchHit> &hits)
{
    if (hits.isEmpty())
        return;
    beginInsertRows({}, int(m_hits.size()), int(m_hits.size() + hits.size() - 1));
    m_hits += hits;
    endInsertRows();
    emit countChanged();
}

SearchController::SearchController(QObject *parent)
    : QObject(parent)
{
    connect(&m_walk, &SubfolderSearch::found, this, [this](quint64 gen, const QList<SearchHit> &hits) {
        if (gen == m_walk.generation())
            m_results.append(hits);
    });
    connect(&m_walk, &SubfolderSearch::done, this, [this](quint64 gen, bool full, bool failed) {
        if (gen != m_walk.generation())
            return;
        if (m_similarWalk) {
            m_similarWalk = false;
            emit stateChanged();
            return;
        }
        m_full = full;
        m_failed = failed;
        const bool possible = !failed && SearchQuery::parse(m_text).hasSimilar();
        if (possible && m_results.rowCount() == 0) {
            // nothing as typed: the similar names right away, under a note (similar.rs:10-11)
            m_similar = QStringLiteral("only");
            m_similarFrom = 0;
            m_similarWalk = true;
            m_walk.start(root(), m_showHidden, m_text, true);
        } else if (possible && !full) {
            m_similar = QStringLiteral("closed");
        }
        emit stateChanged();
    });
}

void SearchController::setFolder(const QString &folder)
{
    if (folder == m_folder)
        return;
    m_folder = folder;
    emit folderChanged();
    // the filter and the search belong to the old folder (navigation.rs:338-343)
    reset();
    emit labelsChanged();
}

void SearchController::setShowHidden(bool on)
{
    if (on == m_showHidden)
        return;
    m_showHidden = on;
    emit showHiddenChanged();
    if (m_mode)
        update();
}

void SearchController::setText(const QString &text)
{
    if (text == m_text)
        return;
    const bool wasEmpty = nothingToSearch();
    m_text = text;
    emit textChanged();
    // the first character: a scope chosen with the box empty starts searching (sort_filter.rs:501-512)
    if (!m_waiting.isEmpty() && !nothingToSearch()) {
        const QString scope = m_waiting;
        setScope(scope);
    } else if (m_mode) {
        update();
    } else {
        emit filterTextChanged();
    }
    if (wasEmpty != nothingToSearch())
        emit labelsChanged();
}

QString SearchController::scope() const
{
    if (!m_waiting.isEmpty())
        return m_waiting;
    return m_mode ? QStringLiteral("subfolders") : QStringLiteral("here");
}

QString SearchController::filterText() const
{
    return m_mode ? QString() : m_text;
}

void SearchController::setMode(bool on)
{
    if (on == m_mode)
        return;
    m_mode = on;
    if (on) {
        update();
    } else {
        m_walk.stop();
        m_results.clear();
        m_within.clear();
        m_full = m_failed = false;
        m_similar.clear();
        m_similarFrom = -1;
        m_similarWalk = false;
    }
    emit scopeChanged();
    emit filterTextChanged();
    emit stateChanged();
    emit labelsChanged();
}

void SearchController::setScope(const QString &scope)
{
    if (scope != QLatin1String("here") && scope != QLatin1String("subfolders"))
        return; // "This PC" needs the index Erabu does not have (docs/arke-parity/pathbar-toolbar.md S19)
    const QString waited = std::exchange(m_waiting, QString());
    if (scope != QLatin1String("here") && !m_mode && nothingToSearch()) {
        m_waiting = scope;
        if (waited != scope) {
            emit scopeChanged();
            emit labelsChanged();
        }
        return;
    }
    if (!waited.isEmpty()) {
        emit scopeChanged();
        emit labelsChanged();
    }
    if (scope == this->scope()) {
        // "Subfolders" again while searching one folder below: back to the whole folder shown
        if (scope == QLatin1String("subfolders") && !m_within.isEmpty()) {
            m_within.clear();
            update();
            emit labelsChanged();
        }
        return;
    }
    setMode(scope == QLatin1String("subfolders"));
}

void SearchController::focusFilter(bool inBox)
{
    if (inBox && scope() != QLatin1String("here"))
        setScope(QStringLiteral("here"));
}

void SearchController::focusSearch()
{
    setScope(QStringLiteral("subfolders"));
}

void SearchController::toggleMode()
{
    setScope(scope() == QLatin1String("here") ? QStringLiteral("subfolders") : QStringLiteral("here"));
}

void SearchController::searchIn(const QString &dir)
{
    const QString clean = QDir::cleanPath(dir);
    m_within = clean == m_folder ? QString() : clean;
    if (m_mode) {
        update();
        emit labelsChanged();
    } else {
        setScope(QStringLiteral("subfolders"));
        emit labelsChanged();
    }
}

void SearchController::reset()
{
    const bool typed = !m_text.isEmpty();
    m_text.clear();
    if (!m_waiting.isEmpty()) {
        m_waiting.clear();
        m_within.clear();
        emit scopeChanged();
    }
    if (typed)
        emit textChanged();
    setMode(false);
    emit filterTextChanged();
    emit labelsChanged();
}

void SearchController::refresh()
{
    if (m_mode)
        update();
}

void SearchController::openSimilar()
{
    if (m_similar != QLatin1String("closed"))
        return;
    m_similar = QStringLiteral("open");
    m_similarFrom = m_results.rowCount();
    m_similarWalk = true;
    m_walk.start(root(), m_showHidden, m_text, true);
    emit stateChanged();
}

void SearchController::update()
{
    m_results.clear();
    m_full = m_failed = false;
    m_similar.clear();
    m_similarFrom = -1;
    m_similarWalk = false;
    if (nothingToSearch()) {
        m_walk.stop();
    } else {
        m_walk.start(root(), m_showHidden, m_text);
    }
    emit stateChanged();
}

QString SearchController::folderLabel() const
{
    if (m_folder.startsWith(QLatin1String("recent:")))
        return tr("最近");
    if (m_folder.isEmpty())
        return {};
    return nameOf(m_folder);
}

QString SearchController::placeholderFor(bool shortText) const
{
    QString name;
    if (!shortText)
        name = scope() == QLatin1String("subfolders") && !m_within.isEmpty() ? m_within.mid(m_folder.size() + 1) : folderLabel();
    // scope.rs:1228 `filter_placeholder`; locales/browse.yml:262-334
    if (scope() == QLatin1String("here"))
        return withKey(name.isEmpty() ? tr("搜索") : tr("搜索“%1”").arg(name), QStringLiteral("Ctrl+F"));
    return name.isEmpty() ? tr("搜索子文件夹") : tr("搜索“%1”的子文件夹").arg(name);
}

QString SearchController::chipLabel() const
{
    // scope.rs:1166 `scope_chip_label`: the folder searched
    if (scope() == QLatin1String("subfolders") && !m_within.isEmpty())
        return m_within.mid(m_folder.size() + 1);
    const QString label = folderLabel();
    if (!label.isEmpty())
        return label;
    return scope() == QLatin1String("here") ? tr("当前文件夹") : tr("含子文件夹");
}

bool SearchController::chipShown() const
{
    // "This folder" shows only while the box holds a query (scope.rs:1297-1300)
    return scope() != QLatin1String("here") || !m_text.isEmpty();
}

QString SearchController::resultsTag() const
{
    if (!showingResults())
        return {};
    const QString place = m_within.isEmpty() ? folderLabel() : m_within.mid(m_folder.size() + 1);
    return tr("“%1”的搜索结果").arg(place);
}

void SearchController::setFacet(const QString &facet, const QString &value)
{
    // the facet's terms go, the new one is added at the end of the conditions, before the name (index_query.rs set_facet)
    QStringList terms = m_text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    terms.erase(std::remove_if(terms.begin(), terms.end(), [&](const QString &t) { return facetOf(t) == facet; }), terms.end());
    if (!value.isEmpty()) {
        const QString term = facet == QLatin1String("type") ? QStringLiteral("type:") + value
                             : facet == QLatin1String("size") ? QStringLiteral("size:") + value
                                                              : QStringLiteral("dm:") + value;
        qsizetype at = 0;
        while (at < terms.size() && !facetOf(terms.at(at)).isEmpty())
            ++at;
        terms.insert(at, term);
    }
    QString text = terms.join(QLatin1Char(' '));
    if (!text.isEmpty() && terms.size() && !facetOf(terms.constLast()).isEmpty())
        text += QLatin1Char(' ');
    setText(text);
}

QString SearchController::facetValue(const QString &facet) const
{
    for (const QString &t : m_text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
        if (facetOf(t) == facet)
            return t.section(QLatin1Char(':'), 1);
    return {};
}

} // namespace erabu
