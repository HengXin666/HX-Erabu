// One side's tabs (the strip over one pane), each with where it is and where Back / Forward go, after Arke's
// tabs on top (crates/app/src/workspace/tabs.rs, sides.rs): a tab is one folder and its history; pinned tabs come
// first and keep their place among themselves; which tab the side shows is `current`.
// Logic only: no listing, no QML. PanesController owns two of these (left, right); the window's TabBar.qml draws one
// through the roles below and calls back through PanesController.
#pragma once

#include <QAbstractListModel>
#include <QQmlEngine>
#include <QStringList>

namespace erabu {

class TabsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("PanesController.left / .right")
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // the tabs pinned (they lead the strip, each at the pinned width): the strip shares what is left among the others
    Q_PROPERTY(int pinnedCount READ pinnedCount NOTIFY pinsChanged)
    Q_PROPERTY(int current READ current NOTIFY currentChanged)
    Q_PROPERTY(QString currentFolder READ currentFolder NOTIFY currentFolderChanged)

public:
    // What a tab is: Arke's Tab with one pane (workspace.rs Tab, tabs.rs KeptPane): its folder history and pin
    struct Tab {
        quint64 id = 0;
        QStringList history;
        qsizetype pos = -1;
        bool pinned = false;
        QString name; // a pinned tab's own name (tab_rename.rs, SessionTab::name): shown instead of the folder's
        QString folder() const { return pos >= 0 && pos < history.size() ? history.at(pos) : QString(); }
        bool canBack() const { return pos > 0; }
        bool canForward() const { return pos + 1 < history.size(); }
    };

    enum Roles {
        IdRole = Qt::UserRole + 1,
        FolderRole,
        TitleRole,
        PinnedRole,
        CurrentRole,
        CanBackRole,
        CanForwardRole,
    };
    Q_ENUM(Roles)

    explicit TabsModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_tabs.size()); }
    int current() const { return m_current; }
    QString currentFolder() const;
    const Tab &at(int i) const { return m_tabs.at(i); }
    const QList<Tab> &tabs() const { return m_tabs; }
    Q_INVOKABLE int indexOfId(quint64 id) const;
    Q_INVOKABLE QString folderAt(int i) const { return i >= 0 && i < m_tabs.size() ? m_tabs.at(i).folder() : QString(); }
    Q_INVOKABLE QString titleAt(int i) const
    {
        return i >= 0 && i < m_tabs.size() && !m_tabs.at(i).name.isEmpty() ? m_tabs.at(i).name : titleOf(folderAt(i));
    }
    // name pinned tab `i` (tab_rename.rs commit_tab_rename): nothing, or the folder's own name, brings that back; a tab
    // not pinned is left alone
    Q_INVOKABLE void rename(int i, const QString &name);
    // a tab's title: the folder's name ("/" for the root, 最近 for recent:///)
    static QString titleOf(const QString &folder);

    // put `tab` before place `at`, as near as the pins allow (sides.rs put_tab): a pinned tab among the pinned ones,
    // the others after them. The current tab stays the same tab. Returns where it went
    int put(Tab tab, int at);
    // a new tab on `folder` at `at` (put); `show` makes it the current one
    int open(const QString &folder, int at, bool show, quint64 id);
    // take tab `i` out (sides.rs take_tab): when it was the current one, the one now in its place comes forward,
    // else the last one
    Tab take(int i);
    void clear();
    void setCurrent(int i);
    // Arke tabs.rs clamp_move: where tab `from` may go when asked for `to`: pinned tabs stay among the pinned ones
    int clampMove(int from, int to) const;
    // tabs.rs move_tab: returns where it went; the current tab stays the same tab
    int move(int from, int to);
    // tabs.rs toggle_pin: pinning moves it to the end of the pinned tabs, unpinning to just after them
    int togglePin(int i);
    int pinnedCount() const;

    // the current tab went to `folder` (Picker's go with record): the steps after it are dropped, as a browser does
    void record(const QString &folder);
    // steps in the current tab's history; the folder it lands on, empty when there is none
    QString back();
    QString forward();
    // `n` steps at once (the Back / Forward buttons' menus: the n-th folder back, n < 0, or forward); empty when out of it
    QString step(int n);
    // the history of tab `i` replaced (a tab reopened, or moved from the other side)
    void restore(int i, const QStringList &history, qsizetype pos);

    // the first tab on `folder` (tabs.rs tab_showing), -1 for none
    int showing(const QString &folder) const;
    // tabs.rs duplicate_tabs: those on a folder an earlier tab shows; pinned tabs and `keep` (the current tab) stay,
    // and of a folder one of those shows, every other tab goes
    QList<quint64> duplicates(int keep) const;

    // Arke's index_after_move (tabs.rs:98-108)
    static int indexAfterMove(int ix, int from, int to);

signals:
    void countChanged();
    void pinsChanged();
    void currentChanged();
    // what the current tab shows changed: another tab came forward, or the current one went somewhere
    void currentFolderChanged();

private:
    void changed(int i);
    void currentMaybeChanged(quint64 wasId, const QString &wasFolder);

    QList<Tab> m_tabs;
    int m_current = -1;
};

} // namespace erabu
