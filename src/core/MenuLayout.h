// The order of the context menus' rows as Settings › Context menu arranges it (Arke crates/app/src/menu_layout.rs and
// the parts of explorer/menu/build.rs that apply it: as_set, buttons_as_rows, hide_entries, order_slot). One order for
// every menu: each menu has only some of the rows, in that order, with a line where the order has one between them.
//
// A layout is text, one token per place: an entry's key (`open`, ..., `cut`; MenuEntries), `icon:<key>` for a button
// of the icon row, `-` for a line, `pin:<key>` for another program's command pinned to the menu, `cmd:<id>` for one of
// the user's commands, `group:<id>:<name>` ... `/group` for a submenu of the user's own. An empty layout is the menus
// as built (nothing rearranged). `hidden` lists the entries turned off (what can't be turned off, isCoreEntry, stays).
// Pure: no settings file here; whoever keeps the setting passes it in
#pragma once

#include "MenuRegistry.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace erabu {

namespace menulayout {

// menu_layout.rs:122-180, the built-in layout: a folder's menu top to bottom, with the entries other menus have
const QStringList &defaultLayout();
// menu_layout.rs:70: the entries that are buttons of the icon row as built
const QStringList &buttons();
// whether the entry can be a button of the icon row: one click, with an icon (menu_layout.rs:72-75)
bool canBeButton(const QString &key);

struct Token
{
    enum Kind { Entry, Icon, Line, Pin, Submenu, End };
    Kind kind = Line;
    QString key;   // Entry, Icon: the entry (or cmd:<id>); Pin: the pin key; Submenu: group:<id>
    QString name;  // Submenu: its name

    static std::optional<Token> parse(const QString &text); // nullopt for a token this version doesn't know
    QString text() const;                                   // as stored
    QString entryKey() const;                               // the entry it places (row or button) or submenu it begins
    bool goesInside() const;                                // can be in a submenu of the user's own
    bool operator==(const Token &o) const { return kind == o.kind && key == o.key && name == o.name; }
};

// `stored` as a whole layout with the user's commands `own` (cmd:<id>) and `pinned` pins: the tokens it knows, each
// once; an entry it doesn't mention right after the one before it in the default; `own` and `pinned` it doesn't
// place right above 更多选项; every submenu ended before what can't be in one (menu_layout.rs:289-375)
QList<Token> resolve(const QStringList &stored, const QStringList &own = {}, const QStringList &pinned = {});

struct Place
{
    int at = 0;      // index in the layout: rows sort by it
    int group = 0;   // a line goes between rows of different groups
    int inside = -1; // the user's submenu it is in (index into Plan::submenus), -1: the menu itself
};

struct Plan
{
    struct Sub
    {
        QString key, name;
        Place place;
    };
    QList<QPair<QString, Place>> rows;
    QList<Sub> submenus;
    QStringList icons; // the icon row's buttons, in order

    static Plan of(const QList<Token> &layout);
    std::optional<Place> place(const QString &key) const;
    int iconAt(const QString &key) const; // -1: not a button
    // the icon row's buttons have their names under them while it holds only the built ones (menu_layout.rs:806-815)
    bool namesButtons(const QStringList &hidden) const;
};

// the plan of a stored layout, or nullopt while the menus are as built (menu_layout.rs:843-862)
std::optional<Plan> plan(const QStringList &stored, const QStringList &own = {}, const QStringList &pinned = {});

// `entries` as the layout arranges them (build.rs:1382-1442 buttons_as_rows, menu_layout.rs:886-947 arrange): the icon
// row holds what the plan puts there, in its order, every other command is a row sorted by its entry's place with a
// line between groups; a row of no entry stays with the one before it; the user's submenus fold their rows into one
QList<MenuEntry> arrange(QList<MenuEntry> entries, const Plan &plan);

// `entries` without the entries `hidden` turns off, in submenus and the icon row too (one left with nothing goes),
// and with no line at either end or twice in a row (build.rs:1612-1652)
QList<MenuEntry> hideEntries(QList<MenuEntry> entries, const QStringList &hidden);

// a menu as Settings › Context menu sets it (build.rs:1561-1588): arranged by `stored` (as built while it is empty),
// without what `hidden` turns off. `extended` (Shift held): everything comes back
QList<MenuEntry> asSet(QList<MenuEntry> entries, const QStringList &stored, const QStringList &hidden, bool extended,
                       const QStringList &own = {});

// layout editing, as the Settings editor does it (menu_layout.rs:577-703)
QList<Token> dropped(const QList<Token> &layout, int from, std::optional<int> after, std::optional<int> before);
QList<Token> withLine(const QList<Token> &layout, int above, int *at = nullptr);
QList<Token> putIn(const QList<Token> &layout, int from, int submenu);
QList<Token> withSubmenu(const QList<Token> &layout, const QString &name, const QStringList &hidden, QString *key = nullptr);
QList<Token> takenApart(const QList<Token> &layout, const QString &key);
void renameSubmenu(QList<Token> &layout, const QString &key, const QString &name);
// what to store for `layout`: nothing while it is `built`
QStringList stored(const QList<Token> &layout, const QList<Token> &built);

} // namespace menulayout

} // namespace erabu
