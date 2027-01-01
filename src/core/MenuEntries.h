// Arke's entries of the context menus (crates/app/src/menu_entries.rs), as one table: each entry's key (what a layout
// and the hidden list know it by, never changed), its icon, its names, whether it is a submenu or rows only, and
// whether it can be turned off; and for each command of the menus its entry, its access letter (menus.yml access.*),
// its own glyph and the key its row shows (commands.rs). The menu (StandardMenu) and the layout (MenuLayout) read it;
// nothing here knows about Qt widgets or files
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace erabu {

struct EntryDef
{
    const char *key;          // menu_entries.rs `key`
    const char *icon;         // its icon (a Lucide name, the nearest to Arke's assets::Icon)
    QStringList labels;       // zh-CN of its locale keys, joined " / " in Settings when several
    bool rowOnly = false;     // a submenu, rows without an icon, or several rows: never an icon row button
    bool core = false;        // can be moved but not turned off
};

// the entries in menu_entries.rs:220-401 order
const QList<EntryDef> &entryDefs();
const EntryDef *entryDef(const QString &key);
bool isCoreEntry(const QString &key);

struct CommandDef
{
    QString id;               // HX-Erabu's action id (StandardMenu action::*)
    QString entry;            // the entry its row is; empty: a row of no entry of its own (menu_entries.rs `others`)
    QString glyph;            // its icon: the entry's unless it has its own
    QString label;            // its row's text (zh-CN), the entry's first unless it has its own
    QString access;           // the `access.*` name its row takes; empty: no letter
    QString shortcut;         // the key its row shows (commands.rs), empty when it shows none
    bool local = false;       // needs a file on this PC (archives, programs, the file manager)
    bool putsIn = false;      // puts something into the folder
    bool takesAway = false;   // takes items away from where they are
};

// what the menus know of a command; nullptr for one that is no one's (an extension's row)
const CommandDef *commandDef(const QString &id);
const QList<CommandDef> &commandDefs();

// the zh-CN letter of `access.<name>` (menus.yml), as Arke's Linux build takes it: the rows naming the file manager
// read `access.<name>_linux` (access.rs:57-63); QChar() for none
QChar accessLetter(const QString &name);

} // namespace erabu
