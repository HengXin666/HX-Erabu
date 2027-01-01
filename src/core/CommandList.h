// The commands of Arke (crates/app/src/commands.rs COMMANDS): one list that the command palette (Ctrl+Shift+P)
// searches and Settings › Keyboard shortcuts edits. Each has its name, where its keys are bound and its default keys in
// Arke's spelling ("ctrl-shift-p"). Changed shortcuts are kept in the settings (SettingsStore "shortcuts": only the
// commands whose keys differ, id -> keys, commands.rs:13-16); a command given no keys has an empty list there.
// CommandListData.cpp is generated from Arke's list (scripts/arke/gen_command_list.py).
#pragma once

#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace erabu {

struct ArkeCommand
{
    QString id;       // stable, stored in settings
    QString name;     // zh-CN (cmd.<id>)
    QString en;       // English, which the palette also matches
    QString contexts; // where its keys are bound in Arke: WORKSPACE, EXPLORER, EXPLORER_PAGES, LIST, LISTS, ...
    QStringList keys; // default keys, the first one is shown
    QList<QPair<QString, QString>> also; // keys that work in one place only, kept when keys change
    bool changesFiles; // never run by another program (api.rs)
    bool global;       // works in every program (global_hotkey.rs): registered with the system, no key by default
    int arkeLine;      // commands.rs line
};

namespace CommandList {

const QList<ArkeCommand> &all();
const ArkeCommand *find(const QString &id);
// the keys a command has now: the user's when they changed them, else the defaults
QStringList keysFor(const QString &id, const QJsonObject &overrides);
// "ctrl-shift-p" -> "Ctrl+Shift+P" (QKeySequence's portable text), "" for a key Qt cannot name
QString toQt(const QString &arkeKey);
// "Ctrl+Shift+P" -> "ctrl-shift-p"
QString fromQt(const QString &qtKey);
// the commands whose keys (now) include key, in list order
QStringList commandsWithKey(const QString &arkeKey, const QJsonObject &overrides);
// overrides after giving id these keys (the same as its defaults removes the override); a key another command has is
// taken from it, as the shortcuts page does when the user confirms (shortcuts.rs)
QJsonObject withKeys(const QString &id, const QStringList &keys, const QJsonObject &overrides);

} // namespace CommandList

} // namespace erabu
