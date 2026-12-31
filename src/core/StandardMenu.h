// The file manager's own context-menu actions, as one table in MenuRegistry: where each shows (empty space,
// a file, a folder, several items), when it is enabled, its text, icon and shortcut. The host runs them: every
// action calls hooks.run(id, context, child), so this table stays free of UI and file code and is unit tested
#pragma once

#include "MenuRegistry.h"

namespace erabu {

namespace action {
inline constexpr char Open[] = "open";
inline constexpr char OpenNewTab[] = "openNewTab";
inline constexpr char OpenWith[] = "openWith";       // children: desktop ids, then "other"
inline constexpr char OpenWithOther[] = "other";
inline constexpr char Cut[] = "cut";
inline constexpr char Copy[] = "copy";
inline constexpr char Paste[] = "paste";             // into the folder shown
inline constexpr char PasteInto[] = "pasteInto";     // into the folder right-clicked
inline constexpr char CopyPath[] = "copyPath";
inline constexpr char Rename[] = "rename";
inline constexpr char RenameMany[] = "renameMany";   // several items: the batch rename dialog
inline constexpr char Trash[] = "trash";
inline constexpr char Delete[] = "delete";
inline constexpr char New[] = "new";                 // children: "folder", "file"
inline constexpr char Terminal[] = "terminal";
inline constexpr char Commands[] = "commands";       // children: the user's commands by index, then "edit"
inline constexpr char CommandsEdit[] = "edit";
inline constexpr char SelectAll[] = "selectAll";
inline constexpr char InvertSelection[] = "invertSelection";
inline constexpr char SortBy[] = "sortBy";           // children: "name", "size", "modified", "ascending", "descending"
inline constexpr char ShowHidden[] = "showHidden";
inline constexpr char Properties[] = "properties";
} // namespace action

struct StandardMenuHooks
{
    std::function<void(const QString &id, const MenuContext &context, const QString &child)> run;
    // "open with" programs for the selection: entries with the desktop id as id (the "other" item is added here)
    std::function<QList<MenuEntry>(const MenuContext &context)> openWith;
    // the user's own commands that apply here (the "edit" item is added here); unset: no commands submenu
    std::function<QList<MenuEntry>(const MenuContext &context)> commands;
};

void addStandardActions(MenuRegistry &registry, const StandardMenuHooks &hooks);

} // namespace erabu
