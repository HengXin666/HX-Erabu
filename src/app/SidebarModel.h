// The sidebar's state and what its rows do (singleton Sidebar for QML): one flat list of rows as Arke draws its
// places column (crates/app/src/workspace/sidebar/layout.rs), in the sections' order the user arranged: Home, the
// Favorites heading with its tiles, its list and the list's groups, the Recycle Bin when it is a section, This PC
// (the user folder, every storage mount, the volumes not mounted yet) and Network (network mounts, gvfs shares,
// saved locations), each place a tree of its folders. Headings fold their section, remembered; sections and places
// can be hidden, moved and shown again. The menus of the rows are built here (Arke workspace/sidebar/menu.rs:730
// `folder_menu`, sections.rs:282 `item_menu`), so the same place has the same rows everywhere; QML only draws.
// Favorites and saved network locations are KDE's places file, read and written back (UserPlaces): Dolphin and the
// sidebar show the same places. docs/arke-parity/sidebar.md has the whole table
#pragma once

#include "Favorites.h"
#include "Mounts.h"
#include "UserPlaces.h"
#include "ViewStore.h"

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <memory>

namespace erabu {

class Disks;
class NetMounts;

class SidebarModel : public QAbstractListModel
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Sidebar)
    QML_SINGLETON
    // the folder the window shows: its row is marked, and the tree follows it while `follow` is on
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY currentChanged)
    // the tree lists hidden folders while the file list shows them (Arke tree.rs:128 `Hiding`)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(QVariantList tiles READ tiles NOTIFY tilesChanged) // {key, path, label, icon, themeIcon, tooltip}
    Q_PROPERTY(bool follow READ follow NOTIFY followChanged)
    Q_PROPERTY(int width READ width WRITE setWidth NOTIFY widthChanged)
    // the sidebar collapsed to its column of icons (Arke workspace/rail.rs, Ctrl+B), remembered
    Q_PROPERTY(bool railed READ railed WRITE setRailed NOTIFY railedChanged)
    // the collapsed sidebar opens over the content while the pointer rests on it (Arke settings.rs:1160
    // `sidebar_peek`, off by default; turned on or off from the column's menu, rail.rs:817 `peek_menu`)
    Q_PROPERTY(bool peek READ peek WRITE setPeek NOTIFY peekChanged)
    // the Recycle Bin is a button at the foot (Arke's default, sidebar/foot.rs) rather than a section
    Q_PROPERTY(bool recycleInFoot READ recycleInFoot NOTIFY sectionsChanged)
    // what the window can do with a folder besides showing it; the rows for it show only then
    Q_PROPERTY(bool canOpenTabs MEMBER m_canTabs NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canOpenWindows MEMBER m_canWindows NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canSplit MEMBER m_canSplit NOTIFY capabilitiesChanged)
    // the clipboard has files to paste (for "粘贴" in a place's menu)
    Q_PROPERTY(bool canPaste MEMBER m_canPaste NOTIFY capabilitiesChanged)
    Q_PROPERTY(QString trashFolder READ trashFolder CONSTANT)
    // the path bar's leading › lists these (Arke path_bar.rs:638 `roots`): This PC's home folder and mounted drives
    // {label, path, icon, kind profile|drive, freeText}, Network's mounted places {label, path, icon, kind drive}
    // the folders on the favorites, tiles and list (Arke settings/favorites.rs:57 `is_pinned`), for the Properties
    // window's 添加到收藏夹 / 从收藏夹移除 (properties/commands.rs:216 `toggle_favorite`)
    Q_PROPERTY(QStringList favoritePaths READ favoritePaths NOTIFY tilesChanged)
    Q_PROPERTY(QVariantList thisPc READ thisPc NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList network READ network NOTIFY devicesChanged)

public:
    enum Roles {
        KindRole = Qt::UserRole + 1, // home heading tiles group groupEmpty place folder loading recycle
        KeyRole,
        SectionRole,
        LabelRole,
        PathRole,
        IconRole,      // Lucide name
        ThemeIconRole, // the places file's icon, when it is its own
        DepthRole,
        ExpandableRole,
        ExpandedRole,
        FreeTextRole,
        UsedRole,
        TooltipRole,
        MarkedRole,
        FavoriteRole,
        MountedRole,
        BusyRole,
        CollapsedRole,
        CountRole,
        AddButtonRole,
        GroupRole,
    };

    struct Config
    {
        QString stateFile;  // the sidebar's own state (ViewStore JSON)
        QString placesFile; // KDE's user-places.xbel
        QString gtkConfig;  // $XDG_CONFIG_HOME, for GTK's bookmarks when there is no places file
        QString home;
        QString gvfsRoot;
        QString trashDir;   // the home trash's files folder
        // the known folders in Arke's order with their names and icons: Desktop, Downloads, Documents, Pictures,
        // Music, Videos
        struct Known
        {
            QString path, label, icon, xdgTitle;
        };
        QList<Known> known;
        std::function<QList<Drive>()> drives; // the storage mounts, with their space
        std::function<QList<Share>()> shares; // the SMB shares gvfs mounted
        bool system = true; // watch the mount table, the places file and UDisks; false in tests
        static Config fromEnvironment();
    };

    explicit SidebarModel(QObject *parent = nullptr);
    SidebarModel(Config config, QObject *parent);
    ~SidebarModel() override;
    static SidebarModel *create(QQmlEngine *, QJSEngine *);
    static SidebarModel *instance(); // the one QML made, if it did

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString current() const { return m_current; }
    void setCurrent(const QString &path);
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool on);
    QVariantList tiles() const;
    bool follow() const;
    int width() const;
    void setWidth(int w);
    bool railed() const;
    bool peek() const;
    void setPeek(bool on);
    void setRailed(bool on);
    bool recycleInFoot() const;
    QString trashFolder() const { return m_cfg.trashDir; }
    QVariantList thisPc() const { return roots(QStringLiteral("thisPc")); }
    QVariantList network() const { return roots(QStringLiteral("network")); }

    Q_INVOKABLE int indexOfKey(const QString &key) const;
    Q_INVOKABLE QVariantMap row(const QString &key) const;
    // a click on a row: a heading folds its section, a group folds, a place opens (mounted first when it must be)
    Q_INVOKABLE void activate(const QString &key);
    // the chevron, Space or Left / Right: a folder opens or closes in the tree
    Q_INVOKABLE void toggle(const QString &key);
    Q_INVOKABLE void setExpanded(const QString &key, bool open);
    // a drag rested on a closed folder row for Arke's spring delay (explorer/drop_policy.rs:244, 800 ms): it opens;
    // true when it was closed (tree.rs:1637 `spring_expand`). The drag ended: without a drop, what it opened closes
    // again, last first (spring.rs:292 `settle`)
    Q_INVOKABLE bool springExpand(const QString &key);
    Q_INVOKABLE void springSettle(bool dropped);
    static constexpr int springDelay = 800;
    // the menu of a row, of a tile ("tile:<path>") or of the sidebar's empty space (""), as HX-UI's Menu entries
    Q_INVOKABLE QVariantList menu(const QString &key) const;
    Q_INVOKABLE void trigger(const QString &key, const QString &id);
    // a favorite, a group, a network place or a folder of the tree named in place; false when nothing changed
    Q_INVOKABLE bool rename(const QString &key, const QString &text);
    // the name the rename box starts with
    Q_INVOKABLE QString renameText(const QString &key) const;
    // files or folders let go on a row: into its folder (move or copy), as favorites on a heading or between
    // tiles (`at`: where among the tiles, -1 the end), into the trash on the Recycle Bin
    // where a drop on key lands: {kind: add (favorites) | folder | trash | "", path}
    Q_INVOKABLE QVariantMap dropTarget(const QString &key) const;
    Q_INVOKABLE QString dropAction(const QString &key, bool shift, bool ctrl) const; // "" move copy add trash
    Q_INVOKABLE void drop(const QString &key, const QStringList &paths, const QString &action, int at = -1);
    Q_INVOKABLE void addFavorites(const QStringList &paths);
    Q_INVOKABLE void setFavorite(const QString &path, bool on); // pin it (tiles, else the list) or take it off, undoable
    QStringList favoritePaths() const;
    // "更改图标…": a picture on this computer as the favorite's icon, shown where the favorite is (Arke #1205)
    Q_INVOKABLE bool setFavoriteIcon(const QString &path, const QString &file);
    Q_INVOKABLE void moveTile(const QString &path, int to);
    Q_INVOKABLE void moveListRow(const QString &key, int toRow);
    // Shift+Alt with Up / Down on a heading, a favorite or a group title: it moves among its kind
    Q_INVOKABLE bool moveByKey(const QString &key, int delta);
    // a group title dragged onto another group (its title or one of its rows): it takes that group's place
    // (Arke groups.rs:480 `move_group`, :489 `group_over`)
    Q_INVOKABLE bool moveGroupOnto(const QString &key, const QString &overKey);
    // a favorite taken off by dragging it out of the sidebar, or with Delete: Undo puts it back
    Q_INVOKABLE void takeOff(const QString &key);
    Q_INVOKABLE void undoTakeOff();
    // Arke's "Add network location" dialog: smb | sftp | webdav | ftp, and how it signs in
    Q_INVOKABLE QVariantList netProtocols() const;
    Q_INVOKABLE QString addNetworkPlace(const QVariantMap &form, const QString &password);
    Q_INVOKABLE void signIn(const QString &url, const QString &user, const QString &password);

public slots:
    void reload();

signals:
    void currentChanged();
    void showHiddenChanged();
    void tilesChanged();
    void followChanged();
    void widthChanged();
    void railedChanged();
    void peekChanged();
    void sectionsChanged();
    void devicesChanged();
    void capabilitiesChanged();
    // what the window does: show a folder, or the other ways of opening one
    void openRequested(const QString &path);
    void openInNewTab(const QString &path);
    void openInNewWindow(const QString &path);
    void openInSplit(const QString &path);
    void homeRequested();
    void trashRequested(); // the Recycle Bin row: the window's trash page
    // a file operation the file list's actions carry out: copy, cut, paste, copyPath, terminal, properties, trash,
    // delete, transfer (paths into target; arg move or copy), openWith (arg the program's desktop id)
    void fileAction(const QString &id, const QStringList &paths, const QString &target, const QString &arg);
    void renameRequested(const QString &key);
    void chooseIconRequested(const QString &path);
    void addNetworkRequested();
    void signInRequested(const QString &url, const QString &user, const QString &reason);
    void networkDone(const QString &url, const QString &error); // the dialog's connect ended
    // a question before acting (emptyTrash, restoreAll), answered with trigger(key, id + ":yes")
    void confirmRequested(const QString &key, const QString &id, const QString &title, const QString &text, const QString &ok);
    void notice(const QString &text, const QString &kind, bool undo);

private:
    struct Row
    {
        QString kind, key, section, label, path, icon, themeIcon, tooltip, freeText, group, url, block;
        int depth = 0;
        int count = -1;
        double used = -1;
        bool expandable = false, expanded = false, marked = false, favorite = false, mounted = true, busy = false,
             collapsed = false, addButton = false, tree = false, remote = false, drive = false, ejectable = false,
             gone = false;
    };
    struct Place
    {
        QString path, label, icon, section; // section thisPc | network
        QString device, block, url;          // a drive's device, a volume's UDisks object, a network place's URL
        bool remote = false, drive = false, mounted = true, ejectable = false, optical = false, udisksMounted = false,
             bookmark = false, share = false, profile = false;
        qint64 free = -1, total = -1;
    };
    struct Listing
    {
        bool done = false;
        QStringList dirs;
        QSet<QString> leaves;
    };

    Config m_cfg;
    ViewStore m_store;
    UserPlaces m_places;
    bool m_hasPlacesFile = false;
    Favorites m_fav;
    QList<Row> m_rows;
    QHash<QString, int> m_index;
    QList<Place> m_devices;
    QString m_current;
    bool m_showHidden = false;
    bool m_canTabs = false, m_canWindows = false, m_canSplit = false, m_canPaste = false;
    QSet<QString> m_openPc;  // folders open under This PC and Network
    QSet<QString> m_openFav; // folders open under the favorites list (Arke #424)
    QHash<QString, Listing> m_listings;
    QFileSystemWatcher m_watch;
    QTimer m_rebuildSoon;
    QSocketNotifier *m_mountsNote = nullptr;
    int m_mountsFd = -1;
    Disks *m_disks = nullptr;
    NetMounts *m_net = nullptr;
    QString m_pendingOpen; // a place being mounted opens once it is
    QStringList m_sprung;    // rows a resting drag opened (springExpand)
    QByteArray m_undoPlaces; // the places file before the last take-off
    QJsonObject m_undoFav;

    QVariantList roots(const QString &section) const;

    // state
    QStringList sectionOrder() const;
    QStringList hiddenSections() const;
    QStringList collapsed() const;
    QStringList hiddenPlaces() const;
    void setList(const char *key, const QStringList &list);
    void saveState();

    void loadPlaces();
    bool savePlaces();
    void loadDevices();
    void rebuild();
    void publish(QList<Row> rows);
    void addTree(QList<Row> &rows, const Row &parent, bool favorite);
    void list(const QString &dir);
    void followCurrent();
    const Row *rowOf(const QString &key) const;
    Row tileRow(const QString &path) const;
    QString favoriteLabel(const UserPlaces::Entry &e) const;
    QString favoriteDefault(const QString &path) const;
    QString favoriteIcon(const QString &path, const QString &themeIcon, QString *theme) const;
    QList<UserPlaces::Entry> favoriteEntries() const;
    QList<UserPlaces::Entry> remoteEntries() const;
    void ensurePlacesFile();
    QVariantList folderMenu(const Row &r) const;
    QVariantList sectionMenu(const QString &section) const;
    QVariantList spaceMenu() const;
    void runFolder(const Row &r, const QString &id);
    void runSection(const QString &section, const QString &id);
    void openPlace(const Row &r);
    void mountAndOpen(const Row &r);
    void toggleSection(const QString &section);
    void pin(const QString &path);
    void unpin(const QString &path, bool undoable);
    void hidePlace(const Row &r);
    QString udiOf(const QString &device) const;
    void emptyTrash();
    void restoreAll();
};

} // namespace erabu
