// The file manager's own context-menu actions, in the rows, order, groups and words of Arke's menus
// (crates/app/src/explorer/menu/build.rs:718-1088, zh-CN of crates/app/locales/menus.yml), as one table in MenuRegistry: where each shows (empty space,
// a file, a folder, several items), when it is enabled, its text, icon and shortcut. The host runs them: every
// action calls hooks.run(id, context, child), so this table stays free of UI and file code and is unit tested
#pragma once

#include "MenuRegistry.h"

namespace erabu {

namespace action {
// Arke's MenuCommand names in comments (crates/app/src/explorer/menu.rs)
inline constexpr char Open[] = "open";                       // Open
inline constexpr char OpenAsFolder[] = "archive.open";       // OpenAsFolder: the archive feature's row
inline constexpr char OpenNewTab[] = "openNewTab";           // OpenInNewTab
inline constexpr char NewFolderIn[] = "newFolderIn";         // NewFolderIn: one folder, a new folder in it
inline constexpr char NewIn[] = "newIn";                     // one folder's 新建 ▸ children: "file", "folder"
inline constexpr char New[] = "new";                         // empty space's 新建 ▸ children: "folder", "text", "template:<n>"
inline constexpr char SearchInFolder[] = "searchInFolder";   // SearchInFolder
inline constexpr char TogglePin[] = "togglePin";             // TogglePin (添加到收藏夹 / 从收藏夹中移除): a folder, or the one shown
inline constexpr char TogglePinFile[] = "togglePinFile";     // TogglePin of a file (file_pin_label)
inline constexpr char Terminal[] = "terminal";               // OpenTerminal
inline constexpr char ExtractTo[] = "archive.extractSubdir"; // ExtractToFolder: the archive feature's row
inline constexpr char ExtractHere[] = "archive.extractHere"; // ExtractHere: the archive feature's row
inline constexpr char Compress[] = "archive.compressZip";    // Compress: the archive feature's row
inline constexpr char MoveToNewFolder[] = "moveToNewFolder"; // MoveToNewFolder
inline constexpr char CopyToPeer[] = "copyToPeer";           // CopyToPeer
inline constexpr char MoveToPeer[] = "moveToPeer";           // MoveToPeer
inline constexpr char ExtractToPeer[] = "extractToPeer";     // ExtractToPeer
inline constexpr char CompressToPeer[] = "compressToPeer";   // CompressToPeer
inline constexpr char OpenNewWindow[] = "openNewWindow";     // OpenInNewWindow
inline constexpr char OpenInSplit[] = "openInSplit";         // OpenInSplit
inline constexpr char Paste[] = "paste";                     // Paste: into the folder shown
inline constexpr char PasteShortcut[] = "pasteShortcut";     // PasteShortcut: links to the clipboard's items
inline constexpr char PasteInto[] = "pasteInto";             // PasteInto: into the folder right-clicked
inline constexpr char GoToLinkTarget[] = "goToLinkTarget";   // GoToLinkTarget
inline constexpr char OpenFileLocation[] = "openFileLocation"; // OpenHitLocation (search results)
inline constexpr char OpenFileLocationNewTab[] = "openFileLocationNewTab"; // OpenHitLocationInNewTab
inline constexpr char OpenWith[] = "openWith";               // OpenWith ▸ children: desktop ids, then "other"
inline constexpr char OpenWithOther[] = "other";             // ChooseApp
inline constexpr char AddToShelf[] = "addToShelf";           // AddToShelf (no shelf here: not listed)
inline constexpr char CopyPath[] = "copyPath";               // CopyPath
inline constexpr char CopyRelativePath[] = "copyRelativePath"; // CopyRelativePath
inline constexpr char Reveal[] = "reveal";                   // RevealInExplorer: 在文件管理器中显示 / 打开
inline constexpr char Properties[] = "properties";           // Properties
inline constexpr char MoreOptions[] = "moreOptions";         // MoreOptions ▸ other file managers' actions
inline constexpr char Cut[] = "cut";                         // Cut (icon row)
inline constexpr char Copy[] = "copy";                       // Copy (icon row)
inline constexpr char Rename[] = "rename";                   // Rename (icon row); several items: Arke's numbered names
inline constexpr char RenameMany[] = "renameMany";           // HX-Erabu's batch rename dialog (no row; its own key)
inline constexpr char Trash[] = "trash";                     // Delete (icon row): to the trash
inline constexpr char Delete[] = "delete";                   // DeleteForever: Shift+Delete, Shift+click on 删除
inline constexpr char Undo[] = "undo";                       // Undo
inline constexpr char Redo[] = "redo";                       // Redo
inline constexpr char View[] = "view";                       // View ▸ children: "list", "grid"
inline constexpr char SortBy[] = "sortBy";                   // SortBy ▸ children: "name", "size", "modified", "ascending", "descending"
inline constexpr char Refresh[] = "refresh";                 // Refresh
inline constexpr char Commands[] = "commands";               // Custom: the user's commands, rows "commands/<n>"
inline constexpr char SelectAll[] = "selectAll";             // keys only
inline constexpr char InvertSelection[] = "invertSelection"; // keys only
inline constexpr char ShowHidden[] = "showHidden";           // keys only
} // namespace action

// the 打开方式 row's glyph, and a program's when its own icon can't be found (Arke open_with.rs:65-66, 85: the one
// Icon::OpenWith for both; a program's window, not the icon views' layout-grid: one icon, one action, #69)
inline constexpr char kOpenWithGlyph[] = "app-window";

struct StandardMenuHooks
{
    std::function<void(const QString &id, const MenuContext &context, const QString &child)> run;
    // the right-clicked file's programs: entries with the desktop id as id (选择其他应用 is added here)
    std::function<QList<MenuEntry>(const MenuContext &context)> openWith;
    // the user's own commands that apply here, each a row of the menu; unset: none
    std::function<QList<MenuEntry>(const MenuContext &context)> commands;
    // 更多选项 ▸: what other file managers add to their menus for this click; unset or empty: no row
    std::function<QList<MenuEntry>(const MenuContext &context)> moreOptions;
};

void addStandardActions(MenuRegistry &registry, const StandardMenuHooks &hooks);

// 新建's file types: the files of the Templates folder (XDG_TEMPLATES_DIR of <configDir>/user-dirs.dirs, else
// ~/Templates; none when it is set to the home folder), by name; folders and hidden files left out. As Arke on
// Linux (crates/platform/src/linux/templates.rs:15-45, user_dirs.rs:56-91)
QStringList templateFiles(const QString &home, const QString &configDir);

} // namespace erabu
