#include "MenuEntries.h"

#include "StandardMenu.h"

#include <QHash>

namespace erabu {

namespace {

// menu_entries.rs:220-401, in that order. Icons: Lucide names nearest to Arke's assets::Icon (Open folder-open,
// TabOpen plus, Paste clipboard-paste, External external-link, ViewList list, Split panel-right, Zip package,
// Shelf inbox, CopyPath clipboard, Explorer (reveal) map-pin, OpenWith app-window, Info info, Menu ellipsis, Cut scissors, Rename pencil, Trash
// trash-2). Labels: zh-CN of the locale keys (menus.yml, workspace.yml, settings.yml, tags.yml); the file manager
// rows take Linux's words (menu_entries.rs:25-29)
QList<EntryDef> makeEntries()
{
    const auto e = [](const char *key, const char *icon, QStringList labels, bool rowOnly = false, bool core = false) {
        return EntryDef{key, icon, std::move(labels), rowOnly, core};
    };
    return {
        e("open", "folder-open", {QStringLiteral("打开")}, false, true),
        e("open_as_folder", "folder", {QStringLiteral("作为文件夹打开")}),
        e("new_tab", "plus", {QStringLiteral("在新标签页中打开")}),
        e("new_folder", "folder-plus", {QStringLiteral("新建文件夹")}),
        e("new", "plus", {QStringLiteral("新建")}, true, true),
        e("paste", "clipboard-paste", {QStringLiteral("粘贴")}),
        e("paste_shortcut", "external-link", {QStringLiteral("粘贴快捷方式")}),
        e("undo", "undo-2", {QStringLiteral("撤销")}),
        e("view", "list", {QStringLiteral("查看"), QStringLiteral("排序方式"), QStringLiteral("刷新")}, true),
        e("search_folder", "search", {QStringLiteral("在此文件夹中搜索")}),
        e("pin", "pin", {QStringLiteral("添加到收藏夹"), QStringLiteral("从收藏夹中移除")}),
        e("move_place", "list", {QStringLiteral("移到下面的列表"), QStringLiteral("移到磁贴")}, true),
        e("move_group", "folder", {QStringLiteral("移到分组")}, true),
        e("rename_place", "pencil", {QStringLiteral("重命名"), QStringLiteral("更改图标…")}, true),
        e("hide_place", "eye-off", {QStringLiteral("从侧边栏隐藏")}, true),
        e("disconnect", "power", {QStringLiteral("断开网络驱动器")}, true),
        e("eject", "arrow-up", {QStringLiteral("弹出")}, true),
        e("format", "hard-drive", {QStringLiteral("格式化…")}, true),
        e("cleanup", "trash-2", {QStringLiteral("磁盘清理")}, true),
        e("search_network", "search", {QStringLiteral("加入整台电脑搜索"), QStringLiteral("从整台电脑搜索中排除")}),
        e("forget", "x", {QStringLiteral("从列表中移除")}, true),
        e("secure", "globe", {QStringLiteral("改回只用加密连接")}, true),
        e("terminal", "terminal", {QStringLiteral("在终端中打开")}),
        e("extract", "package", {QStringLiteral("解压到当前文件夹")}, true),
        e("archive", "package", {QStringLiteral("压缩为“%1”")}),
        e("set_background", "image", {QStringLiteral("设为 Arke 背景")}),
        e("import_settings", "settings", {QStringLiteral("导入 Arke 设置")}),
        e("move_new_folder", "folder-plus", {QStringLiteral("移到新文件夹")}),
        e("panes", "copy", {QStringLiteral("复制到另一个窗格"), QStringLiteral("移到另一个窗格")}, true),
        e("new_window", "external-link", {QStringLiteral("在新窗口中打开")}),
        e("open_split", "panel-right", {QStringLiteral("在拆分窗格中打开")}),
        e("paste_into", "clipboard-paste", {QStringLiteral("粘贴到文件夹")}),
        e("target", "folder", {QStringLiteral("转到链接目标"), QStringLiteral("打开文件所在的位置")}, true),
        e("open_with", "app-window", {QStringLiteral("打开方式")}, true),
        e("tags", "tag", {QStringLiteral("标签")}, true),
        e("shelf", "inbox", {QStringLiteral("添加到暂存架")}),
        e("cloud", "cloud", {QStringLiteral("始终保留在此设备上"), QStringLiteral("释放空间")}, true),
        e("copy_path", "clipboard", {QStringLiteral("复制路径")}),
        e("relative_path", "clipboard", {QStringLiteral("复制相对路径")}),
        e("reveal", "map-pin", {QStringLiteral("在文件管理器中显示")}),
        e("properties", "info", {QStringLiteral("属性")}),
        e("more_options", "ellipsis", {QStringLiteral("更多选项")}, true),
        e("remove_recent", "x", {QStringLiteral("从最近使用的文件中删除")}, true),
        e("cut", "scissors", {QStringLiteral("剪切")}, false, true),
        e("copy", "copy", {QStringLiteral("复制")}, false, true),
        e("rename", "pencil", {QStringLiteral("重命名")}, false, true),
        e("delete", "trash-2", {QStringLiteral("删除")}, false, true),
    };
}

// the commands of the entries and the others (menu_entries.rs:222-434). Keys: commands.rs (open_in_new_tab
// ctrl-enter, paste ctrl-v, undo ctrl-z, redo ctrl-y, refresh f5, copy_to_peer alt-c, move_to_peer alt-m,
// add_to_shelf ctrl-shift-a, properties alt-enter, delete delete, new_folder ctrl-shift-n); only rows marked
// `keyed` show theirs, and 打开 its Enter (build.rs:819). Cut / Copy / Rename / Delete are icon row buttons, which
// show none.
QList<CommandDef> makeCommands()
{
    QList<CommandDef> out;
    const auto def = [&out](const char *id, const char *entry, const char *access, QString label = {}, QString shortcut = {},
                            QString glyph = {}) -> CommandDef & {
        const EntryDef *e = entryDef(QString::fromLatin1(entry));
        CommandDef c;
        c.id = QString::fromLatin1(id);
        c.entry = QString::fromLatin1(entry);
        c.access = QString::fromLatin1(access);
        c.label = label.isEmpty() && e ? e->labels.constFirst() : label;
        // "-": no icon though its entry has one (menu_entries.rs no_glyph)
        c.glyph = glyph == QLatin1String("-") ? QString() : glyph.isEmpty() && e ? QString::fromLatin1(e->icon) : glyph;
        c.shortcut = shortcut;
        out.append(c);
        return out.last();
    };
    using namespace action;
    def(Open, "open", "open", {}, QStringLiteral("Enter"));
    def(OpenAsFolder, "open_as_folder", "");
    def(OpenNewTab, "new_tab", "open_tab", {}, QStringLiteral("Ctrl+Enter"));
    def(NewFolderIn, "new_folder", "new_folder").putsIn = true;
    def(Paste, "paste", "paste", {}, QStringLiteral("Ctrl+V")).putsIn = true;
    def(PasteShortcut, "paste_shortcut", "paste_shortcut").local = true;
    def(Undo, "undo", "undo", {}, QStringLiteral("Ctrl+Z"));
    def(Redo, "undo", "redo_op", QStringLiteral("重做"), QStringLiteral("Ctrl+Y"), QStringLiteral("redo-2"));
    def(View, "view", "view", QStringLiteral("查看"));
    def(SortBy, "view", "sort_by", QStringLiteral("排序方式"));
    def(Refresh, "view", "refresh", QStringLiteral("刷新"), QStringLiteral("F5"), QStringLiteral("refresh-cw"));
    def(SearchInFolder, "search_folder", "search_folder");
    def(TogglePin, "pin", "fav_add");
    def(TogglePinFile, "pin", "fav_file_add");
    def(Terminal, "terminal", "terminal").local = true;
    def(ExtractTo, "extract", "extract_to", QStringLiteral("解压到“%1\\”"), {}, QStringLiteral("-")).local = true;
    def(ExtractHere, "extract", "extract_here", QStringLiteral("解压到当前文件夹"), {}, QStringLiteral("-")).local = true;
    def(Compress, "archive", "compress").local = true;
    def(MoveToNewFolder, "move_new_folder", "move_new").putsIn = true;
    out.last().takesAway = true;
    def(CopyToPeer, "panes", "", QStringLiteral("复制到另一个窗格"), QStringLiteral("Alt+C"));
    def(MoveToPeer, "panes", "", QStringLiteral("移到另一个窗格"), QStringLiteral("Alt+M"), QStringLiteral("scissors")).takesAway = true;
    def(ExtractToPeer, "panes", "", QStringLiteral("解压到另一个窗格"), {}, QStringLiteral("package")).local = true;
    def(CompressToPeer, "panes", "", QStringLiteral("压缩到另一个窗格"), {}, QStringLiteral("package")).local = true;
    def(OpenNewWindow, "new_window", "new_window").local = true;
    def(OpenInSplit, "open_split", "open_split");
    def(PasteInto, "paste_into", "", QStringLiteral("粘贴")).putsIn = true;
    def(GoToLinkTarget, "target", "link");
    def(OpenFileLocation, "target", "file_location", QStringLiteral("打开文件所在的位置")).local = true;
    def(OpenWith, "open_with", "").local = true;
    def(OpenFileLocationNewTab, "target", "", QStringLiteral("在新标签页中打开文件所在的位置"), {}, QStringLiteral("plus"));
    def(AddToShelf, "shelf", "shelf", {}, QStringLiteral("Ctrl+Shift+A"));
    def(CopyPath, "copy_path", "copy_path");
    def(CopyRelativePath, "relative_path", "copy_rel");
    def(Reveal, "reveal", "reveal").local = true;
    def(Properties, "properties", "props", {}, QStringLiteral("Alt+Enter")).local = true;
    def(MoreOptions, "more_options", "more");
    def(Cut, "cut", "cut").takesAway = true;
    def(Copy, "copy", "copy");
    def(Rename, "rename", "rename");
    def(Trash, "delete", "delete").takesAway = true;
    // others (menu_entries.rs:404-434): rows of no entry of their own
    def(Delete, "", "", QStringLiteral("永久删除"), QStringLiteral("Shift+Delete"), QStringLiteral("trash-2")).takesAway = true;
    def(New, "new", "new", QStringLiteral("新建"));
    def(Commands, "", "", {}, {}, QStringLiteral("zap"));
    return out;
}

// menus.yml access.*, zh-CN
const QHash<QString, QChar> &accessLetters()
{
    static const QHash<QString, QChar> letters = [] {
        QHash<QString, QChar> h;
        const char *pairs[][2] = {
            {"asc", "A"}, {"change_icon", "G"}, {"choose_app", "H"}, {"choose_other", "C"}, {"cleanup", "C"},
            {"clear_history", "H"}, {"compress", "P"}, {"copy", "C"}, {"copy_address", "A"}, {"copy_as_path", "C"},
            {"copy_item", "C"}, {"copy_path", "A"}, {"copy_rel", "V"}, {"cut", "T"}, {"delete", "D"}, {"desc", "D"},
            {"disconnect", "D"}, {"drop_cancel", "A"}, {"drop_copy", "C"}, {"drop_delete", "D"}, {"drop_move", "M"},
            {"drop_recycle", "R"}, {"drop_shortcut", "S"}, {"edit_address", "E"}, {"eject", "E"}, {"empty_bin", "E"},
            {"extract_each", "T"}, {"extract_here", "E"}, {"extract_to", "T"}, {"fav_add", "Q"}, {"fav_file_add", "Q"},
            {"fav_file_remove", "Q"}, {"fav_remove", "Q"}, {"file_location", "E"}, {"forget", "H"}, {"format", "O"},
            {"free", "U"}, {"hide_place", "H"}, {"import", "S"}, {"keep", "K"}, {"link", "G"}, {"more", "I"},
            {"move_group", "U"}, {"move_list", "L"}, {"move_new", "F"}, {"move_tiles", "V"}, {"new", "W"},
            {"new_file_in", "N"}, {"new_folder", "N"}, {"new_folder_in", "F"}, {"new_shortcut", "S"},
            {"new_sub_folder", "F"}, {"new_text", "T"}, {"new_window", "E"}, {"open", "O"}, {"open_explorer", "X"},
            {"open_explorer_linux", "X"}, {"open_from", "O"}, {"open_split", "S"}, {"open_tab", "B"}, {"paste", "P"},
            {"paste_shortcut", "S"}, {"props", "R"}, {"purge", "D"}, {"recycle_cut", "T"}, {"redo_op", "D"},
            {"refresh", "E"}, {"rename", "M"}, {"reset_cols", "R"}, {"restore", "E"}, {"restore_all", "R"},
            {"reveal", "X"}, {"reveal_linux", "X"}, {"search_folder", "S"}, {"search_net", "P"}, {"secure", "S"},
            {"select_all", "A"}, {"set_bg", "S"}, {"shelf", "L"}, {"sort_by", "O"}, {"tags", "J"}, {"terminal", "T"},
            {"undo", "U"}, {"undo_op", "U"}, {"view", "V"}, {"view_columns", "C"}, {"view_details", "D"},
            {"view_icons", "I"}, {"view_list", "L"}, {"view_photos", "P"},
        };
        for (const auto &p : pairs)
            h.insert(QString::fromLatin1(p[0]), QLatin1Char(p[1][0]));
        return h;
    }();
    return letters;
}

} // namespace

const QList<EntryDef> &entryDefs()
{
    static const QList<EntryDef> defs = makeEntries();
    return defs;
}

const EntryDef *entryDef(const QString &key)
{
    for (const EntryDef &d : entryDefs()) {
        if (key == QLatin1String(d.key))
            return &d;
    }
    return nullptr;
}

bool isCoreEntry(const QString &key)
{
    const EntryDef *d = entryDef(key);
    return d && d->core;
}

const QList<CommandDef> &commandDefs()
{
    static const QList<CommandDef> defs = makeCommands();
    return defs;
}

const CommandDef *commandDef(const QString &id)
{
    for (const CommandDef &d : commandDefs()) {
        if (d.id == id)
            return &d;
    }
    return nullptr;
}

QChar accessLetter(const QString &name)
{
    // the rows naming the file manager take their Linux letters (access.rs:57-63)
    const bool linux = name == QLatin1String("reveal") || name == QLatin1String("open_explorer");
    return accessLetters().value(linux ? name + QStringLiteral("_linux") : name);
}

} // namespace erabu
