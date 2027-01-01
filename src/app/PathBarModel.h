// The path bar's state for QML (qml/components/toolbar/PathBox.qml draws it): the folder's breadcrumbs as rows,
// the box a path is typed in with the folders offered under it, the › / "…" / drive menus' rows, the recent
// locations and what Enter does with what was typed. As Arke's explorer/path_bar.rs and explorer/path_edit.rs
// (docs/arke-parity/pathbar-toolbar.md, section P). The view only reads these properties and calls these methods
#pragma once

#include "PathInput.h"

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QQmlEngine>
#include <QVariantList>

namespace erabu {

class PathBarModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    // what no folder shows as its one crumb (recent:///), or ""
    Q_PROPERTY(QString lone READ lone NOTIFY folderChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY folderChanged)
    Q_PROPERTY(QStringList labels READ labels NOTIFY folderChanged) // the crumbs' names, for measuring them
    // the recent locations, newest first (Picker.recentLocations), and the menu's rows: {path, text, tip}
    Q_PROPERTY(QStringList recent READ recent WRITE setRecent NOTIFY recentChanged)
    Q_PROPERTY(QVariantList recentRows READ recentRows NOTIFY recentChanged)
    // typing a path
    Q_PROPERTY(bool editing READ editing NOTIFY editingChanged)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(QVariantList suggestions READ suggestions NOTIFY suggestionsChanged) // {name, path}
    Q_PROPERTY(int highlighted READ highlighted NOTIFY suggestionsChanged)          // -1: none

public:
    enum Roles { LabelRole = Qt::UserRole + 1, PathRole, LastRole };

    explicit PathBarModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool on);
    QString lone() const;
    QStringList labels() const;
    QStringList recent() const { return m_recent; }
    void setRecent(const QStringList &recent);
    QVariantList recentRows() const;
    bool editing() const { return m_editing; }
    QString text() const { return m_text; }
    void setText(const QString &text); // typed: the suggestions follow
    QVariantList suggestions() const;
    int highlighted() const { return m_highlighted; }

    // Ctrl+L / Alt+D / a click on the blank end: the box holds the folder, all of it selected (path_edit.rs:81)
    Q_INVOKABLE void edit();
    // Esc, a press elsewhere, a menu opened: the crumbs again, nothing opened (path_edit.rs:144)
    Q_INVOKABLE void leave();
    // Up / Down through the suggestions, round (path_bar.rs:934)
    Q_INVOKABLE void move(bool forward);
    // Tab: completes to the chosen, the typed-whole or the first folder with "/" after it; false when there is
    // nothing to complete, so the keyboard goes on to the next stop (path_bar.rs:907, :966, :972)
    Q_INVOKABLE bool tab();
    // Enter: the chosen suggestion, else a command run in this folder, else the path typed (path_edit.rs:151)
    Q_INVOKABLE void accept();
    // which crumbs fold into "…" (path_bar.rs:1151, layout.rs:487): {from, to} (-1 when none fold) and tight
    Q_INVOKABLE QVariantMap fit(const QVariantList &widths, double avail, double more, double spare) const;
    // the "…" menu: the folded levels [from, to) as rows {path, text, icon} (path_bar.rs:1800)
    Q_INVOKABLE QVariantList levels(int from, int to) const;
    // a › menu: the folders in `dir` with `current` in bold, listed off this thread, then foldersListed
    // (path_bar.rs:504, :591, :742); hidden ones as the list hides them
    Q_INVOKABLE int listFolders(const QString &dir, const QString &current);
    // the leading ›: Documents, the drives with their free space, the network places (path_bar.rs:638)
    Q_INVOKABLE QVariantList roots(const QVariantList &thisPc, const QVariantList &network) const;
    // the bar's right-click menu (menu/build.rs:1091, menu/commands.rs:527, :468)
    Q_INVOKABLE void copyAddress();
    Q_INVOKABLE void copyAsPath();
    // a path picked in a menu: opened, the edit ended (path_bar.rs:734, :777)
    Q_INVOKABLE void open(const QString &path);

signals:
    void folderChanged();
    void showHiddenChanged();
    void recentChanged();
    void editingChanged();
    void textChanged();
    void suggestionsChanged();
    void navigateRequested(const QString &path);
    void newTabRequested(const QString &path, bool activate); // Ctrl+click / middle click on a crumb (the window's)
    void notice(const QString &text, const QString &kind);    // info | error
    // a › menu's rows {path, text, icon, current}; `request` as listFolders returned
    void foldersListed(int request, const QString &dir, const QVariantList &rows, int currentRow);

private:
    struct Listed
    {
        QString dir;
        QList<NamedFolder> folders;
    };
    void refreshSuggestions();
    void offerNone();
    void list(const QString &dir, int request);
    void runCommand(const QString &command);

    QString m_folder;
    QList<Crumb> m_crumbs;
    bool m_showHidden = false;
    QStringList m_recent;
    bool m_editing = false;
    QString m_text;
    QString m_entry; // what the box held when editing began
    QList<std::pair<QString, QString>> m_items; // name, path
    QString m_exact;
    int m_highlighted = -1;
    int m_suggestRequest = 0;
    int m_nextRequest = 0;
    std::optional<Listed> m_listed;
};

} // namespace erabu
