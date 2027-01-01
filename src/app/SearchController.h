// The search box's state for QML (qml/components/toolbar/SearchBox.qml draws it), as Arke's explorer/scope.rs,
// explorer/sort_filter.rs and explorer/search.rs have it (docs/arke-parity/pathbar-toolbar.md, section S):
// the scope ("here" filters the folder as you type; "subfolders" walks below it), the scope waiting for the first
// character, the placeholder and chip that name where it searches, the filters typed as ext: / size: / dm: / type:,
// and the subfolder search's results (SearchResultsModel). Going to another folder ends the search
#pragma once

#include "SubfolderSearch.h"

#include <QAbstractListModel>
#include <QQmlEngine>

namespace erabu {

class SearchResultsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SearchController")
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, LocationRole, IsDirRole, SizeRole, SizeTextRole, ModifiedRole,
                 ModifiedTextRole, IconRole, UrlRole };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QVariantMap get(int row) const;
    void clear();
    void append(const QList<SearchHit> &hits);

signals:
    void countChanged();

private:
    QList<SearchHit> m_hits;
};

class SearchController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    // the scope the box shows (the waiting one, else the one in use): "here" | "subfolders"
    Q_PROPERTY(QString scope READ scope NOTIFY scopeChanged)
    Q_PROPERTY(bool waiting READ waiting NOTIFY scopeChanged)
    // what the folder list is filtered by ("" while results of a wider scope show instead)
    Q_PROPERTY(QString filterText READ filterText NOTIFY filterTextChanged)
    // results of a subfolder search show in place of the folder
    Q_PROPERTY(bool showingResults READ showingResults NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool full READ full NOTIFY stateChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY stateChanged)
    Q_PROPERTY(QString placeholder READ placeholder NOTIFY labelsChanged)
    Q_PROPERTY(QString shortPlaceholder READ shortPlaceholder NOTIFY labelsChanged)
    Q_PROPERTY(QString chipLabel READ chipLabel NOTIFY labelsChanged)
    Q_PROPERTY(bool chipShown READ chipShown NOTIFY labelsChanged)
    // "“Downloads”的搜索结果" while results show (path_bar.rs:1044 `path_tag`, scope.rs:1180 `search_place`)
    Q_PROPERTY(QString resultsTag READ resultsTag NOTIFY labelsChanged)
    Q_PROPERTY(erabu::SearchResultsModel *results READ results CONSTANT)
    // "相近结果" (explorer/similar.rs): "" none possible, "closed" a row after the exact hits that looks for them when
    // opened, "open" they follow from similarFrom, "only" nothing matched as typed so they show at once under a note
    Q_PROPERTY(QString similar READ similar NOTIFY stateChanged)
    Q_PROPERTY(int similarFrom READ similarFrom NOTIFY stateChanged)

public:
    explicit SearchController(QObject *parent = nullptr);

    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool on);
    QString text() const { return m_text; }
    void setText(const QString &text);
    QString scope() const;
    bool waiting() const { return !m_waiting.isEmpty(); }
    QString filterText() const;
    bool showingResults() const { return m_mode && !nothingToSearch(); }
    bool running() const { return m_walk.running(); }
    bool full() const { return m_full; }
    bool failed() const { return m_failed; }
    QString placeholder() const { return placeholderFor(false); }
    QString shortPlaceholder() const { return placeholderFor(true); }
    QString chipLabel() const;
    bool chipShown() const;
    QString resultsTag() const;
    SearchResultsModel *results() { return &m_results; }
    QString similar() const { return m_similar; }
    int similarFrom() const { return m_similarFrom; }

    // the scope picked in the panel: with nothing typed, a wider one waits for the first character (scope.rs:398)
    Q_INVOKABLE void setScope(const QString &scope);
    // Ctrl+F (sort_filter.rs:564): already in the box while searching subfolders, back to this folder, the text kept
    Q_INVOKABLE void focusFilter(bool inBox);
    // Ctrl+Shift+F (sort_filter.rs:615): subfolders
    Q_INVOKABLE void focusSearch();
    // Alt+S (sort_filter.rs:635): this folder <-> subfolders
    Q_INVOKABLE void toggleMode();
    // "Search in this folder" on a folder: a subfolder search below it (scope.rs:450 `search_in_folder`)
    Q_INVOKABLE void searchIn(const QString &dir);
    // Esc in the box, a folder opened: the text cleared, back to this folder's filter (sort_filter.rs:525)
    Q_INVOKABLE void reset();
    // F5 rewalks the subfolders (navigation.rs:1003-1007)
    Q_INVOKABLE void refresh();
    // the search panel's filter chips write the query's text (index_query.rs `set_facet`): facet "type" | "size" |
    // "date", value the term after it ("image", ">100mb", "thisweek"), "" removes that facet's terms
    Q_INVOKABLE void setFacet(const QString &facet, const QString &value);
    Q_INVOKABLE QString facetValue(const QString &facet) const;
    // the closed "相近结果" row opened: the walk looks for them (similar.rs:8-10, not before)
    Q_INVOKABLE void openSimilar();

signals:
    void folderChanged();
    void showHiddenChanged();
    void textChanged();
    void scopeChanged();
    void filterTextChanged();
    void stateChanged();
    void labelsChanged();

private:
    bool nothingToSearch() const { return m_text.trimmed().isEmpty(); }
    void setMode(bool on);
    void update();
    QString placeholderFor(bool shortText) const;
    QString folderLabel() const;
    QString root() const { return m_within.isEmpty() ? m_folder : m_within; }

    QString m_folder;
    bool m_showHidden = false;
    QString m_text;
    bool m_mode = false;     // searching subfolders
    QString m_waiting;       // a scope picked with nothing typed yet
    QString m_within;        // "Search in this folder": the walk's root below the folder shown
    bool m_full = false;
    bool m_failed = false;
    QString m_similar;
    int m_similarFrom = -1;
    bool m_similarWalk = false; // the walk running is the similar one
    SubfolderSearch m_walk;
    SearchResultsModel m_results;
};

} // namespace erabu
