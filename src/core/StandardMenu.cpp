#include "StandardMenu.h"

#include "MenuEntries.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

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

bool notRecent(const MenuContext &c)
{
    return !c.folder.startsWith(QLatin1String("recent:"));
}

bool oneLink(const MenuContext &c)
{
    return c.items.size() == 1 && QFileInfo(c.items.constFirst().path).isSymLink();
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

QStringList templateFiles(const QString &home, const QString &configDir)
{
    QString dir = home + QStringLiteral("/Templates");
    QFile f(configDir + QStringLiteral("/user-dirs.dirs"));
    if (f.open(QIODevice::ReadOnly)) {
        // the last XDG_TEMPLATES_DIR="$HOME/..." or ="/abs" line; anything else is ignored, as by xdg-user-dir
        for (const QByteArray &raw : f.readAll().split('\n')) {
            const QString line = QString::fromUtf8(raw).trimmed();
            if (!line.startsWith(QLatin1String("XDG_TEMPLATES_DIR")))
                continue;
            QString v = line.mid(17).trimmed();
            if (!v.startsWith(QLatin1Char('=')))
                continue;
            v = v.mid(1).trimmed();
            if (v.size() < 2 || !v.startsWith(QLatin1Char('"')) || !v.endsWith(QLatin1Char('"')))
                continue;
            v = v.mid(1, v.size() - 2).replace(QLatin1String("\\\""), QLatin1String("\"")).replace(QLatin1String("\\\\"), QLatin1String("\\"));
            if (v.startsWith(QLatin1String("$HOME"))) {
                QString rest = v.mid(5);
                while (rest.startsWith(QLatin1Char('/')))
                    rest.remove(0, 1);
                dir = rest.isEmpty() ? home : home + QLatin1Char('/') + rest;
            } else if (v.startsWith(QLatin1Char('/'))) {
                dir = v;
            }
        }
    }
    if (QDir(dir) == QDir(home))
        return {};
    QStringList out;
    const QFileInfoList files = QDir(dir).entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : files) {
        if (!fi.fileName().startsWith(QLatin1Char('.')))
            out.append(fi.absoluteFilePath());
    }
    return out;
}

void addStandardActions(MenuRegistry &r, const StandardMenuHooks &hooks)
{
    const auto run = hooks.run;
    // a row of the table: text, icon and the key its row shows come from MenuEntries (Arke menu_entries.rs), the rest
    // is where it shows and when
    auto add = [&](MenuAction a) {
        const QString id = a.id;
        if (const CommandDef *def = commandDef(id)) {
            if (a.text.isEmpty())
                a.text = def->label;
            if (a.icon.isEmpty())
                a.icon = def->glyph;
            if (a.shortcut.isEmpty())
                a.shortcut = def->shortcut;
        }
        a.run = [run, id](const MenuContext &c, const QString &child) {
            if (run)
                run(id, c, child);
        };
        r.add(std::move(a));
    };
    const auto id = [](const char *s) { return QString::fromLatin1(s); };
    const auto writableItems = [](const MenuContext &c) { return c.folderWritable && c.allWritable(); };
    const auto writableFolder = [](const MenuContext &c) { return c.folderWritable; };
    // the folder right-clicked takes new items (its own permission, not its parent's)
    const auto intoFolder = [](const MenuContext &c) { return !c.items.isEmpty() && QFileInfo(c.items.constFirst().path).isWritable(); };
    const auto subMenu = [](const QList<MenuEntry> &rows, bool enabled) {
        QList<MenuEntry> out = rows;
        for (MenuEntry &e : out)
            e.enabled = enabled;
        return out;
    };
    const auto separator = [] {
        MenuEntry sep;
        sep.separator = true;
        return sep;
    };
    const auto checkChild = [](const QString &cid, const QString &text, bool on, QChar access = {}, const QString &key = {}) {
        MenuEntry e = child(cid, text, {}, key);
        e.checkable = true;
        e.checked = on;
        e.access = access;
        return e;
    };
    const auto single = [](const MenuContext &c) { return c.items.size() == 1; };
    const auto oneFolder = [](const MenuContext &c) { return c.items.size() == 1 && c.items.constFirst().isDir; };
    const auto oneFile = [](const MenuContext &c) { return c.items.size() == 1 && !c.items.constFirst().isDir; };
    // 新建 in the folder right-clicked (build.rs:814-816; no server's bare share list here)
    const auto newIn = [oneFolder](const MenuContext &c) { return oneFolder(c) && notRecent(c); };

    // ================= an item's menu, top to bottom (build.rs:812-1088) =================

    // 打开 (Enter) | 作为文件夹打开 (the archive feature, Open 1) | 在新标签页中打开 (folders; tabs only) (build.rs:819-838)
    add({.id = id(action::Open), .group = MenuGroup::Open, .order = 0, .targets = kAnyItem, .where = MenuWhere::Anywhere});
    add({.id = id(action::OpenNewTab), .group = MenuGroup::Open, .order = 2, .targets = T(MenuTarget::Folder) | T(MenuTarget::Multi),
         .visible = [](const MenuContext &c) { return c.hasTabs && allFolders(c); }});

    // one folder: 新建文件夹 | 新建 ▸ 新建文件… 新建文件夹… | 在此文件夹中搜索 (build.rs:839-866)
    add({.id = id(action::NewFolderIn), .group = MenuGroup::New, .order = 0, .targets = T(MenuTarget::Folder), .visible = newIn,
         .enabled = intoFolder});
    {
        MenuAction a{.id = id(action::NewIn), .text = tr("新建"), .icon = QStringLiteral("plus"), .group = MenuGroup::New, .order = 1,
                     .targets = T(MenuTarget::Folder), .visible = newIn, .enabled = intoFolder, .entry = QStringLiteral("new"),
                     .access = QStringLiteral("new")};
        a.children = [subMenu, intoFolder](const MenuContext &c) {
            MenuEntry file = child(QStringLiteral("file"), tr("新建文件…"));
            file.access = accessLetter(QStringLiteral("new_file_in"));
            MenuEntry folder = child(QStringLiteral("folder"), tr("新建文件夹…"));
            folder.access = accessLetter(QStringLiteral("new_folder_in"));
            return subMenu({file, folder}, intoFolder(c));
        };
        add(std::move(a));
    }
    add({.id = id(action::SearchInFolder), .group = MenuGroup::New, .order = 2, .targets = T(MenuTarget::Folder),
         .visible = [](const MenuContext &c) { return c.canSearch && notRecent(c); }});

    // one folder: 添加到收藏夹 / 从收藏夹中移除 | 在终端中打开 (build.rs:867-888)
    add({.id = id(action::TogglePin), .group = MenuGroup::Place, .order = 0, .targets = T(MenuTarget::Folder) | T(MenuTarget::Empty),
         .visible = [](const MenuContext &c) { return c.canPin && (!c.items.isEmpty() || notRecent(c)); },
         .label = [](const MenuContext &c) { return c.pinned ? tr("从收藏夹中移除") : tr("添加到收藏夹"); },
         .onEmpty = std::pair{MenuGroup::EmptyPlace, 0},
         .access = QStringLiteral("fav_add")});
    add({.id = id(action::Terminal), .group = MenuGroup::Place, .order = 10, .targets = T(MenuTarget::Empty) | T(MenuTarget::Folder),
         .visible = [](const MenuContext &c) { return !c.items.isEmpty() || notRecent(c); },
         .onEmpty = std::pair{MenuGroup::EmptyGo, 2}});

    // (Archive: the archive feature's extract rows, build.rs:889-918) (set_background, import_settings: Arke's own
    // background and settings, not here)

    // 压缩为“x.zip” (the archive feature, Compress 0-52) | 移到新文件夹 (build.rs:935-951); not in search results
    add({.id = id(action::MoveToNewFolder), .group = MenuGroup::Compress, .order = 60, .targets = kAnyItem,
         .visible = [](const MenuContext &c) { return notRecent(c) && !c.searchMode; }, .enabled = writableItems});

    // split view: 复制到另一个窗格 (Alt+C) 移到另一个窗格 (Alt+M) (build.rs:952-957); 解压到 / 压缩到另一个窗格 are the
    // archive feature's (Peer 10, 11)
    add({.id = id(action::CopyToPeer), .group = MenuGroup::Peer, .order = 0, .targets = kAnyItem,
         .visible = [](const MenuContext &c) { return !c.peerFolder.isEmpty(); }});
    add({.id = id(action::MoveToPeer), .group = MenuGroup::Peer, .order = 1, .targets = kAnyItem,
         .visible = [](const MenuContext &c) { return !c.peerFolder.isEmpty(); }, .enabled = writableItems});

    // 在新窗口中打开 (folders) | 在拆分窗格中打开 (one folder) | 粘贴 (into the folder, while there is something) |
    // 转到链接目标 | 打开文件所在的位置 (search results) | 打开方式 ▸ (one file) | 添加到收藏夹 (one file) | 复制路径 |
    // 在文件管理器中显示 | 属性 (build.rs:975-1066)
    add({.id = id(action::OpenNewWindow), .group = MenuGroup::Go, .order = 0, .targets = T(MenuTarget::Folder) | T(MenuTarget::Multi),
         .visible = [](const MenuContext &c) { return c.canNewWindow && allFolders(c); }});
    add({.id = id(action::OpenInSplit), .group = MenuGroup::Go, .order = 1, .targets = T(MenuTarget::Folder),
         .visible = [](const MenuContext &c) { return c.canSplit; }});
    add({.id = id(action::PasteInto), .group = MenuGroup::Go, .order = 2, .targets = T(MenuTarget::Folder),
         .visible = [newIn](const MenuContext &c) { return newIn(c) && (c.clipboardHasFiles || c.clipboardHasData); },
         .enabled = intoFolder, .where = MenuWhere::OnDisk | MenuWhere::InZip});
    add({.id = id(action::GoToLinkTarget), .group = MenuGroup::Go, .order = 3, .targets = T(MenuTarget::File) | T(MenuTarget::Folder),
         .visible = oneLink});
    add({.id = id(action::OpenFileLocation), .group = MenuGroup::Go, .order = 4, .targets = T(MenuTarget::File) | T(MenuTarget::Folder),
         .visible = [](const MenuContext &c) { return c.searchMode; }});
    add({.id = id(action::OpenFileLocationNewTab), .group = MenuGroup::Go, .order = 5, .targets = kAnyItem,
         .visible = [](const MenuContext &c) { return c.searchMode && c.hasTabs; }});
    {
        MenuAction a{.id = id(action::OpenWith), .icon = QString::fromLatin1(kOpenWithGlyph), .group = MenuGroup::Go, .order = 6,
                     .targets = T(MenuTarget::File), .access = QStringLiteral("choose_app")};
        const auto apps = hooks.openWith;
        a.children = [apps, separator](const MenuContext &c) {
            QList<MenuEntry> out = apps ? apps(c) : QList<MenuEntry>{};
            if (!out.isEmpty())
                out.append(separator());
            MenuEntry other = child(QString::fromLatin1(action::OpenWithOther), tr("选择其他应用"));
            other.access = accessLetter(QStringLiteral("choose_other"));
            out.append(other);
            return out;
        };
        add(std::move(a));
    }
    add({.id = id(action::TogglePinFile), .group = MenuGroup::Go, .order = 7, .targets = T(MenuTarget::File),
         .visible = [](const MenuContext &c) { return c.canPin; },
         .label = [](const MenuContext &c) { return c.pinned ? tr("从收藏夹中移除") : tr("添加到收藏夹"); },
         .entry = QStringLiteral("pin"), .access = QStringLiteral("fav_file_add")});
    add({.id = id(action::CopyPath), .group = MenuGroup::Go, .order = 20, .targets = kAnyTarget,
         .visible = [](const MenuContext &c) { return !c.items.isEmpty() || notRecent(c); },
         .where = MenuWhere::Anywhere, .onEmpty = std::pair{MenuGroup::EmptyGo, 0}}); // inside an archive too: the path through it
    // on empty space it opens the folder itself: 在文件管理器中打开 (build.rs:784-788)
    add({.id = id(action::Reveal), .group = MenuGroup::Go, .order = 22, .targets = kAnyTarget,
         .visible = [](const MenuContext &c) { return c.canReveal && (!c.items.isEmpty() || notRecent(c)); },
         .label = [](const MenuContext &c) { return c.items.isEmpty() ? tr("在文件管理器中打开") : tr("在文件管理器中显示"); },
         .onEmpty = std::pair{MenuGroup::EmptyGo, 1}});
    add({.id = id(action::Properties), .group = MenuGroup::Go, .order = 30, .targets = kAnyTarget,
         .visible = [](const MenuContext &c) { return !c.items.isEmpty() || notRecent(c); },
         .where = MenuWhere::Anywhere, .onEmpty = std::pair{MenuGroup::EmptyPlace, 10}}); // in an archive: ArchiveBrowser::properties
    // the user's commands: rows right above 更多选项 (build.rs:1654-1688)
    if (const auto commands = hooks.commands) {
        MenuAction a{.id = id(action::Commands), .text = tr("自定义命令"), .group = MenuGroup::Go, .order = 90, .targets = kAnyTarget,
                     // not while answering another app's file chooser call: that window picks, it does not run programs
                     .visible = [](const MenuContext &c) { return !c.picking && (!c.items.isEmpty() || notRecent(c)); },
                     .onEmpty = std::pair{MenuGroup::EmptyPlace, 90}, .inlineChildren = true};
        a.children = [commands](const MenuContext &c) { return commands(c); };
        add(std::move(a));
    }
    // 更多选项 ▸ what other file managers add to their menus (build.rs:1067, 459-477), only when something applies
    if (const auto more = hooks.moreOptions) {
        MenuAction a{.id = id(action::MoreOptions), .group = MenuGroup::More, .order = 0, .targets = kAnyTarget,
                     .visible = [](const MenuContext &c) { return !c.picking && (!c.items.isEmpty() || notRecent(c)); }};
        a.children = [more](const MenuContext &c) { return more(c); };
        add(std::move(a));
    }

    // Arke's icon row: 剪切 复制 重命名 删除 (build.rs:1069-1085), buttons; 永久删除 is Shift+Delete or Shift+click 删除
    add({.id = id(action::Cut), .group = MenuGroup::Actions, .order = 0, .targets = kAnyItem, .enabled = writableItems, .where = MenuWhere::OnDisk | MenuWhere::InZip,
         .button = true});
    // out of an archive: taken out where it is pasted
    add({.id = id(action::Copy), .group = MenuGroup::Actions, .order = 1, .targets = kAnyItem, .where = MenuWhere::Anywhere, .button = true});
    // several items too: Arke names them all after the one typed (batch_names.rs)
    add({.id = id(action::Rename), .group = MenuGroup::Actions, .order = 2, .targets = kAnyItem, .enabled = writableItems,
         .where = MenuWhere::OnDisk | MenuWhere::InZip, .button = true});
    add({.id = id(action::Trash), .group = MenuGroup::Actions, .order = 3, .targets = kAnyItem, .enabled = writableItems, .button = true});
    // a zip has no trash: there the key deletes for good, asking first (Arke ops.rs delete_paths)
    add({.id = id(action::Delete), .group = MenuGroup::Actions, .order = 3, .targets = kAnyItem, .danger = true, .enabled = writableItems,
         .where = MenuWhere::OnDisk | MenuWhere::InZip, .inMenu = false, .button = true, .listedWhere = MenuWhere::InZip});
    // HX-Erabu's batch rename dialog: its own key (Ctrl+F2 in FileUi), no row
    add({.id = id(action::RenameMany), .text = tr("批量重命名…"), .icon = QStringLiteral("text-cursor-input"), .targets = T(MenuTarget::Multi),
         .enabled = writableItems, .inMenu = false});

    // ================= the empty space's menu (build.rs:728-811) =================

    // 新建 ▸ 文件夹 | 新建文本文档 and the Templates folder's files (new_types.rs:79-124, platform linux/templates.rs)
    {
        MenuAction a{.id = id(action::New), .icon = QStringLiteral("plus"), .group = MenuGroup::EmptyNew, .order = 0,
                     .targets = T(MenuTarget::Empty), .visible = notRecent, .enabled = writableFolder, .where = MenuWhere::OnDisk | MenuWhere::InZip};
        a.children = [subMenu, separator](const MenuContext &c) {
            MenuEntry folder = child(QStringLiteral("folder"), tr("文件夹"), QStringLiteral("folder"), QStringLiteral("Ctrl+Shift+N"));
            folder.access = accessLetter(QStringLiteral("new_sub_folder"));
            QList<MenuEntry> out{folder, separator()};
            bool text = false;
            QList<MenuEntry> types;
            for (qsizetype i = 0; i < c.templates.size(); ++i) {
                const QFileInfo t(c.templates.at(i));
                if (t.suffix().compare(QLatin1String("txt"), Qt::CaseInsensitive) == 0 && !text) {
                    text = true;
                    types.prepend(child(QStringLiteral("template:%1").arg(i), t.completeBaseName(), QStringLiteral("file-text")));
                } else {
                    types.append(child(QStringLiteral("template:%1").arg(i), t.completeBaseName(), QStringLiteral("file")));
                }
            }
            if (!text) {
                MenuEntry txt = child(QStringLiteral("text"), tr("新建文本文档"), QStringLiteral("file-text"));
                txt.access = accessLetter(QStringLiteral("new_text"));
                out.append(txt);
            }
            out.append(types);
            return subMenu(out, c.folderWritable);
        };
        add(std::move(a));
    }
    add({.id = id(action::Paste), .group = MenuGroup::EmptyNew, .order = 1, .targets = T(MenuTarget::Empty),
         // can_paste_here: files, or a picture or text that becomes a new file (shell.rs clipboard_can_paste)
         .enabled = [](const MenuContext &c) { return (c.clipboardHasFiles || c.clipboardHasData) && c.folderWritable; },
         .where = MenuWhere::OnDisk | MenuWhere::InZip});
    // only while there is something to make links to (build.rs:741-751)
    add({.id = id(action::PasteShortcut), .group = MenuGroup::EmptyNew, .order = 2, .targets = T(MenuTarget::Empty),
         .visible = [](const MenuContext &c) { return c.canPasteShortcut && c.folderWritable; }});
    // 撤销“…” (greyed out when there is nothing), 重做“…” right under it only when there is something (build.rs:752-762, 803-810)
    add({.id = id(action::Undo), .group = MenuGroup::EmptyNew, .order = 3, .targets = T(MenuTarget::Empty),
         .enabled = [](const MenuContext &c) { return !c.undoVerb.isEmpty(); },
         .label = [](const MenuContext &c) { return c.undoVerb.isEmpty() ? tr("撤销") : tr("撤销“%1”").arg(c.undoVerb); },
         .where = MenuWhere::Anywhere,
         .access = QStringLiteral("undo")});
    add({.id = id(action::Redo), .group = MenuGroup::EmptyNew, .order = 4, .targets = T(MenuTarget::Empty),
         .visible = [](const MenuContext &c) { return !c.redoVerb.isEmpty(); },
         .label = [](const MenuContext &c) { return tr("重做“%1”").arg(c.redoVerb); }, .where = MenuWhere::Anywhere});

    // 查看 ▸ the views there are | 排序方式 ▸ (not in search results) | 刷新 (build.rs:763-773, 517-567, 612-667)
    {
        MenuAction a{.id = id(action::View), .icon = QStringLiteral("list"), .group = MenuGroup::EmptyView, .order = 0,
                     .targets = T(MenuTarget::Empty), .where = MenuWhere::Anywhere};
        a.children = [checkChild](const MenuContext &c) {
            // Arke's five (menu.view_details, view.list, view.icons, settings.view_columns, view.photos), those this
            // window has; 详细信息, 列表 and 照片 show their keys (KEYED)
            struct V
            {
                const char *id, *text, *access, *key;
            };
            static const V all[] = {{"details", "详细信息", "view_details", "Ctrl+Shift+6"},
                                    {"list", "列表", "view_list", "Ctrl+Shift+5"},
                                    {"icons", "图标", "view_icons", ""},
                                    {"columns", "分栏", "view_columns", ""},
                                    {"photos", "照片", "view_photos", "Ctrl+Shift+9"}};
            const QStringList modes = c.viewModes.isEmpty() ? QStringList{QStringLiteral("details"), QStringLiteral("icons")} : c.viewModes;
            QList<MenuEntry> out;
            for (const V &v : all) {
                const QString vid = QString::fromLatin1(v.id);
                if (modes.contains(vid))
                    out.append(checkChild(vid, tr(v.text), c.viewMode == vid, accessLetter(QString::fromLatin1(v.access)),
                                          QString::fromLatin1(v.key)));
            }
            return out;
        };
        add(std::move(a));
    }
    {
        MenuAction a{.id = id(action::SortBy), .icon = QStringLiteral("arrow-down-wide-narrow"), .group = MenuGroup::EmptyView, .order = 1,
                     .targets = T(MenuTarget::Empty), .visible = [](const MenuContext &c) { return !c.searchMode; },
                     .where = MenuWhere::Anywhere};
        a.children = [separator, checkChild](const MenuContext &c) {
            QList<MenuEntry> out;
            // the columns this list sorts by, in Arke's words (browse.yml col.*)
            const QStringList keys = c.sortKeys.isEmpty()
                                         ? QStringList{QStringLiteral("name"), QStringLiteral("modified"), QStringLiteral("type"), QStringLiteral("size")}
                                         : c.sortKeys;
            for (const QString &key : keys) {
                const char *text = key == QLatin1String("name") ? "名称"
                                   : key == QLatin1String("size") ? "大小"
                                   : key == QLatin1String("type") ? "类型"
                                                                   : "修改日期";
                out.append(checkChild(key, tr(text), c.sortKey == key));
            }
            out.append(separator());
            out.append(checkChild(QStringLiteral("ascending"), tr("递增"), c.ascending, accessLetter(QStringLiteral("asc"))));
            out.append(checkChild(QStringLiteral("descending"), tr("递减"), !c.ascending, accessLetter(QStringLiteral("desc"))));
            return out;
        };
        add(std::move(a));
    }
    add({.id = id(action::Refresh), .group = MenuGroup::EmptyView, .order = 2, .targets = T(MenuTarget::Empty), .where = MenuWhere::Anywhere});

    // (EmptyArchive: the archive feature's whole-archive rows, build.rs:775-781) (EmptyGo: 复制路径 在文件管理器中打开
    // 在终端中打开, above) (EmptyPlace: 收藏夹 属性, above)

    // keys only: Arke's menus have no such rows (Ctrl+A; invert_selection and toggle_hidden have no row either)
    add({.id = id(action::SelectAll), .text = tr("全选"), .shortcut = QStringLiteral("Ctrl+A"), .targets = kAnyTarget,
         .enabled = [](const MenuContext &c) { return c.rowCount > 0; }, .where = MenuWhere::Anywhere, .inMenu = false});
    add({.id = id(action::InvertSelection), .text = tr("反选"), .targets = kAnyTarget,
         .enabled = [](const MenuContext &c) { return c.rowCount > 0; }, .where = MenuWhere::Anywhere, .inMenu = false});
    add({.id = id(action::ShowHidden), .text = tr("显示隐藏文件"), .shortcut = QStringLiteral("Ctrl+H"), .targets = kAnyTarget,
         .checked = [](const MenuContext &c) { return c.showHidden; }, .where = MenuWhere::Anywhere, .inMenu = false});
    Q_UNUSED(single);
    Q_UNUSED(oneFile);
}

} // namespace erabu
