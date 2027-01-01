// The picker window's state for QML (singleton Picker): the request being answered, the folder and its
// history, places and devices, view settings; also the PickerHost the portal hands requests to.
// One window, two roles: Pick answers a portal request (accept returns paths to the caller), Browse is the
// standalone window `hx-erabu [PATH]` opens (accept opens files with their default app, nothing is returned);
// browsing also walks into archives as folders (ArchiveBrowser)
#pragma once

#include "ArchiveBrowser.h"
#include "FolderModel.h"
#include "ListColumns.h"
#include "TagColors.h"
#include "Session.h"
#include "MimeApps.h"
#include "ViewStore.h"

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSocketNotifier>

#include <functional>

class QFileSystemModel;

namespace erabu {

class IconTheme;

// is the desktop dark (KDE's window background, else Qt's colour scheme hint)
bool kdeDark();

class Picker : public PickerHost
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool browsing READ browsing NOTIFY requestChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY requestChanged)
    Q_PROPERTY(QString title READ title NOTIFY requestChanged)
    Q_PROPERTY(QString acceptLabel READ acceptLabel NOTIFY requestChanged)
    Q_PROPERTY(bool multiple READ multiple NOTIFY requestChanged)
    Q_PROPERTY(bool directory READ directory NOTIFY requestChanged)
    Q_PROPERTY(QStringList filters READ filters NOTIFY requestChanged)
    Q_PROPERTY(int currentFilter READ currentFilter WRITE setCurrentFilter NOTIFY currentFilterChanged)
    Q_PROPERTY(QVariantList choices READ choices NOTIFY choicesChanged)
    Q_PROPERTY(QString currentName READ currentName WRITE setCurrentName NOTIFY currentNameChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(bool canBack READ canBack NOTIFY folderChanged)
    Q_PROPERTY(bool canForward READ canForward NOTIFY folderChanged)
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)
    Q_PROPERTY(int iconSize READ iconSize NOTIFY viewChanged)
    Q_PROPERTY(erabu::FolderModel *files READ files CONSTANT)
    // the Details view's columns of the folder shown (ListColumns: the folder's own once changed there)
    Q_PROPERTY(erabu::ListColumns *columns READ columns CONSTANT)
    // grouped by the sort column, remembered per folder (Arke explorer/groups.rs, folder_views.rs #478)
    Q_PROPERTY(bool grouped READ grouped WRITE setGrouped NOTIFY viewChanged)
    Q_PROPERTY(erabu::ArchiveBrowser *archive READ archive CONSTANT)
    Q_PROPERTY(QAbstractItemModel *tree READ tree NOTIFY treeChanged)
    // the sidebar as Arke lays it out on Linux (docs: /workspace/work/erabu/arke-parity/places-windows.md D1-D6)
    Q_PROPERTY(QVariantList favorites READ favorites NOTIFY placesChanged)       // the tiles: the user's own folders
    Q_PROPERTY(QVariantList favoriteRows READ favoriteRows NOTIFY placesChanged) // the list: the file managers' bookmarks
    Q_PROPERTY(QVariantList thisPc READ thisPc NOTIFY devicesChanged)            // the home folder and the local drives
    Q_PROPERTY(QVariantList network READ network NOTIFY devicesChanged)          // network mounts and gvfs shares
    Q_PROPERTY(QStringList collapsedSections READ collapsedSections NOTIFY collapsedSectionsChanged)
    // the path bar's recent locations: every folder landed on, newest first, each once (Arke workspace/events.rs:126,
    // session_state.rs:191); the path bar shows the first 20 (path_bar.rs:138)
    Q_PROPERTY(QStringList recentLocations READ recentLocations NOTIFY recentLocationsChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    // Arke's "Open archives as folders" (Settings › Browsing): a double click goes into an archive even when another
    // program is the default for its type
    Q_PROPERTY(bool archivesAsFolders READ archivesAsFolders WRITE setArchivesAsFolders NOTIFY archivesAsFoldersChanged)
    Q_PROPERTY(bool systemDark READ systemDark CONSTANT)
    Q_PROPERTY(QString homePath READ homePath CONSTANT)
    Q_PROPERTY(double lastOpenMs READ lastOpenMs NOTIFY shown)

public:
    enum class Role { Pick, Browse };
    using Opener = std::function<bool(const QUrl &)>;
    // the default program for a MIME type, as the desktop's lists say (MimeApps::defaultFor)
    using DefaultApp = std::function<std::optional<DesktopApp>(const QString &mime)>;

    // not default constructible, so QML takes the instance main() made through create()
    explicit Picker(const QString &viewStoreFile, QObject *parent = nullptr);
    ~Picker() override;
    static void setInstance(Picker *p);
    static Picker *create(QQmlEngine *, QJSEngine *);

    void setWindow(QQuickWindow *window);
    bool windowFocused() const { return m_window && m_window->isActive(); }
    void setUiAvailable(bool ok) { m_uiOk = ok; }
    bool available() const override { return m_uiOk && m_window; }
    bool busy() const override { return m_id != 0; }
    void begin(quint64 id, const PickRequest &request) override;
    void cancel(quint64 id) override;
    // show the window as a file manager on path (a folder, or a file to select in its folder; else home)
    void browse(const QString &path);
    // how Browse opens files (default QDesktopServices::openUrl; tests swap it)
    void setOpener(Opener open) { m_open = std::move(open); }
    void setDefaultApp(DefaultApp f) { m_defaultApp = std::move(f); }
    // opening this archive goes into it (Arke enter.rs opens_here): the switch is on, the default program for its
    // type is HX-Erabu, a file manager (it opens folders too) or none; else the default program gets it
    bool opensHere(const QString &archive) const;

    Role role() const { return m_role; }
    bool active() const { return m_id != 0 || m_role == Role::Browse; }
    bool browsing() const { return m_role == Role::Browse; }
    QString mode() const;
    QString title() const;
    QString acceptLabel() const;
    bool multiple() const { return m_req.multiple; }
    bool directory() const { return m_req.directory; }
    QStringList filters() const;
    int currentFilter() const { return m_filter; }
    void setCurrentFilter(int i);
    QVariantList choices() const;
    QString currentName() const { return m_name; }
    void setCurrentName(const QString &n);
    QString folder() const { return m_files.folder(); }
    bool canBack() const { return m_pos > 0; }
    bool canForward() const { return m_pos + 1 < m_history.size(); }
    QString view() const { return m_view.view; }
    void setView(const QString &v);
    int iconSize() const { return m_view.icon; }
    // Icons at this size (Ctrl+Shift+1-4, Ctrl+wheel), remembered for the folder with its view
    Q_INVOKABLE void showIcons(int size);
    FolderModel *files() { return &m_files; }
    ListColumns *columns() { return &m_columns; }
    bool grouped() const { return m_view.grouped; }
    void setGrouped(bool on);
    ArchiveBrowser *archive() { return &m_archive; }
    QAbstractItemModel *tree() const;
    QVariantList favorites() const { return m_favorites; }
    QVariantList favoriteRows() const { return m_favoriteRows; }
    QVariantList thisPc() const { return m_thisPc; }
    QVariantList network() const { return m_network; }
    QStringList collapsedSections() const { return m_store.collapsedSections(); }
    QStringList recentLocations() const { return m_store.recentLocations(); }
    bool showHidden() const { return m_files.showHidden(); }
    void setShowHidden(bool on);
    bool archivesAsFolders() const { return m_store.pref(QStringLiteral("archivesAsFolders")); }
    void setArchivesAsFolders(bool on);
    bool systemDark() const;
    QString homePath() const;
    double lastOpenMs() const { return m_lastOpenMs; }

    Q_INVOKABLE void navigate(const QString &path);
    // what the path bar was given (Arke path_edit.rs:224-229, enter.rs:42-48): an archive on the disk typed with a
    // separator behind it (`a.zip/`) is gone into whatever opens the type; typed without one it opens as a double
    // click opens it (into it when it opens here, else with its program); anything else as navigate()
    Q_INVOKABLE void navigateTyped(const QString &typed);
    // a click on a sidebar heading folds the section to it or opens it again, remembered (Arke sections.rs:137)
    Q_INVOKABLE void toggleSection(const QString &section);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    // the back (or forward) button's menu: the folders of the history, nearest first, at most 15 (Arke
    // explorer/navigation.rs:894 `history_menu`, explorer.rs:1503 HISTORY_MENU_MAX): {path, name}
    Q_INVOKABLE QVariantList history(bool back) const;
    // the `steps`-th of them (1 is what the button opens), the ones passed over on the other side (navigation.rs:946)
    Q_INVOKABLE void goHistory(bool back, int steps);
    // "Clear history" in the path bar's menus (menu/commands.rs:232, path_bar.rs:789)
    Q_INVOKABLE void clearRecentLocations();
    Q_INVOKABLE void up();
    Q_INVOKABLE void sortBy(const QString &key, bool ascending);
    Q_INVOKABLE void setChoice(const QString &id, const QString &value);
    Q_INVOKABLE QStringList complete(const QString &typed) const;
    Q_INVOKABLE QModelIndex treeIndex(const QString &path) const;
    Q_INVOKABLE QString treePath(const QModelIndex &index) const;
    Q_INVOKABLE bool exists(const QString &path) const;
    Q_INVOKABLE QString folderIcon(const QString &name, bool expanded) const;
    Q_INVOKABLE QString savePath(const QString &name) const; // absolute target of the typed name
    // accept the selected paths (open), the typed name (save) or the folder (directory, save files);
    // browsing: a folder navigates, files open with their default app ("opened")
    Q_INVOKABLE QString accept(const QStringList &selected);
    Q_INVOKABLE void reject();

protected:
    // the window's mouse back / forward buttons and Browser Back / Forward keys, ahead of its items
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void activeChanged();
    void requestChanged();
    void currentFilterChanged();
    void choicesChanged();
    void currentNameChanged();
    void folderChanged();
    void viewChanged();
    void treeChanged();
    void placesChanged();
    void devicesChanged();
    void collapsedSectionsChanged();
    void showHiddenChanged();
    void recentLocationsChanged();
    void archivesAsFoldersChanged();
    void shown(double ms);
    void reveal(const QString &path); // select this entry once the folder lists
    void opened(const QStringList &paths); // browsing: files handed to their default app

private slots:
    // any signal of gvfs's MountTracker: a share came or went (Arke gvfs_devices.rs:323)
    void gvfsMountsChanged();

private:
    void start(Role role, const PickRequest &request);
    QString openFiles(const QStringList &selected);
    void end(Response response, const PickResult &result);
    void go(const QString &path, bool record);
    void loadPlaces();
    void loadDevices();
    void release();

    QPointer<QQuickWindow> m_window;
    Qt::MouseButtons m_navPressed; // side buttons pressed in the window and not yet released
    bool m_uiOk = false;
    quint64 m_id = 0;
    Role m_role = Role::Pick;
    Opener m_open;
    DefaultApp m_defaultApp;
    PickRequest m_req;
    int m_filter = -1;
    QString m_name;
    QList<Choice> m_choices;
    FolderModel m_files;
    ListColumns m_columns;
    TagColors m_tagColors;
    void applyColumns();
    bool m_applyingColumns = false;
    ArchiveBrowser m_archive{&m_files}; // browsing only: folders inside archives
    QFileSystemModel *m_tree = nullptr;
    QStringList m_history;
    qsizetype m_pos = -1;
    FolderView m_view;
    ViewStore m_store;
    QSharedPointer<const IconTheme> m_theme;
    QVariantList m_favorites;
    QVariantList m_favoriteRows;
    QVariantList m_thisPc;
    QVariantList m_network;
    QFileSystemWatcher m_configWatch;
    QSocketNotifier *m_mounts = nullptr;
    int m_mountsFd = -1;
    QElapsedTimer m_openClock;
    double m_lastOpenMs = -1;
};

} // namespace erabu
