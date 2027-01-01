#include "StandardMenu.h"

#include <QCoreApplication>

#include <algorithm>

// the table below names only the fields each action sets (C++20 designated initializers)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

namespace erabu {

namespace {

constexpr MenuTargets T(MenuTarget t)
{
    return MenuTargets(t);
}

QString tr(const char *text)
{
    return QCoreApplication::translate("StandardMenu", text);
}

bool allFolders(const MenuContext &c)
{
    return !c.items.isEmpty() && std::all_of(c.items.begin(), c.items.end(), [](const MenuItemInfo &i) { return i.isDir; });
}

MenuEntry child(const QString &id, const QString &text, const QString &icon = {}, const QString &shortcut = {})
{
    MenuEntry e;
    e.id = id;
    e.text = text;
    e.icon = icon;
    e.shortcut = shortcut;
    return e;
}

} // namespace

void addStandardActions(MenuRegistry &r, const StandardMenuHooks &hooks)
{
    const auto run = hooks.run;
    auto add = [&](MenuAction a) {
        const QString id = a.id;
        a.run = [run, id](const MenuContext &c, const QString &child) {
            if (run)
                run(id, c, child);
        };
        r.add(std::move(a));
    };
    const auto writableItems = [](const MenuContext &c) { return c.folderWritable && c.allWritable(); };
    const auto writableFolder = [](const MenuContext &c) { return c.folderWritable; };

    // open
    add({.id = QString::fromLatin1(action::Open), .text = tr("打开"), .icon = QStringLiteral("external-link"),
         .shortcut = QStringLiteral("Enter"), .group = MenuGroup::Open, .order = 0, .targets = kAnyItem, .where = MenuWhere::Anywhere});
    add({.id = QString::fromLatin1(action::OpenNewTab), .text = tr("在新标签页打开"), .icon = QStringLiteral("plus"),
         .group = MenuGroup::Open, .order = 1, .targets = T(MenuTarget::Folder) | T(MenuTarget::Multi),
         .visible = [](const MenuContext &c) { return c.hasTabs && allFolders(c); }});
    {
        // a single file's, as in Arke (explorer/menu/build.rs:1027-1037, open_with.rs:41-73): its programs, then
        // 选择其他应用 (the desktop's chooser)
        MenuAction a{.id = QString::fromLatin1(action::OpenWith), .text = tr("打开方式"), .icon = QString::fromLatin1(kOpenWithGlyph),
                     .group = MenuGroup::OpenWith, .order = 0, .targets = T(MenuTarget::File)};
        const auto apps = hooks.openWith;
        a.children = [apps](const MenuContext &c) {
            QList<MenuEntry> out = apps ? apps(c) : QList<MenuEntry>{};
            if (!out.isEmpty()) {
                MenuEntry sep;
                sep.separator = true;
                out.append(sep);
            }
            out.append(child(QString::fromLatin1(action::OpenWithOther), tr("选择其他应用")));
            return out;
        };
        add(std::move(a));
    }

    // clipboard
    add({.id = QString::fromLatin1(action::Cut), .text = tr("剪切"), .icon = QStringLiteral("scissors"),
         .shortcut = QStringLiteral("Ctrl+X"), .group = MenuGroup::Clipboard, .order = 0, .targets = kAnyItem,
         .enabled = writableItems, .where = MenuWhere::OnDisk | MenuWhere::InZip});
    add({.id = QString::fromLatin1(action::Copy), .text = tr("复制"), .icon = QStringLiteral("copy"),
         .shortcut = QStringLiteral("Ctrl+C"), .group = MenuGroup::Clipboard, .order = 1, .targets = kAnyItem,
         .where = MenuWhere::Anywhere}); // out of an archive: taken out where it is pasted
    add({.id = QString::fromLatin1(action::Paste), .text = tr("粘贴"), .icon = QStringLiteral("clipboard"),
         .shortcut = QStringLiteral("Ctrl+V"), .group = MenuGroup::Clipboard, .order = 2, .targets = T(MenuTarget::Empty),
         .enabled = [](const MenuContext &c) { return c.clipboardHasFiles && c.folderWritable; }, .where = MenuWhere::OnDisk | MenuWhere::InZip});
    add({.id = QString::fromLatin1(action::PasteInto), .text = tr("粘贴到此文件夹"), .icon = QStringLiteral("clipboard"),
         .group = MenuGroup::Clipboard, .order = 2, .targets = T(MenuTarget::Folder),
         .enabled = [](const MenuContext &c) { return c.clipboardHasFiles && c.allWritable(); }, .where = MenuWhere::OnDisk | MenuWhere::InZip});
    add({.id = QString::fromLatin1(action::CopyPath), .text = tr("复制路径"), .icon = QStringLiteral("link"),
         .shortcut = QStringLiteral("Ctrl+Shift+C"), .group = MenuGroup::Clipboard, .order = 3, .targets = kAnyTarget,
         .visible = [](const MenuContext &c) { return !c.items.isEmpty() || !c.folder.startsWith(QLatin1String("recent:")); },
         .where = MenuWhere::Anywhere}); // inside an archive too: the path through it

    // edit
    add({.id = QString::fromLatin1(action::Rename), .text = tr("重命名"), .icon = QStringLiteral("pencil"),
         .shortcut = QStringLiteral("F2"), .group = MenuGroup::Edit, .order = 0,
         .targets = T(MenuTarget::File) | T(MenuTarget::Folder), .enabled = writableItems, .where = MenuWhere::OnDisk | MenuWhere::InZip});
    add({.id = QString::fromLatin1(action::RenameMany), .text = tr("批量重命名…"), .icon = QStringLiteral("text-cursor-input"),
         .shortcut = QStringLiteral("F2"), .group = MenuGroup::Edit, .order = 0, .targets = T(MenuTarget::Multi),
         .enabled = writableItems});
    add({.id = QString::fromLatin1(action::Trash), .text = tr("移到回收站"), .icon = QStringLiteral("trash"),
         .shortcut = QStringLiteral("Delete"), .group = MenuGroup::Edit, .order = 1, .targets = kAnyItem,
         .enabled = writableItems});
    // a zip has no trash: there the key deletes for good, asking first (Arke ops.rs delete_paths)
    add({.id = QString::fromLatin1(action::Delete), .text = tr("永久删除"), .icon = QStringLiteral("circle-x"),
         .shortcut = QStringLiteral("Shift+Delete"), .group = MenuGroup::Edit, .order = 2, .targets = kAnyItem,
         .danger = true, .enabled = writableItems, .where = MenuWhere::OnDisk | MenuWhere::InZip});

    // create
    {
        MenuAction a{.id = QString::fromLatin1(action::New), .text = tr("新建"), .icon = QStringLiteral("folder-plus"),
                     .group = MenuGroup::Create, .order = 0, .targets = T(MenuTarget::Empty),
                     .visible = [](const MenuContext &c) { return !c.folder.startsWith(QLatin1String("recent:")); },
                     .enabled = writableFolder, .where = MenuWhere::OnDisk | MenuWhere::InZip};
        a.children = [](const MenuContext &c) {
            QList<MenuEntry> out{child(QStringLiteral("folder"), tr("文件夹…"), QStringLiteral("folder"), QStringLiteral("Ctrl+Shift+N")),
                                 child(QStringLiteral("file"), tr("空白文件…"), QStringLiteral("file-text"))};
            for (MenuEntry &e : out)
                e.enabled = c.folderWritable;
            return out;
        };
        add(std::move(a));
    }

    // tools
    add({.id = QString::fromLatin1(action::Terminal), .text = tr("在终端打开"), .icon = QStringLiteral("terminal"),
         .group = MenuGroup::Tools, .order = 0, // no key, as Arke's open_terminal (commands.rs:238-243)
         .targets = T(MenuTarget::Empty) | T(MenuTarget::Folder),
         .visible = [](const MenuContext &c) { return !c.items.isEmpty() || !c.folder.startsWith(QLatin1String("recent:")); }});

    if (const auto commands = hooks.commands) {
        MenuAction a{.id = QString::fromLatin1(action::Commands), .text = tr("自定义命令"), .icon = QStringLiteral("command"),
                     .group = MenuGroup::Tools, .order = 1, .targets = kAnyTarget,
                     // not while answering another app's file chooser: that window picks, it does not run programs
                     .visible = [](const MenuContext &c) {
                         return !c.picking && (!c.items.isEmpty() || !c.folder.startsWith(QLatin1String("recent:")));
                     }};
        a.children = [commands](const MenuContext &c) {
            QList<MenuEntry> out = commands(c);
            if (!out.isEmpty()) {
                MenuEntry sep;
                sep.separator = true;
                out.append(sep);
            }
            out.append(child(QString::fromLatin1(action::CommandsEdit), out.isEmpty() ? tr("添加命令…") : tr("编辑命令…"),
                             QStringLiteral("settings")));
            return out;
        };
        add(std::move(a));
    }

    // selection
    add({.id = QString::fromLatin1(action::SelectAll), .text = tr("全选"), .icon = QStringLiteral("list"),
         .shortcut = QStringLiteral("Ctrl+A"), .group = MenuGroup::Select, .order = 0,
         .targets = T(MenuTarget::Empty) | T(MenuTarget::Multi), .enabled = [](const MenuContext &c) { return c.rowCount > 0; },
         .where = MenuWhere::Anywhere});
    add({.id = QString::fromLatin1(action::InvertSelection), .text = tr("反选"), .icon = QStringLiteral("arrow-up-down"),
         .group = MenuGroup::Select, .order = 1, // no key, as Arke's invert_selection (commands.rs:606-611)
         .targets = T(MenuTarget::Empty) | T(MenuTarget::Multi), .enabled = [](const MenuContext &c) { return c.rowCount > 0; },
         .where = MenuWhere::Anywhere});

    // view
    {
        MenuAction a{.id = QString::fromLatin1(action::SortBy), .text = tr("排序方式"), .icon = QStringLiteral("arrow-down-wide-narrow"),
                     .group = MenuGroup::View, .order = 0, .targets = T(MenuTarget::Empty), .where = MenuWhere::Anywhere};
        a.children = [](const MenuContext &c) {
            QList<MenuEntry> out;
            for (auto [key, text] : {std::pair{"name", "名称"}, std::pair{"size", "大小"}, std::pair{"modified", "修改时间"}}) {
                MenuEntry e = child(QString::fromLatin1(key), tr(text));
                e.checkable = true;
                e.checked = c.sortKey == QLatin1String(key);
                out.append(e);
            }
            MenuEntry sep;
            sep.separator = true;
            out.append(sep);
            MenuEntry up = child(QStringLiteral("ascending"), tr("升序"));
            up.checkable = true;
            up.checked = c.ascending;
            MenuEntry down = child(QStringLiteral("descending"), tr("降序"));
            down.checkable = true;
            down.checked = !c.ascending;
            out << up << down;
            return out;
        };
        add(std::move(a));
    }
    add({.id = QString::fromLatin1(action::ShowHidden), .text = tr("显示隐藏文件"), .icon = {},
         .shortcut = QStringLiteral("Ctrl+H"), .group = MenuGroup::View, .order = 1, .targets = T(MenuTarget::Empty),
         .checked = [](const MenuContext &c) { return c.showHidden; }, .where = MenuWhere::Anywhere});

    add({.id = QString::fromLatin1(action::Properties), .text = tr("属性"), .icon = QStringLiteral("info"),
         .shortcut = QStringLiteral("Alt+Enter"), .group = MenuGroup::Properties, .order = 0, .targets = kAnyTarget,
         .visible = [](const MenuContext &c) { return !c.items.isEmpty() || !c.folder.startsWith(QLatin1String("recent:")); },
         .where = MenuWhere::Anywhere}); // in an archive: what it says of the items (ArchiveBrowser::properties)
}

} // namespace erabu
