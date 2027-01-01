# Context menu and file operations

How HX-Erabu's right-click menu is built, how to add actions to it (archives and other extensions), and the
file operations behind it.

## Layers

| Layer | Files | What it does |
|---|---|---|
| Table | `src/core/MenuRegistry.*` | `MenuAction` rows (id, text, icon (Lucide name, or `themeIcon` / an image path, see below), shortcut, group, order, targets, MIME types, `visible` / `enabled` / `checked` / `children` predicates, `run`). `build(context)` gives the entry tree; `trigger(id, context)` runs one. Qt Core only, tested in `tests/tst_menu.cpp`. |
| Built-in actions | `src/core/StandardMenu.*` | The file manager's own rows, in the rows, order, groups and words of Arke's menus (Arke `crates/app/src/explorer/menu/build.rs:718-1088`, zh-CN of `crates/app/locales/menus.yml`; the row-by-row table is `arke-parity/files.md` B1 / B2). Each calls `StandardMenuHooks::run`. |
| Actions | `src/app/FileActions.*` | QML singleton `FileActions`: builds the context of a click, runs the actions, the clipboard, file jobs, conflicts, undo and redo, batch rename, the user's commands, open with, terminal, properties. View-only actions come back as `viewRequested(id, paths, arg)`. |
| View | `qml/FileUi.qml` | HX-UI-Qt 0.19 `Menu { model }`, the conflict / delete / properties dialogs, `BatchRenameDialog.qml`, `CommandsDialog.qml`, `TaskPanel`, toasts with 撤销, file keys. |

The view only draws `FileActions.menu(view)` (a `Menu.model` array) and sends `triggered(id)` back, so a newer
menu component replaces `qml/FileUi.qml`'s `Menu` and nothing else.

## Contexts

`MenuTarget`: `Empty` (empty space; the folder shown is the subject), `File`, `Folder` (one item), `Multi`
(several). A right click on an unselected row selects it first (DetailList / ThumbnailGrid do this). Groups, in
order, with a separator between groups that have entries: `Open, Create, View, Tools, Archive, Compress, Go,
Properties, Extension, Edit`. As in Arke:

- an item: 打开 · 作为文件夹打开 · 在新标签页中打开 | 新建文件夹 · 新建 ▸ (one folder) | 在终端中打开 (one folder) |
  解压… | 压缩… · 移到新文件夹 | 粘贴 (one folder, something to paste) · 转到链接目标 · 打开方式 ▸ (one file) · 复制路径
  · 属性 · the user's commands | 剪切 · 复制 · 重命名 · 删除 (Arke's icon row; 删除 trashes, 永久删除 is Shift+Delete only)
- the empty space: 新建 ▸ (文件夹 | 新建文本文档 and the Templates folder's files) · 粘贴 · 撤销“…” · 重做“…” | 查看 ▸ ·
  排序方式 ▸ · 刷新 | 复制路径 · 在终端中打开 | 属性

`onEmpty` gives a row another group and order on empty space (复制路径, 在终端中打开, 属性 sit elsewhere there);
`inMenu = false` keeps an action for keys only (全选, 反选, 显示隐藏文件, 永久删除); `inlineChildren` makes the
children rows of the menu itself (the user's commands).

## Icons

An entry's `icon` is a Lucide name (HX-UI `Icons.names`, drawn in the text colour), or an image: an absolute path,
`file:`, `qrc:` or `image://` url, drawn in its own colours. `themeIcon` is a freedesktop icon theme name (what a
`.desktop` file's `Icon=` holds); HX-UI-Qt's `ThemeIcons` renders it, and `icon` is the fallback when the theme
lacks it. 打开方式 uses this for each program, found as Arke's `icons::named` does: `Icon=` as an existing file, else
as `themeIcon` (without a `.png` / `.svg` / `.xpm` extension) over a loose `<name>.png|svg` in `~/.icons`, each data
dir's `icons` or `/usr/share/pixmaps`; with none of them, the 打开方式 glyph (`layout-grid`, `kOpenWithGlyph`), never
another outline icon. 剪切 is `scissors`.

## Adding actions (archives)

Register in C++ once at start-up (after `FileActions` exists, before the first menu), e.g. from the archive
feature's own setup function called in `main.cpp`:

```cpp
#include "FileActions.h"

void addArchiveActions(erabu::FileActions &actions, ArchiveService &archives)
{
    using namespace erabu;
    static const QStringList kArchives = {
        QStringLiteral("application/zip"), QStringLiteral("application/x-7z-compressed"),
        QStringLiteral("application/vnd.rar"), QStringLiteral("application/x-rar"),
        QStringLiteral("application/x-tar"), QStringLiteral("application/x-compressed-tar"), /* ... */};
    actions.registry().add({
        .id = QStringLiteral("archive.extractHere"),          // unique, no "/"
        .text = QObject::tr("解压到这里"),
        .icon = QStringLiteral("package"),                     // Lucide name (HX-UI Icon)
        .group = MenuGroup::Archive,
        .order = 0,
        .targets = kAnyItem,                                   // File | Folder | Multi (Empty: never with mimeTypes)
        .mimeTypes = kArchives,                                // every selected item must match (inheritance and
                                                               // "type/*" understood); leave empty and use `visible`
                                                               // for content sniffing (disguised archives)
        .run = [&archives](const MenuContext &c, const QString &) { archives.extract(c.paths(), c.folder); },
    });
    // a submenu: children() returns entries whose ids are relative; run gets the chosen child's id
    actions.registry().add({
        .id = QStringLiteral("archive.extractTo"), .text = QObject::tr("解压到…"), .group = MenuGroup::Archive, .order = 1,
        .targets = kAnyItem, .mimeTypes = kArchives,
        .children = [](const MenuContext &c) { /* e.g. "<包名>/", "选择文件夹…" */ return QList<MenuEntry>{}; },
        .run = [](const MenuContext &c, const QString &child) { /* ... */ },
    });
}
```

- `label(context)` gives a text for this click (`解压到 “<包名>/”`); unset, `text` is used.
- `where` (`MenuWhere::OnDisk` by default, `InArchive`, `Anywhere`): inside an archive (`MenuContext::inArchive`,
  set through `FileActions::setArchiveView`) the items are not files, so only rows that say `InArchive` show there
  (open, select, sort, hidden files and the archive's own rows).
- The archive rows live in `src/app/ArchiveMenu.cpp` (`addArchiveActions`, called from `main.cpp`): on disk
  打开为文件夹 / 解压到这里 / 解压到 “<包名>/” / 解压到… by MIME type, name, or a cached quick detect for disguised
  archives (`DetectCache`: a file not read yet gets ~25 ms, else the next menu has the rows); inside an archive 预览,
  解压选中的到包旁边 / 解压选中的到…, and on empty space 整个包解压…
- `visible(context)` runs every time the menu opens on the GUI thread: keep it cheap (no full reads; a header
  sniff of a few bytes for one or two items is fine).
- `run` runs on the GUI thread: start your own job there. File jobs of the core (`FileJob`) can be reused;
  `FileActions` shows only its own jobs in the panel today.
- An action without `run` comes back to QML as `viewRequested(id, paths, child)`.
- `trigger("<id>/<child>")` runs only a child that `children(context)` lists for that click; anything else is refused.
- Replacing a built-in: `add()` with the same id replaces it; `remove(id)` hides it.

## Compressing (`src/app/CompressActions.*`, `qml/CompressDialog.qml`, `src/core/archive/ArchiveWriter.*`)

- Rows in `MenuGroup::Compress` (after the extract rows, before 移到新文件夹) for any selection in a writable folder: 压缩为 zip, 压缩为 7z (only when 7zz is
  there), 压缩到… (the dialog: name, format, password, 加密文件名 for 7z, 记入密码本, keep both / overwrite when the
  name is taken). The quick rows name the archive after the selection (one item: its name without extension;
  several: the folder) and keep both when that name is taken (`name (2).zip`).
- Each archive is an `archive::CompressJob` shown as a row of FileActions' task panel through
  `FileActions::addTask / updateTask / finishTask`: 暂停 and 取消 there reach the job; a finished one reloads the
  folder and selects the archive. Other features can put their jobs in the panel the same way.
- The writer: zip (libarchive; AES-256 with a password, UTF-8 name flag, zip64), 7z (7zz child process; the
  password on its stdin, `-mhe=on` for hidden names), tar.zst and tar.gz (libarchive). It writes into a hidden
  `.hx-erabu-part-*` folder beside the output and renames the finished archive into place, so a cancel or an error
  leaves nothing. Command line: `hx-erabu compress <文件...> -o <包> [--format zip|7z|tar.zst|tar.gz]
  [--password-file F|-] [--ask-password] [--encrypt-names] [--level N] [--overwrite|--skip]`; the exit code is
  the archive `Status`.
- An encrypted zip (WinZip AES-256 through libarchive) encrypts file contents only: entry names and symlink
  targets stay in the clear. The dialog says so when zip has a password; 7z with 加密文件名 hides both.

## File operations (`src/core/FileJob.*`, `src/core/Trash.*`)

- Kinds: `Copy`, `Move`, `Trash`, `Delete`, `Rename`, `RenameMany`, `Mkdir`, `Touch`, `Undo`. Each `FileJob` runs on its own
  thread (low priority); `progressed`, `conflictAsked`, `finished` arrive on the GUI thread.
- Copy uses `copy_file_range` (reflinks and server-side copy where the filesystem has them), else read / write;
  permissions and times are kept, symlinks copied as links. A move is `rename(2)` on one drive, else copy then
  delete the source (a partial copy is removed and the source kept).
- Cancel lands between 4 MiB chunks; the file being written is removed.
- Conflicts: `KeepBoth` (`name (2).ext`, double extensions such as `.tar.gz` kept whole), `Overwrite` (the old
  target goes to the trash first, so undo brings it back), `Skip`, `Cancel`, optionally for all. Folders merge;
  only files ask. A copy into its own folder makes `name (2)` without asking.
- Trash: freedesktop.org Trash spec, shared with Dolphin: `$XDG_DATA_HOME/Trash` for the home drive,
  `$topdir/.Trash/$uid` (sticky, admin-made) or `$topdir/.Trash-$uid` elsewhere; the `.trashinfo` is created with
  `O_EXCL` first, then one rename. A drive with no usable trash is reported (`noTrash`) and the UI asks before a
  permanent delete.
- Undo: every job returns its inverse steps (`MoveBack`, `Remove`, `Restore`); `FileActions` keeps the last 50.
  Removing what a job made deletes empty files / folders and trashes anything with content.
- Redo: an undo job returns the inverse of what it undid too (`MoveBack` the other way, `TrashAgain` for a restore,
  `Make` for a removed empty file or folder), so 重做 (Ctrl+Shift+Z / Ctrl+Y) runs it as one more job. Undone jobs
  wait on a redo stack; a new job clears it.

## Batch rename (`src/core/BatchRename.*`, `qml/BatchRenameDialog.qml`)

- 批量重命名… in the menu for several items, or F2 with several selected (F2 on one item still renames in place).
- `RenameRule`: find / replace (plain or regular expression with `\1`, match case), numbering (`{name}` and runs of
  `#`, start and step; the extension is kept) or letter case (lower, upper, title); replace and case leave the
  extension alone unless asked.
- `planRenames(paths, rule)` names every row before anything moves: `Ok`, `Unchanged`, `Invalid` (empty or with
  `/`), `Duplicate` (two items to one name), `Exists` (taken by a file outside the batch). The dialog previews the
  plan and runs only a plan with no bad row.
- The job is `RenameMany` (sources and targets): an item whose name another item of the batch takes steps aside to
  `.hx-erabu-rename-<name>` first, so swaps and shifts (1→2, 2→3) work. An item still on that temporary name at the
  end (skipped at a conflict, failed, or the job cancelled) goes back to its own name, or beside it as `name (2)`
  when another item took it; no temporary name is left behind. One undo puts the whole batch back.

## The user's commands (`src/core/CustomCommands.*`, `qml/CommandsDialog.qml`)

- The commands that apply to the click are rows of the menu right after 属性 (`commands/<n>`), as Arke puts custom
  commands; the toolbar's settings button opens the editor. Hidden, and never run, while the window answers another app's file
  chooser call (`MenuContext::picking`).
- Kept in `$XDG_CONFIG_HOME/hx-erabu/commands.json`, written atomically:
  `{"commands": [{"name": "大小", "command": "kitty --hold du -sh {files}", "targets": ["file", "multi"],
  "mimeTypes": ["image/*"], "icon": "square-terminal"}]}`. `targets` defaults to any item, `mimeTypes` to any
  type; `icon` is a Lucide name, theme icon name or image path.
- Placeholders: `{file}` (the first item, or the folder on empty space), `{files}` (every item, one argument each
  when it stands alone), `{dir}` (the folder shown). The line is split like a shell would (quotes, backslashes) and
  started with `QProcess::startDetached` in the folder shown, never through a shell: write
  `sh -c '...' sh {files}` for pipes and globs. A broken line (open quote, empty) shows an error toast.

## Clipboard and open with

- `src/core/FileClipboard.*`: writes `text/uri-list`, `application/x-kde-cutselection` (`1` cut / `0` copy),
  `x-special/gnome-copied-files` and plain paths; reads Dolphin's and Nautilus's. A pasted cut clears the clipboard.
- 打开方式 is a single file's submenu (Arke `explorer/menu/build.rs`, `open_with.rs`): every program for its type,
  then a separator and 选择其他应用. Folders and several items have none.
- `src/core/MimeApps.*`: Arke's `apps::all_for` (`crates/platform/src/linux/apps.rs`): for the type and what it is a
  kind of (text types include `text/plain`; `application/octet-stream` never counts), every `mimeapps.list`'s
  `[Default Applications]`, then their `[Added Associations]`, then `mimeinfo.cache` (desktop-specific lists first,
  config then data dirs), never a removed one; entries with `NoDisplay=true` or hidden from `$XDG_CURRENT_DESKTOP` by
  `OnlyShowIn` / `NotShowIn` are left out unless a `mimeapps.list` names them the default. Not in Arke (which reads only `mimeinfo.cache`, apps.rs:133-137,
  and drops entries without `Name=`, apps.rs:352): a data dir without a `mimeinfo.cache` counts its own desktop
  files' `MimeType=`, so programs in a never-indexed `~/.local/share/applications` still show (#42); an entry without
  `Name=` shows its id. `commandLines()` expands `%f %F %u %U %i %c %k`.
  选择其他应用 asks the OpenURI portal with `ask=true` (KDE's own chooser, as Arke's `open_with_chooser.rs`).
- Parity with Arke, line by line: the table in issue #42.
- Terminal: kdeglobals `[General] TerminalService` / `TerminalApplication`, else konsole and common terminals.
