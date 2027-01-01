// FileActions without QML: the menu of a click, copy / cut / paste through the real clipboard (Dolphin's formats),
// open with through the launcher (with the programs' icons), rename and new folder with undo and redo, a conflict
// answered, view actions handed back, batch rename as one undoable job, the user's commands
#include "FileActions.h"
#include "FileClipboard.h"
#include "Trash.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace erabu;

namespace {

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QStringList names(const QString &dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

QStringList ids(const QVariantList &menu)
{
    QStringList out;
    for (const QVariant &v : menu)
        out.append(v.toMap().value(QStringLiteral("separator")).toBool() ? QStringLiteral("-") : v.toMap().value(QStringLiteral("id")).toString());
    return out;
}

bool waitJobs(FileActions &a, QSignalSpy &changed, int count)
{
    return QTest::qWaitFor([&] { return changed.size() >= count; }, 5000) && a.jobs()->rowCount() >= 0;
}

} // namespace

class TstFileActions : public QObject
{
    Q_OBJECT
    QTemporaryDir m_d;
    QString src, dst;
    QList<QPair<QStringList, QString>> launched;

    QVariantMap view(const QString &folder, const QStringList &paths)
    {
        return {{QStringLiteral("folder"), folder}, {QStringLiteral("paths"), paths}, {QStringLiteral("rowCount"), 2},
                {QStringLiteral("sortKey"), QStringLiteral("name")}, {QStringLiteral("ascending"), true}};
    }

private slots:
    void initTestCase()
    {
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_d.filePath(QStringLiteral("xdg"))));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_d.filePath(QStringLiteral("config"))));
        src = m_d.filePath(QStringLiteral("src"));
        dst = m_d.filePath(QStringLiteral("dst"));
        QDir().mkpath(src);
        QDir().mkpath(dst);
        const QString apps = m_d.filePath(QStringLiteral("sys/applications"));
        write(apps + QStringLiteral("/viewer.desktop"), "[Desktop Entry]\nType=Application\nName=Viewer\nExec=viewer --open %F\nIcon=viewer-icon\nMimeType=text/plain;\n");
        write(m_d.filePath(QStringLiteral("pad.png")), "png");
        write(apps + QStringLiteral("/pad.desktop"), "[Desktop Entry]\nType=Application\nName=Pad\nExec=pad %f\nIcon="
                                                         + QFile::encodeName(m_d.filePath(QStringLiteral("pad.png"))) + "\nMimeType=text/plain;\n");
        write(apps + QStringLiteral("/ghost.desktop"), "[Desktop Entry]\nType=Application\nName=Ghost\nExec=ghost %f\nIcon=/nonexistent/ghost.png\nMimeType=text/plain;\n");
        write(m_d.filePath(QStringLiteral("sys/icons/loose.png")), "png");
        write(apps + QStringLiteral("/loose.desktop"), "[Desktop Entry]\nType=Application\nName=Loose\nExec=loose %f\nIcon=loose.png\nMimeType=text/plain;\n");
        for (int i = 0; i < 13; ++i)
            write(apps + QStringLiteral("/more%1.desktop").arg(i), "[Desktop Entry]\nType=Application\nName=More\nExec=more %f\nMimeType=text/plain;\n");
    }

    void menuCopyPasteAndOpenWith()
    {
        FileActions a(nullptr);
        a.setMimeApps(std::make_unique<MimeApps>(QStringList{m_d.filePath(QStringLiteral("cfg"))},
                                                 QStringList{m_d.filePath(QStringLiteral("sys"))}, QStringList{}));
        a.setLauncher([this](const QStringList &argv, const QString &wd) {
            launched.append({argv, wd});
            return true;
        });
        write(src + QStringLiteral("/a.txt"), "a");

        const QVariantList fileMenu = a.menu(view(src, {src + QStringLiteral("/a.txt")}));
        QVERIFY(ids(fileMenu).contains(QStringLiteral("openWith")));
        // as Arke's open_with.rs:75-91: each program its own icon (theme name, loose file, existing image path), else
        // the glyph of the 打开方式 row itself; every program, no limit (open_with.rs:270)
        for (const QVariant &v : fileMenu) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("id")) != QStringLiteral("openWith"))
                continue;
            QHash<QString, QVariantMap> byId;
            for (const QVariant &c : m.value(QStringLiteral("children")).toList())
                byId.insert(c.toMap().value(QStringLiteral("id")).toString(), c.toMap());
            QCOMPARE(byId.value(QStringLiteral("openWith/viewer.desktop")).value(QStringLiteral("themeIcon")).toString(), QStringLiteral("viewer-icon"));
            const QString glyph = m.value(QStringLiteral("icon")).toString();
            QCOMPARE(glyph, QStringLiteral("layout-grid"));
            QCOMPARE(byId.value(QStringLiteral("openWith/viewer.desktop")).value(QStringLiteral("icon")).toString(), glyph);
            QCOMPARE(byId.value(QStringLiteral("openWith/pad.desktop")).value(QStringLiteral("icon")).toString(), m_d.filePath(QStringLiteral("pad.png")));
            QCOMPARE(byId.value(QStringLiteral("openWith/ghost.desktop")).value(QStringLiteral("icon")).toString(), glyph);
            QCOMPARE(byId.value(QStringLiteral("openWith/loose.desktop")).value(QStringLiteral("themeIcon")).toString(), QStringLiteral("loose"));
            QCOMPARE(byId.value(QStringLiteral("openWith/loose.desktop")).value(QStringLiteral("icon")).toString(), m_d.filePath(QStringLiteral("sys/icons/loose.png")));
            QCOMPARE(byId.value(QStringLiteral("openWith/more0.desktop")).value(QStringLiteral("icon")).toString(), glyph);
            QCOMPARE(byId.size(), 17 + 1 + 1); // the programs, the separator, 选择其他应用
            QCOMPARE(byId.value(QStringLiteral("openWith/other")).value(QStringLiteral("text")).toString(), QStringLiteral("选择其他应用"));
        }
        QVERIFY(a.trigger(QStringLiteral("openWith/viewer.desktop")));
        QCOMPARE(launched.size(), 1);
        QCOMPARE(launched.at(0).first, (QStringList{QStringLiteral("viewer"), QStringLiteral("--open"), src + QStringLiteral("/a.txt")}));
        QCOMPARE(launched.at(0).second, src);

        // copy: the clipboard holds Dolphin's formats; paste into dst copies, the source stays
        QVERIFY(a.trigger(QStringLiteral("copy")));
        const ClipboardFiles clip = decodeClipboardFiles(QGuiApplication::clipboard()->mimeData());
        QCOMPARE(clip.paths, QStringList{src + QStringLiteral("/a.txt")});
        QVERIFY(!clip.cut);
        QVERIFY(a.clipboardHasFiles());
        QVERIFY(ids(a.menu(view(dst, {}))).contains(QStringLiteral("paste")));
        QSignalSpy changed(&a, &FileActions::changed);
        QVERIFY(a.trigger(QStringLiteral("paste")));
        QVERIFY(waitJobs(a, changed, 1));
        QCOMPARE(names(dst), QStringList{QStringLiteral("a.txt")});
        QCOMPARE(changed.at(0).at(1).toStringList(), QStringList{QStringLiteral("a.txt")});

        // paste again: the conflict is asked once for the whole paste (ConflictResolver); keep both, 继续
        ConflictResolver *cr = a.conflicts();
        QSignalSpy asked(cr, &ConflictResolver::changed);
        a.paste(dst);
        QTRY_VERIFY_WITH_TIMEOUT(cr->isOpen(), 5000);
        QCOMPARE(cr->rowCount(), 1);
        QCOMPARE(cr->data(cr->index(0), ConflictResolver::RelRole).toString(), QStringLiteral("a.txt"));
        QCOMPARE(cr->data(cr->index(0), ConflictResolver::ChoiceRole).toInt(), int(ConflictResolver::KeepBoth));
        cr->proceed();
        QVERIFY(waitJobs(a, changed, 2));
        QCOMPARE(names(dst), (QStringList{QStringLiteral("a (2).txt"), QStringLiteral("a.txt")}));
        QVERIFY(!cr->isOpen());

        // cut what Dolphin cut (only its formats): a move, then the clipboard is cleared
        write(src + QStringLiteral("/b.txt"), "b");
        auto *dolphin = new QMimeData;
        dolphin->setData(QStringLiteral("text/uri-list"), QUrl::fromLocalFile(src + QStringLiteral("/b.txt")).toEncoded() + "\r\n");
        dolphin->setData(QStringLiteral("application/x-kde-cutselection"), "1");
        QGuiApplication::clipboard()->setMimeData(dolphin);
        a.paste(dst);
        QVERIFY(waitJobs(a, changed, 3));
        QVERIFY(!QFileInfo::exists(src + QStringLiteral("/b.txt")));
        QVERIFY(QFileInfo::exists(dst + QStringLiteral("/b.txt")));
        QVERIFY(!a.clipboardHasFiles());

        // undo the move
        QVERIFY(a.canUndo());
        a.undo();
        QVERIFY(waitJobs(a, changed, 4));
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/b.txt")));
    }

    // a restore from the 回收站 page is undone by Ctrl+Z: the item goes back to the trash (Arke restore_undo.rs)
    void restoreFromTheBinIsUndone()
    {
        FileActions a(nullptr);
        QSignalSpy changed(&a, &FileActions::changed);
        const QString file = src + QStringLiteral("/restored.txt");
        write(file, "r");
        const auto t = Trash::move(file);
        QVERIFY(t.has_value());
        QVERIFY(!QFileInfo::exists(file));
        a.trashBin()->reload();
        QCOMPARE(a.trashBin()->restore({t->trashedPath}), 1);
        QVERIFY(QFileInfo::exists(file));
        QVERIFY(a.canUndo());
        const int before = int(changed.size());
        a.undo();
        QVERIFY(waitJobs(a, changed, before + 1));
        QTRY_VERIFY(!QFileInfo::exists(file));
        // leave the trash as it was for the tests after this one
        QTRY_VERIFY(!QDir(Trash::homeTrash() + QStringLiteral("/files")).entryList({QStringLiteral("restored*")}, QDir::Files).isEmpty());
        for (const QString &sub : {QStringLiteral("/files"), QStringLiteral("/info")}) {
            QDir dir(Trash::homeTrash() + sub);
            for (const QString &n : dir.entryList({QStringLiteral("restored*")}, QDir::Files))
                dir.remove(n);
        }
    }

    void renameNewTrashAndUndo()
    {
        FileActions a(nullptr);
        QSignalSpy changed(&a, &FileActions::changed);
        write(src + QStringLiteral("/r.txt"), "r");
        a.rename(src + QStringLiteral("/r.txt"), QStringLiteral("s.txt"));
        QVERIFY(waitJobs(a, changed, 1));
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/s.txt")));
        a.undo();
        QVERIFY(waitJobs(a, changed, 2));
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/r.txt")));

        QVERIFY(a.run(QStringLiteral("new/folder"), view(src, {})));
        QVERIFY(waitJobs(a, changed, 3));
        QCOMPARE(changed.at(2).at(1).toStringList(), QStringList{QStringLiteral("新建文件夹")});
        QVERIFY(changed.at(2).at(2).toBool()); // rename it in place

        QVERIFY(a.run(QStringLiteral("trash"), view(src, {src + QStringLiteral("/r.txt")})));
        QVERIFY(waitJobs(a, changed, 4));
        QVERIFY(!QFileInfo::exists(src + QStringLiteral("/r.txt")));
        QCOMPARE(names(Trash::homeTrash() + QStringLiteral("/files")), QStringList{QStringLiteral("r.txt")});
        a.undo();
        QVERIFY(waitJobs(a, changed, 5));
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/r.txt")));
    }

    // a refused rename: the box comes back holding the name typed (Arke ops/rename.rs:36-57 RenameAgain); the
    // taken-name question carries it too, for saying no (ops/taken_name.rs)
    void refusedRenameKeepsTheText()
    {
        FileActions a(nullptr);
        QSignalSpy view_(&a, &FileActions::viewRequested);
        write(src + QStringLiteral("/k.txt"), "k");
        write(src + QStringLiteral("/l.txt"), "l");
        QVERIFY(QDir(src).mkdir(QStringLiteral("dir.txt"))); // same extension: no extension question first
        a.rename(src + QStringLiteral("/k.txt"), QStringLiteral("a/b.txt"));
        QCOMPARE(view_.constLast().at(0).toString(), QStringLiteral("renameAgain"));
        QCOMPARE(view_.constLast().at(1).toStringList(), QStringList{src + QStringLiteral("/k.txt")});
        QCOMPARE(view_.constLast().at(2).toString(), QStringLiteral("a/b.txt"));
        a.rename(src + QStringLiteral("/k.txt"), QStringLiteral("dir.txt"));
        QCOMPARE(view_.constLast().at(0).toString(), QStringLiteral("renameAgain"));
        QCOMPARE(view_.constLast().at(2).toString(), QStringLiteral("dir.txt"));
        a.rename(src + QStringLiteral("/k.txt"), QStringLiteral("l.txt"));
        QCOMPARE(view_.constLast().at(0).toString(), QStringLiteral("confirmRenameTaken"));
        QCOMPARE(view_.constLast().at(1).toStringList(), (QStringList{src + QStringLiteral("/k.txt"), QStringLiteral("l.txt")}));
        QCOMPARE(view_.constLast().at(2).toString(), QStringLiteral("l (2).txt"));
    }

    // Ctrl+V with text and no files: a new .txt here, selected, undone by Ctrl+Z (ops/clipboard.rs paste_data_as_file)
    void pasteTextAsAFile()
    {
        FileActions a(nullptr);
        QSignalSpy changed(&a, &FileActions::changed);
        const QString dir = src + QStringLiteral("/pasted");
        QVERIFY(QDir(src).mkpath(QStringLiteral("pasted")));
        QMimeData text;
        text.setData(QStringLiteral("text/plain;charset=utf-8"), QByteArray("hello"));
        QVERIFY(a.pasteData(dir, &text));
        const QStringList made = QDir(dir).entryList(QDir::Files);
        QCOMPARE(made.size(), 1);
        QVERIFY(made.constFirst().startsWith(QStringLiteral("粘贴 ")) && made.constFirst().endsWith(QStringLiteral(".txt")));
        QFile f(dir + QLatin1Char('/') + made.constFirst());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("hello"));
        QCOMPARE(changed.constLast().at(1).toStringList(), made);
        QCOMPARE(a.undoText(), QStringLiteral("撤销“新建文件”"));
        QMimeData files;
        files.setUrls({QUrl::fromLocalFile(f.fileName())});
        QVERIFY(!a.pasteData(dir, &files)); // files are pasted as files
        a.undo();
        QTRY_VERIFY(QDir(dir).entryList(QDir::Files).isEmpty());
    }

    void redo()
    {
        FileActions a(nullptr);
        QSignalSpy changed(&a, &FileActions::changed);
        write(src + QStringLiteral("/u.txt"), "u");
        a.rename(src + QStringLiteral("/u.txt"), QStringLiteral("v.txt"));
        QVERIFY(waitJobs(a, changed, 1));
        QVERIFY(!a.canRedo());
        a.undo();
        QVERIFY(waitJobs(a, changed, 2));
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/u.txt")));
        QVERIFY(a.canRedo());
        QCOMPARE(a.redoText(), QStringLiteral("重做“重命名”")); // Arke menu.redo_op with op.rename
        a.redo();
        QVERIFY(waitJobs(a, changed, 3));
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/v.txt")));
        QVERIFY(!a.canRedo());
        QCOMPARE(a.undoText(), QStringLiteral("撤销“重命名”")); // undoable again, under its own name
        a.undo();
        QVERIFY(waitJobs(a, changed, 4));
        QVERIFY(a.canRedo());
        // a new job ends what could be redone
        a.create(src, true);
        QVERIFY(waitJobs(a, changed, 5));
        QVERIFY(!a.canRedo());
    }

    void batchRename()
    {
        FileActions a(nullptr);
        QSignalSpy changed(&a, &FileActions::changed);
        const QString dir = m_d.filePath(QStringLiteral("batch"));
        for (const char *n : {"IMG_1.jpg", "IMG_2.jpg", "taken.jpg"})
            write(dir + QLatin1Char('/') + QString::fromLatin1(n), n);
        const QStringList two{dir + QStringLiteral("/IMG_1.jpg"), dir + QStringLiteral("/IMG_2.jpg")};
        // no row (Arke names several from the one typed: 重命名 on the icon row); the dialog has its own key
        QVERIFY(!ids(a.menu(view(dir, two))).contains(QStringLiteral("renameMany")));
        QSignalSpy view_(&a, &FileActions::viewRequested);
        QVERIFY(a.run(QStringLiteral("renameMany"), view(dir, two)));
        QCOMPARE(view_.at(0).at(0).toString(), QStringLiteral("renameMany"));

        const QVariantMap rule{{QStringLiteral("mode"), QStringLiteral("number")}, {QStringLiteral("pattern"), QStringLiteral("旅行_##")}};
        const QVariantMap p = a.previewRename(two, rule);
        QVERIFY(p.value(QStringLiteral("runnable")).toBool());
        QCOMPARE(p.value(QStringLiteral("rows")).toList().at(1).toMap().value(QStringLiteral("newName")).toString(), QStringLiteral("旅行_02.jpg"));
        const QVariantMap clash{{QStringLiteral("mode"), QStringLiteral("replace")}, {QStringLiteral("find"), QStringLiteral("IMG_1")},
                                {QStringLiteral("replace"), QStringLiteral("taken")}};
        QCOMPARE(a.previewRename(two, clash).value(QStringLiteral("rows")).toList().at(0).toMap().value(QStringLiteral("status")).toString(),
                 QStringLiteral("exists"));
        QVERIFY(!a.renameMany(two, clash));

        QVERIFY(a.renameMany(two, rule));
        QVERIFY(waitJobs(a, changed, 1));
        QCOMPARE(names(dir), (QStringList{QStringLiteral("taken.jpg"), QStringLiteral("旅行_01.jpg"), QStringLiteral("旅行_02.jpg")}));
        QCOMPARE(changed.at(0).at(1).toStringList(), (QStringList{QStringLiteral("旅行_01.jpg"), QStringLiteral("旅行_02.jpg")}));
        a.undo(); // one undo for the whole batch
        QVERIFY(waitJobs(a, changed, 2));
        QCOMPARE(names(dir), (QStringList{QStringLiteral("IMG_1.jpg"), QStringLiteral("IMG_2.jpg"), QStringLiteral("taken.jpg")}));
    }

    void customCommands()
    {
        FileActions a(nullptr);
        a.setCommandsFile(m_d.filePath(QStringLiteral("commands.json")));
        a.setLauncher([this](const QStringList &argv, const QString &wd) {
            launched.append({argv, wd});
            return true;
        });
        launched.clear();
        const QString file = src + QStringLiteral("/c d.txt");
        write(file, "c");
        // nothing yet: no row (the toolbar's settings button opens the editor)
        QVariantList m = a.menu(view(src, {file}));
        QVERIFY(!ids(m).join(QLatin1Char(',')).contains(QLatin1String("commands")));

        QVERIFY(a.setCommands({QVariantMap{{QStringLiteral("name"), QStringLiteral("大小")}, {QStringLiteral("command"), QStringLiteral("du -sh {files}")},
                                           {QStringLiteral("targets"), QStringList{QStringLiteral("file"), QStringLiteral("multi")}}},
                               QVariantMap{{QStringLiteral("name"), QString()}, {QStringLiteral("command"), QStringLiteral("dropped")}}}));
        QCOMPARE(a.commandList().size(), 1);
        QVERIFY(QFileInfo::exists(m_d.filePath(QStringLiteral("commands.json"))));
        QCOMPARE(a.previewCommand(QStringLiteral("echo {dir}"), view(src, {file})), (QStringList{QStringLiteral("echo"), src}));
        QVERIFY(ids(a.menu(view(src, {file}))).contains(QStringLiteral("commands/0")));
        QVERIFY(a.trigger(QStringLiteral("commands/0")));
        QCOMPARE(launched.size(), 1);
        QCOMPARE(launched.at(0).first, (QStringList{QStringLiteral("du"), QStringLiteral("-sh"), file}));
        QCOMPARE(launched.at(0).second, src);
        // a chooser window answering another app neither shows nor runs them
        QVariantMap picking = view(src, {file});
        picking.insert(QStringLiteral("picking"), true);
        QVERIFY(!ids(a.menu(picking)).contains(QStringLiteral("commands/0")));
        a.run(QStringLiteral("commands/0"), picking);
        QCOMPARE(launched.size(), 1);
        // not for a folder (targets file and multi)
        a.menu(view(src, {dst}));
        QVERIFY(!a.trigger(QStringLiteral("commands/0")));
        // a new FileActions reads them back
        FileActions b(nullptr);
        b.setCommandsFile(m_d.filePath(QStringLiteral("commands.json")));
        QCOMPARE(b.commandList().constFirst().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("大小"));
    }

    // Arke's 移到新文件夹 (ops/create.rs:199-275): a free 新建文件夹 beside the items, the items in it, the folder
    // selected and renamed; one undo puts the items back and takes the folder away
    void moveToNewFolder()
    {
        FileActions a(nullptr);
        QSignalSpy changed(&a, &FileActions::changed);
        const QString dir = m_d.filePath(QStringLiteral("mnf"));
        write(dir + QStringLiteral("/x.txt"), "x");
        write(dir + QStringLiteral("/y.txt"), "y");
        QVERIFY(QDir(dir).mkdir(QStringLiteral("新建文件夹"))); // taken: the next free name
        const QStringList two{dir + QStringLiteral("/x.txt"), dir + QStringLiteral("/y.txt")};
        QVERIFY(a.run(QStringLiteral("moveToNewFolder"), view(dir, two)));
        QVERIFY(waitJobs(a, changed, 1));
        QCOMPARE(names(dir + QStringLiteral("/新建文件夹 (2)")), (QStringList{QStringLiteral("x.txt"), QStringLiteral("y.txt")}));
        QCOMPARE(changed.at(0).at(1).toStringList(), QStringList{QStringLiteral("新建文件夹 (2)")});
        QVERIFY(changed.at(0).at(2).toBool()); // renamed in place
        QCOMPARE(a.undoText(), QStringLiteral("撤销“移动”"));
        a.undo();
        QVERIFY(waitJobs(a, changed, 2));
        QCOMPARE(names(dir), (QStringList{QStringLiteral("x.txt"), QStringLiteral("y.txt"), QStringLiteral("新建文件夹")}));
        a.redo();
        QVERIFY(waitJobs(a, changed, 3));
        QCOMPARE(names(dir + QStringLiteral("/新建文件夹 (2)")), (QStringList{QStringLiteral("x.txt"), QStringLiteral("y.txt")}));
    }

    // 新建 in a folder right-clicked goes there first; a template's file keeps the template's bytes and name
    void newItems()
    {
        FileActions a(nullptr);
        QSignalSpy changed(&a, &FileActions::changed);
        QSignalSpy view_(&a, &FileActions::viewRequested);
        const QString dir = m_d.filePath(QStringLiteral("newitems"));
        QVERIFY(QDir().mkpath(dir + QStringLiteral("/in")));
        QVERIFY(a.run(QStringLiteral("newFolderIn"), view(dir, {dir + QStringLiteral("/in")})));
        QCOMPARE(view_.at(0).at(0).toString(), QStringLiteral("navigate"));
        QCOMPARE(view_.at(0).at(1).toStringList(), QStringList{dir + QStringLiteral("/in")});
        QVERIFY(waitJobs(a, changed, 1));
        QVERIFY(QFileInfo(dir + QStringLiteral("/in/新建文件夹")).isDir());
        QVERIFY(a.run(QStringLiteral("newIn/file"), view(dir, {dir + QStringLiteral("/in")})));
        QVERIFY(waitJobs(a, changed, 2));
        QVERIFY(QFileInfo(dir + QStringLiteral("/in/新建文本文档.txt")).isFile());
        QVERIFY(a.run(QStringLiteral("new/text"), view(dir, {})));
        QVERIFY(waitJobs(a, changed, 3));
        QVERIFY(QFileInfo(dir + QStringLiteral("/新建文本文档.txt")).isFile());
        QCOMPARE(a.undoText(), QStringLiteral("撤销“新建文件”"));

        const QString templ = m_d.filePath(QStringLiteral("Memo.md"));
        write(templ, "# memo\n");
        a.createFromTemplate(dir, templ);
        QVERIFY(waitJobs(a, changed, 4));
        a.createFromTemplate(dir, templ);
        QVERIFY(waitJobs(a, changed, 5));
        QFile made(dir + QStringLiteral("/Memo (2).md"));
        QVERIFY(made.open(QIODevice::ReadOnly));
        QCOMPARE(made.readAll(), QByteArray("# memo\n"));
    }

    void linkTarget()
    {
        FileActions a(nullptr);
        QSignalSpy view_(&a, &FileActions::viewRequested);
        const QString dir = m_d.filePath(QStringLiteral("links"));
        write(dir + QStringLiteral("/t/target.txt"), "t");
        QVERIFY(QFile::link(dir + QStringLiteral("/t/target.txt"), dir + QStringLiteral("/l.txt")));
        QVERIFY(a.run(QStringLiteral("goToLinkTarget"), view(dir, {dir + QStringLiteral("/l.txt")})));
        QCOMPARE(view_.at(0).at(0).toString(), QStringLiteral("reveal"));
        QCOMPARE(view_.at(0).at(1).toStringList(), QStringList{dir + QStringLiteral("/t/target.txt")});
    }

    void viewActionsComeBack()
    {
        FileActions a(nullptr);
        QSignalSpy view_(&a, &FileActions::viewRequested);
        QVERIFY(a.run(QStringLiteral("rename"), view(src, {src + QStringLiteral("/r.txt")})));
        QVERIFY(a.run(QStringLiteral("delete"), view(src, {src + QStringLiteral("/r.txt")})));
        a.menu(view(src, {}));
        QVERIFY(a.trigger(QStringLiteral("sortBy/size")));
        QCOMPARE(view_.size(), 3);
        QCOMPARE(view_.at(0).at(0).toString(), QStringLiteral("rename"));
        QCOMPARE(view_.at(1).at(0).toString(), QStringLiteral("confirmDelete"));
        QCOMPARE(view_.at(2).at(2).toString(), QStringLiteral("size"));
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/r.txt"))); // delete waits for the confirmation

        const QVariantMap p = a.properties({src + QStringLiteral("/r.txt")});
        QCOMPARE(p.value(QStringLiteral("name")).toString(), QStringLiteral("r.txt"));
        QVERIFY(p.value(QStringLiteral("permissions")).toString().startsWith(QLatin1Char('-')));
        QSignalSpy measured(&a, &FileActions::propertiesMeasured);
        a.properties({src});
        QVERIFY(measured.wait(5000));
        QVERIFY(measured.at(0).at(1).toInt() >= 1);
    }
};

QTEST_MAIN(TstFileActions)
#include "tst_fileactions.moc"
