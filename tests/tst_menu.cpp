// Context menus: the standard table for empty space, a file, a folder and several items in the rows, order and
// groups of Arke's menus (crates/app/src/explorer/menu/build.rs:718-1088); extension actions registered by MIME
// type (archives); submenus, separators, enabled state and trigger; the user's commands as rows; 新建's templates
#include "MenuRegistry.h"
#include "StandardMenu.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QStringList ids(const QList<MenuEntry> &entries)
{
    QStringList out;
    for (const MenuEntry &e : entries)
        out.append(e.separator ? QStringLiteral("-") : e.id);
    return out;
}

const MenuEntry *find(const QList<MenuEntry> &entries, const QString &id)
{
    for (const MenuEntry &e : entries) {
        if (e.id == id)
            return &e;
        // Arke's icon row (build.rs:1069-1085): its buttons are the children of one "actions" entry
        if (e.actions) {
            if (const MenuEntry *button = find(e.children, id))
                return button;
        }
    }
    return nullptr;
}

struct Fixture
{
    MenuRegistry registry;
    QStringList ran; // "id|child|paths"
    Fixture()
    {
        StandardMenuHooks hooks;
        hooks.run = [this](const QString &id, const MenuContext &c, const QString &child) {
            ran.append(id + QLatin1Char('|') + child + QLatin1Char('|') + c.paths().join(QLatin1Char(',')));
        };
        hooks.openWith = [](const MenuContext &) {
            MenuEntry kate;
            kate.id = QStringLiteral("org.kde.kate.desktop");
            kate.text = QStringLiteral("Kate");
            return QList<MenuEntry>{kate};
        };
        addStandardActions(registry, hooks);
    }
};

MenuContext context(const QString &folder, const QList<MenuItemInfo> &items)
{
    MenuContext c;
    c.folder = folder;
    c.items = items;
    c.target = MenuContext::targetFor(items);
    c.rowCount = 3;
    c.viewMode = QStringLiteral("details");
    c.sortKey = QStringLiteral("size");
    c.ascending = false;
    return c;
}

} // namespace

// the ids joined, so a failure prints both lists whole
#define QCOMPARE_IDS(a, b) QCOMPARE(ids a.join(QLatin1Char(',')), (b).join(QLatin1Char(',')))

class TstMenu : public QObject
{
    Q_OBJECT
private slots:
    void emptySpace()
    {
        QTemporaryDir d;
        Fixture f;
        MenuContext c = context(d.path(), {});
        const QList<MenuEntry> m = f.registry.build(c);
        // build.rs:728-811: 新建 粘贴 撤销 | 查看 排序方式 刷新 | 复制路径 在终端中打开 | 属性
        QCOMPARE_IDS((m), (QStringList{QStringLiteral("new"), QStringLiteral("paste"), QStringLiteral("undo"), QStringLiteral("-"),
                                      QStringLiteral("view"), QStringLiteral("sortBy"), QStringLiteral("refresh"), QStringLiteral("-"),
                                      QStringLiteral("copyPath"), QStringLiteral("reveal"), QStringLiteral("terminal"),
                                      QStringLiteral("-"), QStringLiteral("properties")}));
        QCOMPARE(find(m, QStringLiteral("terminal"))->text, QStringLiteral("在终端中打开"));
        QVERIFY(!find(m, QStringLiteral("paste"))->enabled); // nothing on the clipboard
        QVERIFY(!find(m, QStringLiteral("undo"))->enabled);  // nothing to undo: greyed out, 撤销
        QCOMPARE(find(m, QStringLiteral("undo"))->text, QStringLiteral("撤销"));
        const MenuEntry *sort = find(m, QStringLiteral("sortBy"));
        // build.rs:612-642: the columns the list sorts by (名称 修改日期 类型 大小, the default sortKeys) | 递增 递减
        // (folder order and 分组依据 follow in Arke; this list has neither: parity table §1 #29)
        QCOMPARE_IDS((sort->children), (QStringList{QStringLiteral("sortBy/name"), QStringLiteral("sortBy/modified"),
                                                   QStringLiteral("sortBy/type"), QStringLiteral("sortBy/size"), QStringLiteral("-"),
                                                   QStringLiteral("sortBy/ascending"), QStringLiteral("sortBy/descending")}));
        QCOMPARE(sort->children.at(1).text, QStringLiteral("修改日期"));
        QVERIFY(sort->children.at(3).checked && !sort->children.at(0).checked);
        QVERIFY(sort->children.at(6).checked && !sort->children.at(5).checked); // descending
        QCOMPARE(sort->children.at(6).text, QStringLiteral("递减"));
        const MenuEntry *newMenu = find(m, QStringLiteral("new"));
        QCOMPARE_IDS((newMenu->children), (QStringList{QStringLiteral("new/folder"), QStringLiteral("-"), QStringLiteral("new/text")}));
        QCOMPARE(newMenu->children.at(0).text, QStringLiteral("文件夹"));
        QCOMPARE(newMenu->children.at(2).text, QStringLiteral("新建文本文档"));
        const MenuEntry *view = find(m, QStringLiteral("view"));
        // build.rs:779-792 view_submenu: the views this window has (default 详细信息 图标)
        QCOMPARE_IDS((view->children), (QStringList{QStringLiteral("view/details"), QStringLiteral("view/icons")}));
        QVERIFY(view->children.at(0).checked && !view->children.at(1).checked);

        // something to undo and to redo: 撤销“移动”, and 重做 right under it
        c.undoVerb = QStringLiteral("移动");
        c.redoVerb = QStringLiteral("重命名");
        const QList<MenuEntry> undo = f.registry.build(c);
        QCOMPARE_IDS((undo).mid(0, 5), (QStringList{QStringLiteral("new"), QStringLiteral("paste"), QStringLiteral("undo"),
                                                  QStringLiteral("redo"), QStringLiteral("-")}));
        QCOMPARE(find(undo, QStringLiteral("undo"))->text, QStringLiteral("撤销“移动”"));
        QCOMPARE(find(undo, QStringLiteral("redo"))->text, QStringLiteral("重做“重命名”"));
        QVERIFY(f.registry.trigger(QStringLiteral("undo"), c));
        c.undoVerb.clear();
        c.redoVerb.clear();
        f.ran.clear();

        // keys only: no rows, but the keys still run them
        QVERIFY(!find(m, QStringLiteral("selectAll")) && !find(m, QStringLiteral("showHidden")));
        QVERIFY(f.registry.trigger(QStringLiteral("selectAll"), c));
        QVERIFY(f.registry.trigger(QStringLiteral("showHidden"), c));
        f.ran.clear();

        c.clipboardHasData = true; // a picture or text: pasted as a new file (shell.rs clipboard_can_paste)
        QVERIFY(find(f.registry.build(c), QStringLiteral("paste"))->enabled);
        c.clipboardHasData = false;
        c.clipboardHasFiles = true;
        QVERIFY(find(f.registry.build(c), QStringLiteral("paste"))->enabled);
        QVERIFY(f.registry.trigger(QStringLiteral("new/folder"), c));
        QVERIFY(f.registry.trigger(QStringLiteral("paste"), c));
        QCOMPARE(f.ran, (QStringList{QStringLiteral("new|folder|"), QStringLiteral("paste||")}));
        QVERIFY(!f.registry.trigger(QStringLiteral("rename"), c));   // not in this menu
        QVERIFY(!f.registry.trigger(QStringLiteral("new"), c));      // a submenu needs a child
    }

    void oneFileOneFolderSeveral()
    {
        QTemporaryDir d;
        Fixture f;
        const MenuItemInfo file{d.filePath(QStringLiteral("a.txt")), QStringLiteral("text/plain"), false};
        const MenuItemInfo dir{d.filePath(QStringLiteral("sub")), QStringLiteral("inode/directory"), true};

        const QList<MenuEntry> fm = f.registry.build(context(d.path(), {file}));
        // build.rs:812-1088: 打开 | 移到新文件夹 | 打开方式 复制路径 在文件管理器中显示 属性 | the icon row (剪切 复制 重命名 删除)
        QCOMPARE_IDS((fm), (QStringList{QStringLiteral("open"), QStringLiteral("-"), QStringLiteral("moveToNewFolder"), QStringLiteral("-"),
                                       QStringLiteral("openWith"), QStringLiteral("copyPath"), QStringLiteral("reveal"), QStringLiteral("properties"),
                                       QStringLiteral("-"), QStringLiteral("actions")}));
        QCOMPARE_IDS((find(fm, QStringLiteral("actions"))->children),
                     (QStringList{QStringLiteral("cut"), QStringLiteral("copy"), QStringLiteral("rename"), QStringLiteral("trash")}));
        const MenuEntry *with = find(fm, QStringLiteral("openWith"));
        QCOMPARE_IDS((with->children), (QStringList{QStringLiteral("openWith/org.kde.kate.desktop"), QStringLiteral("-"),
                                                   QStringLiteral("openWith/other")}));
        QCOMPARE(with->children.at(2).text, QStringLiteral("选择其他应用"));
        QCOMPARE(find(fm, QStringLiteral("trash"))->text, QStringLiteral("删除"));
        QCOMPARE(find(fm, QStringLiteral("moveToNewFolder"))->text, QStringLiteral("移到新文件夹"));
        // 永久删除 is Shift+Delete only, as in Arke
        QVERIFY(!find(fm, QStringLiteral("delete")));
        QVERIFY(f.registry.trigger(QStringLiteral("delete"), context(d.path(), {file})));
        QCOMPARE(f.ran.constLast(), QStringLiteral("delete||") + file.path);

        // one folder: 打开 | 新建文件夹 新建 ▸ | 在终端中打开 | 移到新文件夹 | (粘贴) 复制路径 在文件管理器中显示 属性 | icon row
        MenuContext folder = context(d.path(), {dir});
        QVERIFY(QDir(d.path()).mkdir(QStringLiteral("sub")));
        QCOMPARE_IDS((f.registry.build(folder)),
                 (QStringList{QStringLiteral("open"), QStringLiteral("-"), QStringLiteral("newFolderIn"), QStringLiteral("newIn"),
                              QStringLiteral("-"), QStringLiteral("terminal"), QStringLiteral("-"), QStringLiteral("moveToNewFolder"),
                              QStringLiteral("-"), QStringLiteral("copyPath"), QStringLiteral("reveal"), QStringLiteral("properties"),
                              QStringLiteral("-"), QStringLiteral("actions")}));
        QVERIFY(!find(f.registry.build(folder), QStringLiteral("pasteInto"))); // nothing to paste: no row
        QCOMPARE_IDS((find(f.registry.build(folder), QStringLiteral("newIn"))->children),
                 (QStringList{QStringLiteral("newIn/file"), QStringLiteral("newIn/folder")}));
        folder.clipboardHasFiles = true;
        QCOMPARE(find(f.registry.build(folder), QStringLiteral("pasteInto"))->text, QStringLiteral("粘贴"));
        folder.clipboardHasFiles = false;
        QVERIFY(!find(f.registry.build(folder), QStringLiteral("openNewTab")));
        folder.hasTabs = true;
        QVERIFY(find(f.registry.build(folder), QStringLiteral("openNewTab")));

        const QList<MenuEntry> many = f.registry.build(context(d.path(), {file, dir}));
        // Arke build.rs:1074-1076: the icon row's 重命名 works on several items too (names them all, batch_names.rs)
        QVERIFY(find(many, QStringLiteral("rename")));
        QVERIFY(find(many, QStringLiteral("rename"))->enabled);
        // HX-Erabu's batch rename dialog has its own key (Ctrl+F2), no row
        QVERIFY(!find(many, QStringLiteral("renameMany")));
        QVERIFY(!find(fm, QStringLiteral("renameMany")));
        QCOMPARE(find(fm, QStringLiteral("cut"))->icon, QStringLiteral("scissors"));
        QVERIFY(!find(many, QStringLiteral("selectAll")));
        QVERIFY(!find(many, QStringLiteral("openWith"))); // Arke: 打开方式 for one file only
        QVERIFY(f.registry.trigger(QStringLiteral("openWith/org.kde.kate.desktop"), context(d.path(), {file})));
        QCOMPARE(f.ran.constLast(), QStringLiteral("openWith|org.kde.kate.desktop|") + file.path);
    }

    void readOnlyFolderDisablesWrites()
    {
        Fixture f;
        MenuContext c = context(QStringLiteral("/proc"), {{QStringLiteral("/proc/version"), QStringLiteral("text/plain"), false}});
        c.folderWritable = false;
        const QList<MenuEntry> m = f.registry.build(c);
        QVERIFY(!find(m, QStringLiteral("cut"))->enabled);
        QVERIFY(!find(m, QStringLiteral("trash"))->enabled);
        QVERIFY(!find(m, QStringLiteral("moveToNewFolder"))->enabled);
        QVERIFY(find(m, QStringLiteral("copy"))->enabled);
        QVERIFY(!f.registry.trigger(QStringLiteral("trash"), c));
    }

    void extensionByMime()
    {
        QTemporaryDir d;
        Fixture f;
        int extracted = 0;
        f.registry.add({.id = QStringLiteral("archive.extractHere"), .text = QStringLiteral("解压到这里"),
                        .group = MenuGroup::Archive, .targets = kAnyItem,
                        .mimeTypes = {QStringLiteral("application/zip"), QStringLiteral("application/x-7z-compressed")},
                        .run = [&](const MenuContext &, const QString &) { ++extracted; }});
        f.registry.add({.id = QStringLiteral("image.rotate"), .text = QStringLiteral("旋转"), .targets = kAnyItem,
                        .mimeTypes = {QStringLiteral("image/*")}});

        const MenuItemInfo zip{d.filePath(QStringLiteral("a.zip")), QStringLiteral("application/zip"), false};
        const MenuItemInfo z7{d.filePath(QStringLiteral("b.7z")), QStringLiteral("application/x-7z-compressed"), false};
        const MenuItemInfo txt{d.filePath(QStringLiteral("c.txt")), QStringLiteral("text/plain"), false};
        const MenuItemInfo png{d.filePath(QStringLiteral("d.png")), QStringLiteral("image/png"), false};

        const QList<MenuEntry> one = f.registry.build(context(d.path(), {zip}));
        const qsizetype at = ids(one).indexOf(QStringLiteral("archive.extractHere"));
        QVERIFY(at > ids(one).indexOf(QStringLiteral("open")));
        QVERIFY(at < ids(one).indexOf(QStringLiteral("openWith"))); // extract before compress and 打开方式, as Arke
        QCOMPARE(ids(one).at(at - 1), QStringLiteral("-")); // its own group
        QVERIFY(find(f.registry.build(context(d.path(), {zip, z7})), QStringLiteral("archive.extractHere")));
        QVERIFY(!find(f.registry.build(context(d.path(), {zip, txt})), QStringLiteral("archive.extractHere")));
        QVERIFY(!find(f.registry.build(context(d.path(), {})), QStringLiteral("archive.extractHere")));
        QVERIFY(find(f.registry.build(context(d.path(), {png})), QStringLiteral("image.rotate")));
        // subclass: application/x-java-archive is a kind of application/zip
        QVERIFY(MenuRegistry::mimeMatches(QStringLiteral("application/x-java-archive"), {QStringLiteral("application/zip")}));

        QVERIFY(f.registry.trigger(QStringLiteral("archive.extractHere"), context(d.path(), {zip})));
        QVERIFY(!f.registry.trigger(QStringLiteral("archive.extractHere"), context(d.path(), {txt})));
        QCOMPARE(extracted, 1);
        QVERIFY(f.registry.remove(QStringLiteral("archive.extractHere")));
        QVERIFY(!find(f.registry.build(context(d.path(), {zip})), QStringLiteral("archive.extractHere")));
    }

    void insideAnArchive()
    {
        QTemporaryDir d;
        Fixture f;
        f.registry.add({.id = QStringLiteral("archive.extractSelected"), .text = QStringLiteral("解压选中的"), .group = MenuGroup::Archive,
                        .targets = kAnyItem, .run = [](const MenuContext &, const QString &) {},
                        .label = [](const MenuContext &c) { return QStringLiteral("解压选中的 %1 项").arg(c.items.size()); },
                        .where = MenuWhere::InArchive});
        const QString zip = d.filePath(QStringLiteral("a.zip"));
        const MenuItemInfo inner{zip + QStringLiteral("/CG/a.png"), QStringLiteral("image/png"), false};
        MenuContext c = context(zip + QStringLiteral("/CG"), {inner});
        c.inArchive = true;
        // the items are not files: open, the archive's own rows, then what reads them (copy out in the icon row, the path
        // through it, properties)
        const QList<MenuEntry> inside = f.registry.build(c);
        QCOMPARE(ids(inside).mid(0, 3), (QStringList{QStringLiteral("open"), QStringLiteral("-"), QStringLiteral("archive.extractSelected")}));
        QCOMPARE(find(inside, QStringLiteral("archive.extractSelected"))->text, QStringLiteral("解压选中的 1 项"));
        QVERIFY(find(inside, QStringLiteral("copy")));
        QVERIFY(find(inside, QStringLiteral("copyPath")));
        QVERIFY(find(inside, QStringLiteral("properties")));
        QVERIFY(!find(inside, QStringLiteral("cut")));
        QVERIFY(!find(inside, QStringLiteral("rename")));
        QVERIFY(!f.registry.trigger(QStringLiteral("trash"), c));
        QVERIFY(!f.registry.trigger(QStringLiteral("rename"), c)); // a zip that can't change: no InZip rows
        MenuContext empty = context(zip, {});
        empty.inArchive = true;
        const QList<MenuEntry> emptyIn = f.registry.build(empty);
        QVERIFY(find(emptyIn, QStringLiteral("sortBy")));
        QVERIFY(find(emptyIn, QStringLiteral("copyPath")));
        QVERIFY(find(emptyIn, QStringLiteral("properties")));
        QVERIFY(!find(emptyIn, QStringLiteral("new")));
        // a zip that can change (MenuWhere::InZip): cut, rename and delete too, but still no trash
        MenuContext zc = c;
        zc.archiveChangeable = true;
        zc.folderWritable = true;
        const QList<MenuEntry> inZip = f.registry.build(zc);
        QVERIFY(find(inZip, QStringLiteral("cut")));
        QVERIFY(find(inZip, QStringLiteral("rename")));
        QVERIFY(!find(inZip, QStringLiteral("trash")));
        QVERIFY(find(inZip, QStringLiteral("delete"))); // the icon row's 删除 deletes for good there
        QVERIFY(f.registry.trigger(QStringLiteral("delete"), zc));
        QVERIFY(!f.registry.trigger(QStringLiteral("trash"), zc));
        // and on disk the archive row stays out
        QVERIFY(!find(f.registry.build(context(d.path(), {{zip, QStringLiteral("application/zip"), false}})), QStringLiteral("archive.extractSelected")));
    }

    void customCommands()
    {
        QTemporaryDir d;
        MenuRegistry registry;
        QStringList ran;
        StandardMenuHooks hooks;
        hooks.run = [&](const QString &id, const MenuContext &, const QString &child) { ran.append(id + QLatin1Char('|') + child); };
        hooks.commands = [](const MenuContext &c) {
            QList<MenuEntry> out;
            if (c.items.size() == 1) {
                MenuEntry e;
                e.id = QStringLiteral("0");
                e.text = QStringLiteral("du");
                out.append(e);
            }
            return out;
        };
        addStandardActions(registry, hooks);
        const MenuItemInfo file{d.filePath(QStringLiteral("a.txt")), QStringLiteral("text/plain"), false};
        // a row of the menu right after 属性, where Arke puts custom commands (menu_layout.rs:25-28)
        const QStringList one = ids(registry.build(context(d.path(), {file})));
        QCOMPARE(one.indexOf(QStringLiteral("commands/0")), one.indexOf(QStringLiteral("properties")) + 1);
        QVERIFY(!one.contains(QStringLiteral("commands")));
        // nothing applies on empty space: no row
        QVERIFY(!ids(registry.build(context(d.path(), {}))).join(QLatin1Char(',')).contains(QLatin1String("commands")));
        QVERIFY(registry.trigger(QStringLiteral("commands/0"), context(d.path(), {file})));
        QVERIFY(!registry.trigger(QStringLiteral("commands/0"), context(d.path(), {})));
        QCOMPARE(ran, QStringList{QStringLiteral("commands|0")});
        // hidden while the window answers another app's file chooser call
        MenuContext picking = context(d.path(), {file});
        picking.picking = true;
        QVERIFY(!ids(registry.build(picking)).contains(QStringLiteral("commands/0")));
    }

    void templates()
    {
        QTemporaryDir home, config;
        // ~/Templates when user-dirs.dirs says nothing
        QVERIFY(QDir(home.path()).mkpath(QStringLiteral("Templates")));
        for (const char *name : {"Doc.odt", "a note.txt", ".hidden"}) {
            QFile t(home.filePath(QStringLiteral("Templates/") + QLatin1String(name)));
            QVERIFY(t.open(QIODevice::WriteOnly));
        }
        QVERIFY(QDir(home.path()).mkpath(QStringLiteral("Templates/sub")));
        const QStringList t = templateFiles(home.path(), config.path());
        QCOMPARE(t, (QStringList{home.filePath(QStringLiteral("Templates/a note.txt")), home.filePath(QStringLiteral("Templates/Doc.odt"))}));

        // a .txt template stands for 新建文本文档, first after the line; the others follow by name
        Fixture f;
        MenuContext c = context(home.path(), {});
        c.templates = t;
        const MenuEntry *n = find(f.registry.build(c), QStringLiteral("new"));
        QCOMPARE_IDS((n->children), (QStringList{QStringLiteral("new/folder"), QStringLiteral("-"), QStringLiteral("new/template:0"),
                                                QStringLiteral("new/template:1")}));
        QCOMPARE(n->children.at(2).text, QStringLiteral("a note"));
        QCOMPARE(n->children.at(3).text, QStringLiteral("Doc"));
        QVERIFY(f.registry.trigger(QStringLiteral("new/template:1"), c));

        // XDG_TEMPLATES_DIR moves it; set to the home folder turns it off
        QFile dirs(config.filePath(QStringLiteral("user-dirs.dirs")));
        QVERIFY(dirs.open(QIODevice::WriteOnly));
        dirs.write("XDG_TEMPLATES_DIR=\"$HOME/Vorlagen\"\n");
        dirs.close();
        QVERIFY(QDir(home.path()).mkpath(QStringLiteral("Vorlagen")));
        QFile v(home.filePath(QStringLiteral("Vorlagen/x.md")));
        QVERIFY(v.open(QIODevice::WriteOnly));
        QCOMPARE(templateFiles(home.path(), config.path()), QStringList{v.fileName()});
        QVERIFY(dirs.open(QIODevice::WriteOnly | QIODevice::Truncate));
        dirs.write("XDG_TEMPLATES_DIR=\"$HOME/\"\n");
        dirs.close();
        QVERIFY(templateFiles(home.path(), config.path()).isEmpty());
    }

    void linkTarget()
    {
        QTemporaryDir d;
        Fixture f;
        QFile file(d.filePath(QStringLiteral("a.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(QFile::link(file.fileName(), d.filePath(QStringLiteral("l.txt"))));
        const QStringList plain = ids(f.registry.build(context(d.path(), {{file.fileName(), QStringLiteral("text/plain"), false}})));
        QVERIFY(!plain.contains(QStringLiteral("goToLinkTarget")));
        const QStringList link = ids(f.registry.build(context(d.path(), {{d.filePath(QStringLiteral("l.txt")), QStringLiteral("text/plain"), false}})));
        QCOMPARE(link.indexOf(QStringLiteral("goToLinkTarget")) + 1, link.indexOf(QStringLiteral("openWith")));
    }

    void toVariant()
    {
        Fixture f;
        QTemporaryDir d;
        const QVariantList v = toVariantList(f.registry.build(context(d.path(), {})));
        QCOMPARE(v.at(0).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("new"));
        QVERIFY(v.at(3).toMap().value(QStringLiteral("separator")).toBool());
        const QVariantMap sort = v.at(5).toMap();
        QCOMPARE(sort.value(QStringLiteral("children")).toList().size(), 7);
        MenuEntry app;
        app.id = QStringLiteral("org.kde.kate.desktop");
        app.icon = QStringLiteral("app-window");
        app.themeIcon = QStringLiteral("kate");
        QCOMPARE(app.toVariant().value(QStringLiteral("themeIcon")).toString(), QStringLiteral("kate"));
        QVERIFY(!v.at(0).toMap().contains(QStringLiteral("themeIcon")));
    }
};

QTEST_GUILESS_MAIN(TstMenu)
#include "tst_menu.moc"
