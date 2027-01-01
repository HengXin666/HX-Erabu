// Context menus: the standard table for empty space, a file, a folder and several items; extension actions
// registered by MIME type (archives); submenus, separators, enabled state and trigger; the user's commands submenu
#include "MenuRegistry.h"
#include "StandardMenu.h"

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
    c.sortKey = QStringLiteral("size");
    c.ascending = false;
    return c;
}

} // namespace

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
        QCOMPARE(ids(m), (QStringList{QStringLiteral("paste"), QStringLiteral("copyPath"), QStringLiteral("-"),
                                      QStringLiteral("new"), QStringLiteral("-"), QStringLiteral("terminal"), QStringLiteral("-"),
                                      QStringLiteral("selectAll"), QStringLiteral("invertSelection"), QStringLiteral("-"),
                                      QStringLiteral("sortBy"), QStringLiteral("showHidden"), QStringLiteral("-"),
                                      QStringLiteral("properties")}));
        QVERIFY(!find(m, QStringLiteral("paste"))->enabled); // nothing on the clipboard
        const MenuEntry *sort = find(m, QStringLiteral("sortBy"));
        QCOMPARE(sort->children.size(), 6);
        QCOMPARE(sort->children.at(1).id, QStringLiteral("sortBy/size"));
        QVERIFY(sort->children.at(1).checked && !sort->children.at(0).checked);
        QVERIFY(sort->children.at(5).checked); // descending
        QVERIFY(find(m, QStringLiteral("showHidden"))->checkable);
        QCOMPARE(find(m, QStringLiteral("new"))->children.at(0).id, QStringLiteral("new/folder"));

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
        QCOMPARE(ids(fm), (QStringList{QStringLiteral("open"), QStringLiteral("-"), QStringLiteral("openWith"), QStringLiteral("-"),
                                       QStringLiteral("cut"), QStringLiteral("copy"), QStringLiteral("copyPath"), QStringLiteral("-"),
                                       QStringLiteral("rename"), QStringLiteral("trash"), QStringLiteral("delete"), QStringLiteral("-"),
                                       QStringLiteral("properties")}));
        const MenuEntry *with = find(fm, QStringLiteral("openWith"));
        QCOMPARE(ids(with->children), (QStringList{QStringLiteral("openWith/org.kde.kate.desktop"), QStringLiteral("-"),
                                                   QStringLiteral("openWith/other")}));
        QVERIFY(find(fm, QStringLiteral("delete"))->danger);
        // Arke build.rs:1027-1037: "Open with" is a single file's; open_with.rs:51-55 "Choose another app"
        QCOMPARE(with->children.constLast().text, QStringLiteral("选择其他应用"));
        QCOMPARE(with->icon, QStringLiteral("layout-grid"));
        QVERIFY(!find(f.registry.build(context(d.path(), {dir})), QStringLiteral("openWith")));
        QVERIFY(!find(f.registry.build(context(d.path(), {file, dir})), QStringLiteral("openWith")));
        QVERIFY(!find(f.registry.build(context(d.path(), {file, file})), QStringLiteral("openWith")));

        MenuContext folder = context(d.path(), {dir});
        QVERIFY(find(f.registry.build(folder), QStringLiteral("pasteInto")));
        QVERIFY(find(f.registry.build(folder), QStringLiteral("terminal")));
        QVERIFY(!find(f.registry.build(folder), QStringLiteral("openNewTab")));
        folder.hasTabs = true;
        QVERIFY(find(f.registry.build(folder), QStringLiteral("openNewTab")));

        const QList<MenuEntry> many = f.registry.build(context(d.path(), {file, dir}));
        QVERIFY(!find(many, QStringLiteral("rename")));
        QVERIFY(find(many, QStringLiteral("renameMany")));
        QCOMPARE(find(many, QStringLiteral("renameMany"))->shortcut, QStringLiteral("F2"));
        QVERIFY(!find(fm, QStringLiteral("renameMany")));
        QCOMPARE(find(fm, QStringLiteral("cut"))->icon, QStringLiteral("scissors"));
        QVERIFY(find(many, QStringLiteral("selectAll")));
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
        QVERIFY(at > ids(one).indexOf(QStringLiteral("openWith")));
        QVERIFY(at < ids(one).indexOf(QStringLiteral("cut")));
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
        const QString sep = QStringLiteral("-");
        // the items are not files: open, the archive's own rows, then what reads them (copy out, path through it, properties)
        QCOMPARE(ids(f.registry.build(c)), (QStringList{QStringLiteral("open"), sep, QStringLiteral("archive.extractSelected"), sep,
                                                        QStringLiteral("copy"), QStringLiteral("copyPath"), sep, QStringLiteral("properties")}));
        QCOMPARE(f.registry.build(c).at(2).text, QStringLiteral("解压选中的 1 项"));
        QVERIFY(!f.registry.trigger(QStringLiteral("trash"), c));
        QVERIFY(!f.registry.trigger(QStringLiteral("rename"), c)); // a zip that can't change: no InZip rows
        MenuContext empty = context(zip, {});
        empty.inArchive = true;
        QCOMPARE(ids(f.registry.build(empty)), (QStringList{QStringLiteral("copyPath"), sep, QStringLiteral("selectAll"), QStringLiteral("invertSelection"),
                                                            sep, QStringLiteral("sortBy"), QStringLiteral("showHidden"), sep, QStringLiteral("properties")}));
        // a zip that can change (MenuWhere::InZip): cut, rename and delete too, but still no trash
        MenuContext zc = c;
        zc.archiveChangeable = true;
        zc.folderWritable = true;
        QCOMPARE(ids(f.registry.build(zc)), (QStringList{QStringLiteral("open"), sep, QStringLiteral("archive.extractSelected"), sep,
                                                         QStringLiteral("cut"), QStringLiteral("copy"), QStringLiteral("copyPath"), sep,
                                                         QStringLiteral("rename"), QStringLiteral("delete"), sep, QStringLiteral("properties")}));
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
        const MenuEntry *one = find(registry.build(context(d.path(), {file})), QStringLiteral("commands"));
        QVERIFY(one);
        QCOMPARE(ids(one->children), (QStringList{QStringLiteral("commands/0"), QStringLiteral("-"), QStringLiteral("commands/edit")}));
        QCOMPARE(one->children.at(2).text, QStringLiteral("编辑命令…"));
        // nothing applies on empty space: only the way to add one
        const MenuEntry *none = find(registry.build(context(d.path(), {})), QStringLiteral("commands"));
        QVERIFY(none);
        QCOMPARE(ids(none->children), QStringList{QStringLiteral("commands/edit")});
        QCOMPARE(none->children.at(0).text, QStringLiteral("添加命令…"));
        QVERIFY(registry.trigger(QStringLiteral("commands/0"), context(d.path(), {file})));
        QCOMPARE(ran, QStringList{QStringLiteral("commands|0")});
        // hidden while the window answers another app's file chooser call
        MenuContext picking = context(d.path(), {file});
        picking.picking = true;
        QVERIFY(!find(registry.build(picking), QStringLiteral("commands")));
        // without the hook there is no submenu
        Fixture f;
        QVERIFY(!find(f.registry.build(context(d.path(), {file})), QStringLiteral("commands")));
    }

    void toVariant()
    {
        Fixture f;
        QTemporaryDir d;
        const QVariantList v = toVariantList(f.registry.build(context(d.path(), {})));
        QCOMPARE(v.at(0).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("paste"));
        QVERIFY(v.at(2).toMap().value(QStringLiteral("separator")).toBool());
        const QVariantMap sort = v.at(10).toMap();
        QCOMPARE(sort.value(QStringLiteral("children")).toList().size(), 6);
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
