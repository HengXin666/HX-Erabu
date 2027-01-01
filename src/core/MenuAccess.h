// Access keys of the context menus (Arke crates/app/src/explorer/menu/access.rs): the letter that picks a row, how
// a row shows it, and what a typed letter comes to. Chinese writes every key after the text as "(O)" (access.rs
// writes_key_after); a Western label underlines the letter's first occurrence in it
#pragma once

#include "MenuRegistry.h"

namespace erabu {

// where `letter` goes in `label`: its first occurrence (any case) outside `skip`, or -1 when it is written after the
// text ("(X)"): always so when `after` (access.rs:22-38)
int accessPosition(QChar letter, const QString &label, const QString &skip = {}, bool after = true);

// gives each row of each level its position (accessAt), and takes a letter away from a row when a row above it has it
// already (a menu gives a key to one row only, access.rs:69-83); icon row buttons keep theirs, they may share
void assignAccess(QList<MenuEntry> &entries, bool after = true);

// the text a row draws: the label, with the key after it as "(O)" when it is not a letter of it (access.rs:205-213)
QString accessText(const MenuEntry &entry);

struct AccessHit
{
    enum Kind { Nothing, Run, Open, Move };
    Kind kind = Nothing;
    int row = -1;       // Open, Move: the row; Run: the row (-1 for an icon button)
    QString id;         // Run: what runs
};

// a letter typed in a menu level (access.rs:122-163): one enabled row or button with it runs (a submenu opens), several
// rows move the highlight to the next one after `highlighted`, round the end. Disabled rows are skipped; icon buttons
// count, but only a lone match runs them. `shift`: Delete's key deletes for good (shift_hit)
AccessHit accessHit(const QList<MenuEntry> &entries, int highlighted, QChar typed, bool shift = false);

// what a click runs: Shift+click on 删除 deletes for good, as in File Explorer (access.rs:196-201)
QString clickCommand(const QString &id, bool shift);

} // namespace erabu
