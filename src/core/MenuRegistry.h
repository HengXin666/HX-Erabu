// Context menus as data: a table of actions, each saying where it shows (empty space, one file, one folder,
// several items), for which MIME types and under what condition; build() turns the table and a click's
// context into a tree of entries the view draws. Built-in actions and extensions (archives) register alike
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <optional>
#include <utility>

namespace erabu {

// what was right-clicked
enum class MenuTarget : quint8 { Empty = 1, File = 2, Folder = 4, Multi = 8 };
using MenuTargets = quint8;
inline constexpr MenuTargets kAnyItem = quint8(MenuTarget::File) | quint8(MenuTarget::Folder) | quint8(MenuTarget::Multi);
inline constexpr MenuTargets kAnyTarget = kAnyItem | quint8(MenuTarget::Empty);

// where the folder shown lives: on disk, or inside an archive (its items are not files: open with, the terminal and
// the like do not apply there). InZip: inside an archive that can be changed, where the rows that put in, take away
// and rename show too (Arke menu/build.rs archive_menu, not_in_fixed_archive)
namespace MenuWhere {
inline constexpr quint8 OnDisk = 1;
inline constexpr quint8 InArchive = 2;
inline constexpr quint8 Anywhere = OnDisk | InArchive;
inline constexpr quint8 InZip = 4;
} // namespace MenuWhere

struct MenuItemInfo
{
    QString path;
    QString mime;
    bool isDir = false;
};

struct MenuContext
{
    MenuTarget target = MenuTarget::Empty;
    QString folder;              // the folder shown
    QList<MenuItemInfo> items;   // the selection the click acts on; empty on empty space
    bool folderWritable = true;  // false for recent:/// and read-only folders
    bool clipboardHasFiles = false;
    bool clipboardHasData = false; // no files but a picture or text, pasted as a new file (paste_data.rs)
    bool showHidden = false;
    QString sortKey;             // name | size | modified
    bool ascending = true;
    bool hasTabs = false;        // the window has tabs ("open in new tab")
    bool picking = false;        // the window answers another app's file chooser call (no custom commands)
    int rowCount = 0;            // rows shown (select all / invert)
    bool inArchive = false;      // the folder is inside an archive (MenuWhere::InArchive)
    bool archiveChangeable = false; // ... one that can be changed (MenuWhere::InZip)
    QString viewMode;            // list | grid: the view shown (查看 ▸ 详细信息 / 图标)
    QString undoVerb;            // what 撤销 undoes (撤销“移动”); empty: nothing to undo
    QString redoVerb;            // what 重做 redoes; empty: nothing to redo
    QStringList templates;       // the files of the Templates folder (新建 ▸ <模板>)
    // the other pane's folder in a split window (copy / move / extract / compress to the other pane); empty: no split
    QString peerFolder;
    bool peerOnDisk = false;     // the other pane shows a folder on disk (not inside an archive)
    bool pinned = false;         // the item (or the folder, on empty space) is one of the favorites
    bool searchMode = false;     // the list shows search results (no sort, no compress; open file location)
    bool canPasteShortcut = false; // the clipboard holds paths to make links to, and the folder is on disk
    bool canSplit = false;       // the window can split (在拆分窗格中打开)
    bool canNewWindow = false;   // the window can open another (在新窗口中打开)
    bool canPin = false;         // the window keeps favorites (添加到收藏夹)
    bool canSearch = false;      // the window can search a folder (在此文件夹中搜索)
    bool canReveal = true;       // a file manager can be asked to show items (在文件管理器中显示)
    QStringList viewModes;       // the views this window has, by Arke's names: details list icons columns photos
    QStringList sortKeys;        // the columns it sorts by: name modified type size

    // the target for a selection: nothing → Empty, one folder → Folder, one file → File, more → Multi
    static MenuTarget targetFor(const QList<MenuItemInfo> &items);
    QStringList paths() const;
    bool allWritable() const;    // each item's parent folder is writable (cut, rename, trash)
};

// The sections of a menu, top to bottom, as Arke builds them (crates/app/src/explorer/menu/build.rs:718-1088); a
// separator goes between two sections that both have rows. An item's menu: Open (打开, 作为文件夹打开, 在新标签页中打开) |
// New (one folder: 新建文件夹, 新建 ▸, 在此文件夹中搜索) | Place (one folder: 收藏夹, 在终端中打开) | Archive (extracting) |
// Compress (压缩, 移到新文件夹) | Peer (the other pane) | Go (新窗口, 拆分, 粘贴, 链接目标, 打开方式, 收藏夹, 复制路径, 显示,
// 属性, then extensions and the user's commands) | More (更多选项) | Actions (Arke's icon row: 剪切 复制 重命名 删除, drawn
// as buttons). The empty space's menu uses the Empty* sections (build.rs:728-811): EmptyNew (新建 粘贴 粘贴快捷方式 撤销
// 重做) | EmptyView (查看 排序方式 刷新) | EmptyArchive (整个包解压) | EmptyGo (复制路径, 在文件管理器中打开, 在终端中打开) |
// EmptyPlace (收藏夹, 属性, extensions) | More. The older names stay as aliases for extensions written against them
enum class MenuGroup {
    Open,
    New,
    Place,
    Archive,
    Compress,
    Peer,
    Go,
    EmptyNew,
    EmptyView,
    EmptyArchive,
    EmptyGo,
    EmptyPlace,
    More,
    Actions,
    // aliases
    Create = New,
    Tools = Place,
    Extension = Go,
    Properties = Go,
    Clipboard = Go,
    OpenWith = Go,
    Select = Go,
    View = EmptyView,
    Edit = Actions,
};

struct MenuEntry
{
    QString id;                  // action id; a submenu child is "<parent id>/<child id>"
    QString text;
    QString icon;                // Lucide name (HX-UI Icon), an image url or an absolute image path
    QString themeIcon;           // an icon theme name drawn in its colours (a program's icon); icon when the theme lacks it
    QString shortcut;
    bool enabled = true;
    bool danger = false;
    bool checkable = false;
    bool checked = false;
    bool separator = false;
    QList<MenuEntry> children;   // non-empty: a submenu
    QString entry;               // the Arke entry its row is (MenuEntries, MenuLayout); empty: none
    // the access key (menus.yml access.*) and where it is in text; -1: written after it as "(X)" (Chinese, access.rs
    // writes_key_after). QChar(): none
    QChar access;
    int accessAt = -1;
    bool actions = false;        // the icon row: children are its buttons (cut, copy, rename, delete)

    QVariantMap toVariant() const;
};

struct MenuAction
{
    QString id;                  // unique; a "/" is not allowed (it joins submenu ids)
    QString text;
    QString icon;
    QString shortcut;
    MenuGroup group = MenuGroup::Extension;
    int order = 0;               // within the group, low first
    MenuTargets targets = kAnyItem;
    bool danger = false;
    // non-empty: shows only when every item's MIME type is one of these, a subtype of one (QMimeDatabase
    // inheritance and aliases), or matches "type/*"; never on empty space
    QStringList mimeTypes;
    std::function<bool(const MenuContext &)> visible;   // unset: shown
    std::function<bool(const MenuContext &)> enabled;   // unset: enabled
    std::function<bool(const MenuContext &)> checked;   // set: a check item
    std::function<QList<MenuEntry>(const MenuContext &)> children; // set: a submenu (ids relative to this action)
    // runs the action; child is the submenu child's id ("" for a plain item)
    std::function<void(const MenuContext &, const QString &child)> run;
    // set: the text for this context (e.g. 解压到 “<包名>/”); unset: text
    std::function<QString(const MenuContext &)> label;
    quint8 where = MenuWhere::OnDisk; // MenuWhere flags: an action for real files only shows on disk
    // set: the group and order on empty space, where Arke's menu puts the row elsewhere (复制路径, 终端, 属性)
    std::optional<std::pair<MenuGroup, int>> onEmpty;
    // the children are rows of the menu itself ("<id>/<child>"), not a submenu (the user's commands)
    bool inlineChildren = false;
    // false: a key runs it (trigger) but the menu does not list it (全选, 反选, 永久删除, 显示隐藏文件)
    bool inMenu = true;
    // a button of the icon row (MenuGroup::Actions), not a row
    bool button = false;
    // MenuWhere flags where a key-only action (inMenu false) is listed after all: 永久删除 is the icon row's 删除 in a
    // zip, which has no trash (Arke menu/build.rs archive_menu, ops.rs delete_paths)
    quint8 listedWhere = 0;
    // the Arke entry and access.* name of its row; unset: what MenuEntries says of its id
    QString entry;
    QString access;
};

class MenuRegistry
{
public:
    // adds or replaces (same id) an action
    void add(MenuAction action);
    bool remove(const QString &id);
    bool contains(const QString &id) const;
    // the entries for this context: groups in order, separated; empty submenus and empty groups left out
    QList<MenuEntry> build(const MenuContext &context) const;
    // runs "<id>" or "<id>/<child>" when it is in the menu for this context and enabled; false otherwise
    bool trigger(const QString &id, const MenuContext &context) const;

    static bool mimeMatches(const QString &mime, const QStringList &patterns);

private:
    bool applies(const MenuAction &a, const MenuContext &c) const;
    QList<MenuAction> m_actions;
};

QVariantList toVariantList(const QList<MenuEntry> &entries);

} // namespace erabu
