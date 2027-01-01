// Context menus as data: a table of actions, each saying where it shows (empty space, one file, one folder,
// several items), for which MIME types and under what condition; build() turns the table and a click's
// context into a tree of entries the view draws. Built-in actions and extensions (archives) register alike
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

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
    bool showHidden = false;
    QString sortKey;             // name | size | modified
    bool ascending = true;
    bool hasTabs = false;        // the window has tabs ("open in new tab")
    bool picking = false;        // the window answers another app's file chooser call (no custom commands)
    int rowCount = 0;            // rows shown (select all / invert)
    bool inArchive = false;      // the folder is inside an archive (MenuWhere::InArchive)
    bool archiveChangeable = false; // ... one that can be changed (MenuWhere::InZip)

    // the target for a selection: nothing → Empty, one folder → Folder, one file → File, more → Multi
    static MenuTarget targetFor(const QList<MenuItemInfo> &items);
    QStringList paths() const;
    bool allWritable() const;    // each item's parent folder is writable (cut, rename, trash)
};

// groups in menu order; a separator goes between groups that both have entries
enum class MenuGroup { Open, OpenWith, Extension, Archive, Clipboard, Edit, Create, Tools, Select, View, Properties };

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
