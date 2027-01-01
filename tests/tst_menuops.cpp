// The menu and file-operation pieces ported from Arke, each on its own: KDE service menus (platform/linux/
// file_actions.rs), batch names (explorer/ops/batch_names.rs tests), the undo history (ops/undo.rs), the operation
// queue (op_queue.rs), the conflict dialog's state (conflicts.rs, conflict_dialog.rs), the menu layout and access keys
#include "BatchRename.h"
#include "ConflictResolver.h"
#include "DropPolicy.h"
#include "FileClipboard.h"
#include "FileOpsQueue.h"
#include "MenuAccess.h"
#include "MenuLayout.h"
#include "ServiceMenus.h"
#include "TrashBin.h"
#include "UndoStack.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace erabu;

namespace {

// Arke batch_names.rs tests' named(): "c/" is a folder
QStringList named(const QString &stem, const QStringList &items, const QStringList &others)
{
    QList<QPair<QString, bool>> list;
    for (const QString &i : items)
        list.append({i.endsWith(QLatin1Char('/')) ? i.chopped(1) : i, i.endsWith(QLatin1Char('/'))});
    return arkeBatchNames(stem, list, others);
}

const char kImages[] = R"([Desktop Entry]
Type=Service
MimeType=image/*;
X-KDE-Submenu=Images
X-KDE-Submenu[zh_CN]=图片
Actions=rotate;_SEPARATOR_;hidden;

[Desktop Action rotate]
Name=Rotate
Name[zh_CN]=旋转
Icon=object-rotate-right
Exec=rotate --right %F

[Desktop Action hidden]
Name=Hidden
Exec=x %f
NoDisplay=true
)";

const char kFolders[] = R"([Desktop Entry]
Type=Service
MimeType=inode/directory;
X-KDE-MaxNumberOfUrls=1
Actions=term

[Desktop Action term]
Name=Terminal here
Exec=konsole --workdir %f
Terminal=false
)";

QStringList lineage(const ServiceMenus::Item &i)
{
    if (i.isDir)
        return {QStringLiteral("inode/directory")};
    if (i.path.endsWith(QLatin1String(".png")))
        return {QStringLiteral("image/png"), QStringLiteral("application/octet-stream")};
    return {QStringLiteral("text/plain"), QStringLiteral("application/octet-stream")};
}

} // namespace

class TstMenuOps : public QObject
{
    Q_OBJECT
private slots:
    // paste_data.rs / platform linux/clipboard.rs: a picture first, then text; the name after the date and time
    void pasteDataAsAFile()
    {
        QVERIFY(!offersPasteData({QStringLiteral("text/uri-list")}));
        QVERIFY(offersPasteData({QStringLiteral("UTF8_STRING")}));
        QVERIFY(offersPasteData({QStringLiteral("image/png")}));
        const QByteArray png = QByteArray("\x89PNG\r\n\x1a\nxxxxIEND", 16) + QByteArray("\xae\x42\x60\x82", 4) + QByteArray("junk");
        const auto read = [png](const QString &f) {
            return f == QLatin1String("image/png") ? png : f == QLatin1String("text/plain") ? QByteArray("你好") : QByteArray();
        };
        auto got = readPasteData({QStringLiteral("text/plain"), QStringLiteral("image/png")}, read);
        QVERIFY(got);
        QCOMPARE(got->ext, QStringLiteral("png"));
        QCOMPARE(got->bytes, png.left(20)); // cut after IEND and its checksum
        got = readPasteData({QStringLiteral("text/plain")}, read);
        QVERIFY(got);
        QCOMPARE(got->ext, QStringLiteral("txt"));
        QCOMPARE(QString::fromUtf8(got->bytes), QStringLiteral("你好"));
        QVERIFY(!readPasteData({QStringLiteral("UTF8_STRING")}, read)); // empty text pastes nothing
        QCOMPARE(trimPng("no chunk"), QByteArray("no chunk"));
        const QDateTime when(QDate(2026, 12, 6), QTime(15, 30, 12));
        QCOMPARE(pastedFileName(QStringLiteral("粘贴"), when, QStringLiteral("txt"), {}), QStringLiteral("粘贴 2026-12-06 153012.txt"));
        QCOMPARE(pastedFileName(QStringLiteral("Pasted"), when, QStringLiteral("png"), {QStringLiteral("pasted 2026-12-06 153012.png")}),
                 QStringLiteral("Pasted 2026-12-06 153012 (2).png"));
    }

    void batchNamesAsFileExplorer()
    {
        QCOMPARE(named(QStringLiteral("x"), {QStringLiteral("a.txt"), QStringLiteral("b.docx"), QStringLiteral("c.png")}, {}),
                 (QStringList{QStringLiteral("x.txt"), QStringLiteral("x.docx"), QStringLiteral("x.png")}));
        QCOMPARE(named(QStringLiteral("x"), {QStringLiteral("a.txt"), QStringLiteral("b.docx"), QStringLiteral("c.txt"), QStringLiteral("d.png")}, {}),
                 (QStringList{QStringLiteral("x (1).txt"), QStringLiteral("x (1).docx"), QStringLiteral("x (2).txt"), QStringLiteral("x (1).png")}));
        QCOMPARE(named(QStringLiteral("new"), {QStringLiteral("a.dat"), QStringLiteral("b.dat")}, {QStringLiteral("NEW (1).dat"), QStringLiteral("new (1).txt")}),
                 (QStringList{QStringLiteral("new (2).dat"), QStringLiteral("new (3).dat")}));
        QCOMPARE(named(QStringLiteral("new"), {QStringLiteral("a.jpg"), QStringLiteral("b.png"), QStringLiteral("c/")},
                       {QStringLiteral("new.jpg"), QStringLiteral("new (2).jpg")}),
                 (QStringList{QStringLiteral("new (3).jpg"), QStringLiteral("new.png"), QStringLiteral("new")}));
    }

    void serviceMenuLocaleKeys()
    {
        QCOMPARE(ServiceMenus::localeKeys(QStringLiteral("zh_CN.UTF-8")), (QStringList{QStringLiteral("zh_CN"), QStringLiteral("zh")}));
        QCOMPARE(ServiceMenus::localeKeys(QStringLiteral("sr_RS@latin")),
                 (QStringList{QStringLiteral("sr_RS@latin"), QStringLiteral("sr_RS"), QStringLiteral("sr@latin"), QStringLiteral("sr")}));
        QVERIFY(ServiceMenus::localeKeys(QStringLiteral("C")).isEmpty());
    }

    void serviceMenuTypes()
    {
        const ServiceMenus::Item file{QStringLiteral("/a.png"), false}, dir{QStringLiteral("/d"), true};
        QVERIFY(ServiceMenus::typeMatches(QStringLiteral("all/all"), dir, {}));
        QVERIFY(!ServiceMenus::typeMatches(QStringLiteral("all/allfiles"), dir, {}));
        QVERIFY(ServiceMenus::typeMatches(QStringLiteral("all/allfiles"), file, {}));
        QVERIFY(ServiceMenus::typeMatches(QStringLiteral("image/*"), file, lineage(file)));
        QVERIFY(ServiceMenus::typeMatches(QStringLiteral("application/octet-stream"), file, lineage(file)));
        QVERIFY(!ServiceMenus::typeMatches(QStringLiteral("text/*"), file, lineage(file)));
    }

    void serviceMenuRows()
    {
        ServiceMenus m;
        const QStringList zh{QStringLiteral("zh_CN"), QStringLiteral("zh")};
        QVERIFY(m.add(QString::fromUtf8(kImages), QStringLiteral("/s/images.desktop"), zh, {}));
        QVERIFY(m.add(QString::fromUtf8(kFolders), QStringLiteral("/s/folders.desktop"), zh, {}));
        // hidden, not a service, a TryExec not installed, nothing to run: not read
        QVERIFY(!m.add(QStringLiteral("[Desktop Entry]\nType=Service\nHidden=true\nActions=a\n[Desktop Action a]\nName=A\nExec=a\n"), {}, zh, {}));
        QVERIFY(!m.add(QStringLiteral("[Desktop Entry]\nType=Application\nActions=a\n[Desktop Action a]\nName=A\nExec=a\n"), {}, zh, {}));
        QVERIFY(!m.add(QStringLiteral("[Desktop Entry]\nType=Service\nTryExec=nope\nActions=a\n[Desktop Action a]\nName=A\nExec=a\n"), {}, zh,
                       [](const QString &) { return false; }));

        // two pictures: the images submenu with 旋转 (the hidden action and the line at its end gone)
        const QList<ServiceMenus::Item> pics{{QStringLiteral("/p/a.png"), false}, {QStringLiteral("/p/b.png"), false}};
        QList<ServiceMenus::Row> rows = m.rows(pics, QStringLiteral("/p"), lineage);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows[0].kind, ServiceMenus::Row::Submenu);
        QCOMPARE(rows[0].label, QStringLiteral("图片"));
        QCOMPARE(rows[0].children.size(), 1);
        const ServiceMenus::Row &rotate = rows[0].children[0];
        QCOMPARE(rotate.label, QStringLiteral("旋转"));
        QCOMPARE(rotate.icon, QStringLiteral("object-rotate-right"));
        QCOMPARE(rotate.launches.size(), 1);
        QCOMPARE(rotate.launches[0].argv, (QStringList{QStringLiteral("rotate"), QStringLiteral("--right"), QStringLiteral("/p/a.png"), QStringLiteral("/p/b.png")}));
        QCOMPARE(rotate.launches[0].dir, QStringLiteral("/p"));

        // a text file: nothing; a picture and a text file: nothing (every item must fit)
        QVERIFY(m.rows({{QStringLiteral("/p/a.txt"), false}}, QStringLiteral("/p"), lineage).isEmpty());
        QVERIFY(m.rows({{QStringLiteral("/p/a.png"), false}, {QStringLiteral("/p/a.txt"), false}}, QStringLiteral("/p"), lineage).isEmpty());

        // the empty space: the folder's menus, for the folder; two folders: past X-KDE-MaxNumberOfUrls
        rows = m.rows({}, QStringLiteral("/p"), lineage);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows[0].label, QStringLiteral("Terminal here"));
        QCOMPARE(rows[0].launches[0].argv, (QStringList{QStringLiteral("konsole"), QStringLiteral("--workdir"), QStringLiteral("/p")}));
        QVERIFY(m.rows({{QStringLiteral("/a"), true}, {QStringLiteral("/b"), true}}, QStringLiteral("/"), lineage).isEmpty());
    }

    void serviceMenuProbes()
    {
        ServiceMenus m;
        QVERIFY(m.add(QStringLiteral("[Desktop Entry]\nType=Service\nMimeType=all/all;\nX-KDE-ShowIfRunning=org.kde.x\nActions=a\n"
                                     "[Desktop Action a]\nName=A\nExec=a %U\n"), {}, {}, {}));
        const QList<ServiceMenus::Item> one{{QStringLiteral("/f"), false}};
        ServiceMenus::Probes no{[](const QString &) { return false; }, {}};
        ServiceMenus::Probes yes{[](const QString &n) { return n == QLatin1String("org.kde.x"); }, {}};
        QVERIFY(m.rows(one, QStringLiteral("/"), lineage, no).isEmpty());
        QCOMPARE(m.rows(one, QStringLiteral("/"), lineage, yes).size(), 1);
        // assumed when nothing asks
        QCOMPARE(m.rows(one, QStringLiteral("/"), lineage).size(), 1);
    }

    void serviceMenusReadFromFolders()
    {
        QTemporaryDir home, sys;
        QDir().mkpath(home.path() + QStringLiteral("/kio/servicemenus"));
        QDir().mkpath(sys.path() + QStringLiteral("/kio/servicemenus"));
        const auto write = [](const QString &path, const QByteArray &data, bool exec) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
            f.close();
            if (exec)
                f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        };
        write(sys.path() + QStringLiteral("/kio/servicemenus/folders.desktop"), kFolders, false);
        // the user's own counts only when executable (Plasma's rule)
        write(home.path() + QStringLiteral("/kio/servicemenus/images.desktop"), kImages, false);
        ServiceMenus m = ServiceMenus::read({home.path(), sys.path()}, home.path(), {}, {});
        QVERIFY(m.rows({{QStringLiteral("/a.png"), false}}, QStringLiteral("/"), lineage).isEmpty());
        QCOMPARE(m.rows({}, QStringLiteral("/"), lineage).size(), 1);
        write(home.path() + QStringLiteral("/kio/servicemenus/images.desktop"), kImages, true);
        m = ServiceMenus::read({home.path(), sys.path()}, home.path(), {}, {});
        QCOMPARE(m.rows({{QStringLiteral("/a.png"), false}}, QStringLiteral("/"), lineage).size(), 1);
    }

    void tidyDropsStrayLines()
    {
        using Row = ServiceMenus::Row;
        const Row line{.kind = Row::Separator};
        const Row a{.kind = Row::Action, .label = QStringLiteral("a")};
        QCOMPARE(ServiceMenus::tidy({line, a, line, line, a, line}), (QList<Row>{a, line, a}));
    }

    void undoHistory()
    {
        UndoStack h;
        QCOMPARE(h.size(), 0);
        const quint64 a = h.push(QStringLiteral("复制"), {UndoOp{UndoOp::Remove, QStringLiteral("/x")}});
        const quint64 b = h.push(QStringLiteral("移动"), {UndoOp{UndoOp::MoveBack, QStringLiteral("/y"), QStringLiteral("/z")}});
        QVERIFY(a != b);
        QCOMPARE(h.size(), 2);
        QVERIFY(h.has(a));
        UndoStack::Entry e;
        QCOMPARE(h.take(a, &e), UndoStack::Outcome::Done);
        QCOMPARE(e.verb, QStringLiteral("复制"));
        QVERIFY(!h.has(a));
        QVERIFY(h.has(b));
        h.pushRedo(e.verb, e.ops);
        QCOMPARE(h.redoSize(), 1);
        // a new operation clears what can be redone
        h.push(QStringLiteral("重命名"), {});
        QCOMPARE(h.redoSize(), 0);
    }

    void queuePauseHoldsWaiting()
    {
        FileOpsQueue q;
        q.setSerialize(true);
        QSignalSpy started(&q, &FileOpsQueue::started);
        q.setPaused(true);
        FileOpsQueue::Claim c{{QStringLiteral("dev1")}, {QStringLiteral("/a")}, FileOpsQueue::Load::Heavy};
        const quint64 t = q.enter(c);
        QVERIFY(t != 0);
        QTest::qWait(50);
        QCOMPARE(started.size(), 0);
        q.setPaused(false);
        QTRY_COMPARE(started.size(), 1);
        QCOMPARE(started.at(0).at(0).toULongLong(), t);
        q.leave(t);
    }

    void queuePathsMeet()
    {
        QVERIFY(FileOpsQueue::meets({QStringLiteral("/a")}, {QStringLiteral("/a/b")}));
        QVERIFY(!FileOpsQueue::meets({QStringLiteral("/a")}, {QStringLiteral("/ab")}));
    }

    void conflictChoices()
    {
        ConflictResolver r;
        Conflict file, dir;
        file.source = QStringLiteral("/s/a.txt");
        file.target = QStringLiteral("/d/a.txt");
        file.rel = QStringLiteral("a.txt");
        file.incoming.known = file.existing.known = true;
        dir = file;
        dir.source = QStringLiteral("/s/b");
        dir.target = QStringLiteral("/d/b");
        dir.rel = QStringLiteral("b");
        dir.existing.dir = true;
        QVERIFY(file.allowsReplace());
        QVERIFY(!dir.allowsReplace());
        QSignalSpy answered(&r, &ConflictResolver::answered);
        r.ask(7, QStringLiteral("/d"), {file, dir});
        QVERIFY(r.isOpen());
        QCOMPARE(r.rowCount(), 2);
        // 全部替换: the folder keeps its own choice
        r.chooseAll(ConflictResolver::Replace);
        QCOMPARE(r.data(r.index(0), ConflictResolver::ChoiceRole).toInt(), int(ConflictResolver::Replace));
        QCOMPARE(r.data(r.index(1), ConflictResolver::ChoiceRole).toInt(), int(ConflictResolver::KeepBoth));
        r.choose(1, ConflictResolver::Replace); // not allowed: not taken
        QCOMPARE(r.data(r.index(1), ConflictResolver::ChoiceRole).toInt(), int(ConflictResolver::KeepBoth));
        r.choose(1, ConflictResolver::Skip);
        r.moveCursor(5);
        QCOMPARE(r.cursor(), 1);
        r.proceed();
        QCOMPARE(answered.size(), 1);
        QCOMPARE(answered.at(0).at(0).toULongLong(), quint64(7));
        QVERIFY(answered.at(0).at(1).toBool());
        QVERIFY(!r.isOpen());
    }

    void dropPolicy()
    {
        using namespace drop;
        Input in;
        // no key: a move on one volume, a copy across; DragDefault::Copy copies
        QCOMPARE(decide(in).op, Op::Transfer);
        QCOMPARE(decide(in).transfer, Transfer::Move);
        in.sameVolume = false;
        QCOMPARE(decide(in).transfer, Transfer::Copy);
        in.sameVolume = true;
        in.dragDefault = DragDefault::Copy;
        QCOMPARE(decide(in).transfer, Transfer::Copy);
        in.keys.shift = true; // Shift still moves
        QCOMPARE(decide(in).transfer, Transfer::Move);
        in = {};
        in.keys.ctrl = true;
        QCOMPARE(decide(in).transfer, Transfer::Copy);
        in.keys.shift = true;
        QCOMPARE(decide(in).transfer, Transfer::Link);
        // Alt asks: the plain drop first
        in = {};
        in.keys.alt = true;
        Decision d = decide(in);
        QCOMPARE(d.op, Op::Ask);
        QCOMPARE(d.offers, (QStringList{QStringLiteral("move"), QStringLiteral("copy"), QStringLiteral("link")}));
        in.sameVolume = false;
        QCOMPARE(decide(in).offers.constFirst(), QStringLiteral("copy"));
        // the items' own folder: nothing, Ctrl copies beside them, Alt offers copy and link
        in = {};
        in.here = true;
        QCOMPARE(decide(in).op, Op::Nothing);
        in.keys.shift = true;
        QCOMPARE(decide(in).op, Op::Nothing);
        in.keys = {true, false, false};
        QCOMPARE(decide(in).transfer, Transfer::Copy);
        in.keys = {false, false, true};
        QCOMPARE(decide(in).offers, (QStringList{QStringLiteral("copy"), QStringLiteral("link")}));
        // into a dragged folder: nothing
        in = {};
        in.useful = false;
        QVERIFY(!decide(in).accepts);
        // only copies allowed: a copy whatever the keys
        in = {};
        in.allowed = {true, false, false};
        in.keys.shift = true;
        QCOMPARE(decide(in).transfer, Transfer::Copy);
        // the trash: recycle, Shift deletes, Alt asks with what the drop would do first
        in = {};
        in.target = Target::Trash;
        QCOMPARE(decide(in).op, Op::Recycle);
        in.keys.shift = true;
        QCOMPARE(decide(in).op, Op::DeletePermanently);
        in.keys.alt = true;
        QCOMPARE(decide(in).offers, (QStringList{QStringLiteral("delete"), QStringLiteral("recycle")}));
        in.onDisk = false;
        QVERIFY(!decide(in).accepts);
        // a program: opened with it
        in = {};
        in.target = Target::Program;
        in.keys.alt = true;
        QCOMPARE(decide(in).op, Op::OpenWith);
    }

    void trashInfo()
    {
        QString path;
        QDateTime when;
        QVERIFY(TrashBin::parseInfo("[Trash Info]\nPath=/home/u/a%20b.txt\nDeletionDate=2027-01-01T10:00:00\n", {}, &path, &when));
        QCOMPARE(path, QStringLiteral("/home/u/a b.txt"));
        QCOMPARE(when, QDateTime(QDate(2027, 1, 1), QTime(10, 0)));
        // a mount's trash: relative to its top directory
        QVERIFY(TrashBin::parseInfo("[Trash Info]\nPath=docs/x\n", QStringLiteral("/mnt/d"), &path, &when));
        QCOMPARE(path, QStringLiteral("/mnt/d/docs/x"));
        QVERIFY(!TrashBin::parseInfo("[Other]\nPath=/x\n", {}, &path, &when));
    }

    void trashBinListsRestoresAndPurges()
    {
        QTemporaryDir root;
        const QString trash = root.path() + QStringLiteral("/Trash"), home = root.path() + QStringLiteral("/home");
        QDir().mkpath(trash + QStringLiteral("/files"));
        QDir().mkpath(trash + QStringLiteral("/info"));
        QDir().mkpath(home);
        const auto put = [&](const QString &name, const QString &date) {
            QFile f(trash + QStringLiteral("/files/") + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("12345");
            f.close();
            QFile i(trash + QStringLiteral("/info/") + name + QStringLiteral(".trashinfo"));
            QVERIFY(i.open(QIODevice::WriteOnly));
            i.write("[Trash Info]\nPath=" + (home + QLatin1Char('/') + name).toUtf8() + "\nDeletionDate=" + date.toLatin1() + "\n");
        };
        put(QStringLiteral("a.txt"), QStringLiteral("2027-01-01T09:00:00"));
        put(QStringLiteral("b.txt"), QStringLiteral("2027-01-01T10:00:00"));
        TrashBin bin;
        bin.setTrashDirs({trash});
        bin.reload();
        QCOMPARE(bin.rowCount(), 2);
        // newest first
        QCOMPARE(bin.data(bin.index(0), TrashBin::NameRole).toString(), QStringLiteral("b.txt"));
        QCOMPARE(bin.data(bin.index(0), TrashBin::FromRole).toString(), home);
        QCOMPARE(bin.data(bin.index(0), TrashBin::SizeRole).toLongLong(), 5);
        bin.sortBy(QStringLiteral("name"));
        QCOMPARE(bin.data(bin.index(0), TrashBin::NameRole).toString(), QStringLiteral("a.txt"));
        bin.setFilter(QStringLiteral("B.T"));
        QCOMPARE(bin.rowCount(), 1);
        bin.setFilter({});
        QSignalSpy restored(&bin, &TrashBin::restored);
        QCOMPARE(bin.restore(bin.pathsOf({0})), 1);
        QVERIFY(QFileInfo::exists(home + QStringLiteral("/a.txt")));
        // restore_undo.rs: it was new where it went, so Ctrl+Z can send it back
        QCOMPARE(restored.size(), 1);
        QCOMPARE(restored.constFirst().at(0).toStringList(), QStringList{home + QStringLiteral("/a.txt")});
        QVERIFY(restored.constFirst().at(1).toBool());
        QCOMPARE(bin.rowCount(), 1);
        QCOMPARE(bin.empty(), 1);
        QCOMPARE(bin.rowCount(), 0);
        QVERIFY(QDir(trash + QStringLiteral("/files")).isEmpty());
        QVERIFY(QDir(trash + QStringLiteral("/info")).isEmpty());
    }

    void menuLayoutHasMoreOptions()
    {
        QVERIFY(menulayout::defaultLayout().contains(QStringLiteral("more_options")));
    }

    void accessKeyPlace()
    {
        // written after the text when `after` (Chinese: "(X)")
        QCOMPARE(accessPosition(QLatin1Char('O'), QStringLiteral("Open"), {}, true), -1);
        QCOMPARE(accessPosition(QLatin1Char('p'), QStringLiteral("Open"), {}, false), 1);
    }
};

QTEST_GUILESS_MAIN(TstMenuOps)
#include "tst_menuops.moc"
