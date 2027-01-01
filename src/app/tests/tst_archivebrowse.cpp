// Browsing into an archive on the real engine: a zip opens as a folder, its folders walk in and out, a file opens
// from the cache, Space previews it, the name encoding switches, the archive menu extracts, and picking (the
// portal) still returns the archive instead of walking in
#include "ArchiveMenu.h"
#include "ArchiveTasks.h"
#include "EngineTask.h"
#include "FileActions.h"
#include "Picker.h"
#include "archive/ArchiveEngine.h"

#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <type_traits>

using namespace erabu;

// QML builds a singleton with a public default constructor itself and calls create() (main()'s instance) only when
// there is none: a default-constructible FileActions gave the window a menu without the archive rows. tst_selftest
// checks the same through the running app's QML
static_assert(!std::is_default_constructible_v<FileActions>, "QML would build its own FileActions without the archive rows");
static_assert(!std::is_default_constructible_v<Picker> && !std::is_default_constructible_v<ArchiveTasks>);

namespace {

quint32 crc32(const QByteArray &data)
{
    quint32 c = 0xffffffffu;
    for (const char ch : data) {
        c ^= quint8(ch);
        for (int k = 0; k < 8; ++k)
            c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// a stored (uncompressed) zip; utf8 sets the UTF-8 name flag, else the names are written as given bytes
void writeZip(const QString &path, const QList<QPair<QByteArray, QByteArray>> &files, bool utf8)
{
    QByteArray out, central;
    QDataStream o(&out, QIODevice::WriteOnly), c(&central, QIODevice::WriteOnly);
    o.setByteOrder(QDataStream::LittleEndian);
    c.setByteOrder(QDataStream::LittleEndian);
    const quint16 flags = utf8 ? 0x0800 : 0;
    for (const auto &[name, data] : files) {
        const quint32 offset = quint32(out.size());
        const quint32 crc = crc32(data);
        o << quint32(0x04034b50) << quint16(20) << flags << quint16(0) << quint16(0) << quint16(0x5c21) << crc
          << quint32(data.size()) << quint32(data.size()) << quint16(name.size()) << quint16(0);
        o.writeRawData(name.constData(), int(name.size()));
        o.writeRawData(data.constData(), int(data.size()));
        c << quint32(0x02014b50) << quint16(20) << quint16(20) << flags << quint16(0) << quint16(0) << quint16(0x5c21)
          << crc << quint32(data.size()) << quint32(data.size()) << quint16(name.size()) << quint16(0) << quint16(0)
          << quint16(0) << quint16(0) << quint32(name.endsWith('/') ? 0x10 : 0) << offset;
        c.writeRawData(name.constData(), int(name.size()));
    }
    const quint32 cdOffset = quint32(out.size());
    o.writeRawData(central.constData(), int(central.size()));
    o << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(files.size()) << quint16(files.size())
      << quint32(central.size()) << cdOffset << quint16(0);
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(out);
}

QStringList names(FolderModel *m)
{
    QStringList out;
    for (int i = 0; i < m->rowCount(); ++i)
        out.append(m->get(i).value(QStringLiteral("name")).toString());
    return out;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class TstArchiveBrowse : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_zip;
    QString m_sjis;

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CACHE_HOME", QFile::encodeName(m_dir.filePath(QStringLiteral("cache"))));
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_dir.filePath(QStringLiteral("data"))));
        qputenv("XDG_STATE_HOME", QFile::encodeName(m_dir.filePath(QStringLiteral("state"))));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_dir.filePath(QStringLiteral("config"))));
        m_zip = m_dir.filePath(QStringLiteral("game.zip"));
        writeZip(m_zip,
                 {{"CG/", {}}, {"CG/a.txt", "cg text"}, {"readme.txt", "hello archive\n"}, {"文本/说明.txt", "中文说明"}},
                 true);
        m_sjis = m_dir.filePath(QStringLiteral("sjis.zip"));
        writeZip(m_sjis, {{QByteArray("\x83\x51\x81\x5b\x83\x80/save.txt"), "save"}}, false); // ゲーム/ in CP932, no UTF-8 flag
    }

    // a double click goes in unless another program is the default for the type; the switch has it always go in
    // (Arke explorer/enter.rs opens_here)
    void doubleClickFollowsTheDefaultProgram()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views-default.json")));
        QStringList handed;
        picker.setOpener([&handed](const QUrl &u) { handed.append(u.toLocalFile()); return true; });
        std::optional<DesktopApp> app;
        picker.setDefaultApp([&app](const QString &) { return app; });
        picker.browse(m_dir.path());

        app = DesktopApp{.id = QStringLiteral("org.kde.ark.desktop"), .mimeTypes = {QStringLiteral("application/zip")}};
        QCOMPARE(picker.accept({m_zip}), QStringLiteral("opened"));
        QCOMPARE(handed, QStringList{m_zip});
        QCOMPARE(picker.folder(), m_dir.path());

        picker.setArchivesAsFolders(true);
        QCOMPARE(picker.accept({m_zip}), QStringLiteral("navigated"));
        picker.setArchivesAsFolders(false);
        picker.navigate(m_dir.path());

        for (const DesktopApp &goesIn : {DesktopApp{.id = QStringLiteral("hx-erabu.desktop")},
                                         DesktopApp{.id = QStringLiteral("org.kde.dolphin.desktop"), .mimeTypes = {QStringLiteral("inode/directory")}}}) {
            app = goesIn;
            QCOMPARE(picker.accept({m_zip}), QStringLiteral("navigated"));
            picker.navigate(m_dir.path());
        }
        app.reset(); // no program at all
        QCOMPARE(picker.accept({m_zip}), QStringLiteral("navigated"));
        QCOMPARE(handed.size(), 1);
        // the switch is kept
        picker.setArchivesAsFolders(true);
        QVERIFY(Picker(m_dir.filePath(QStringLiteral("views-default.json"))).archivesAsFolders());
    }

    // hx-erabu /d/game.zip/CG (Arke open_request.rs into_archive): the window opens in the folder inside
    void aPathThroughAnArchiveGoesIn()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views-through.json")));
        picker.browse(m_zip + QStringLiteral("/CG"));
        QCOMPARE(picker.folder(), m_zip + QStringLiteral("/CG"));
        QTRY_COMPARE(names(picker.files()), QStringList{QStringLiteral("a.txt")});
    }

    void walksInAndOut()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        picker.setDefaultApp({}); // whatever this machine opens zips with
        picker.browse(m_dir.path());
        QCOMPARE(picker.accept({m_zip}), QStringLiteral("navigated"));
        QCOMPARE(picker.folder(), m_zip);
        QVERIFY(picker.archive()->active());
        QTRY_COMPARE(names(picker.files()), (QStringList{QStringLiteral("CG"), QStringLiteral("文本"), QStringLiteral("readme.txt")}));
        QTRY_VERIFY(!picker.files()->loading());
        QVERIFY(!picker.archive()->encrypted());

        QCOMPARE(picker.accept({m_zip + QStringLiteral("/CG")}), QStringLiteral("navigated"));
        QCOMPARE(picker.folder(), m_zip + QStringLiteral("/CG"));
        QTRY_COMPARE(names(picker.files()), QStringList{QStringLiteral("a.txt")});

        picker.up();
        QCOMPARE(picker.folder(), m_zip);
        QTRY_COMPARE(picker.files()->rowCount(), 3);
        picker.up();
        QCOMPARE(picker.folder(), m_dir.path());
        QVERIFY(!picker.archive()->active());
        QTRY_VERIFY(names(picker.files()).contains(QStringLiteral("game.zip")));

        picker.back(); // history goes back into the archive
        QCOMPARE(picker.folder(), m_zip);
        QVERIFY(picker.archive()->active());
        picker.reject();
        QVERIFY(!picker.archive()->active());
    }

    // the side buttons walk the same history through an archive's folders and out of it
    void sideButtonsWalkThroughArchives()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        QQuickWindow window;
        window.resize(200, 200);
        picker.setWindow(&window);
        picker.browse(m_dir.path());
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        picker.navigate(m_zip);
        picker.navigate(m_zip + QStringLiteral("/CG"));
        QTRY_COMPARE(names(picker.files()), QStringList{QStringLiteral("a.txt")});
        const QPoint at(100, 100);

        QTest::mouseClick(&window, Qt::BackButton, {}, at);
        QCOMPARE(picker.folder(), m_zip);
        QVERIFY(picker.archive()->active());
        QTRY_COMPARE(picker.files()->rowCount(), 3);
        QTest::mouseClick(&window, Qt::BackButton, {}, at);
        QCOMPARE(picker.folder(), m_dir.path());
        QVERIFY(!picker.archive()->active());
        QVERIFY(!picker.canBack());

        QTest::mouseClick(&window, Qt::ForwardButton, {}, at);
        QCOMPARE(picker.folder(), m_zip);
        QVERIFY(picker.archive()->active());
        QTest::mouseClick(&window, Qt::ForwardButton, {}, at);
        QCOMPARE(picker.folder(), m_zip + QStringLiteral("/CG"));
        QTRY_COMPARE(names(picker.files()), QStringList{QStringLiteral("a.txt")});
        QVERIFY(!picker.canForward());
        picker.reject();
    }

    void opensAndPreviewsFromTheCache()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        QList<QUrl> opened;
        picker.setOpener([&](const QUrl &u) { opened.append(u); return true; });
        picker.browse(m_zip); // a file given to the window: an archive opens as a folder
        QCOMPARE(picker.folder(), m_zip);
        QTRY_COMPARE(picker.files()->rowCount(), 3);

        QCOMPARE(picker.accept({m_zip + QStringLiteral("/readme.txt")}), QStringLiteral("opened"));
        QTRY_COMPARE(opened.size(), 1);
        QVERIFY(opened.first().toLocalFile().endsWith(QLatin1String("/readme.txt")));
        QVERIFY(opened.first().toLocalFile().startsWith(m_dir.filePath(QStringLiteral("cache/hx-erabu/archive/"))));
        QCOMPARE(readAll(opened.first().toLocalFile()), QByteArray("hello archive\n"));

        QSignalSpy ready(picker.archive(), &ArchiveBrowser::previewReady);
        picker.archive()->preview(m_zip + QStringLiteral("/文本/说明.txt"));
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.at(0).at(0).toString(), m_zip + QStringLiteral("/文本/说明.txt"));
        QCOMPARE(ArchiveBrowser::readText(ready.at(0).at(1).toString()), QStringLiteral("中文说明"));
        picker.reject();
    }

    void nameEncodingSwitches()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        picker.browse(m_dir.path());
        picker.navigate(m_sjis);
        QTRY_COMPARE(picker.files()->rowCount(), 1);
        QTRY_VERIFY(picker.archive()->encodingApplies());
        QTRY_VERIFY(!picker.archive()->detectedEncoding().isEmpty()); // Result::encoding: what 自动识别 chose
        picker.archive()->setEncoding(QStringLiteral("CP932"));
        QTRY_COMPARE(names(picker.files()), QStringList{QStringLiteral("ゲーム")});
        picker.reject();
    }

    void menuExtracts()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        ArchiveTasks tasks(makeEngineTask);
        picker.archive()->setTasks(&tasks);
        MenuRegistry menu;
        DetectCache detect(2000); // the test waits for the read; the app gives it a few ms
        addArchiveActions(menu, detect);
        picker.browse(m_dir.path());

        const auto context = [&](const QStringList &paths, const QString &folder) {
            static const QMimeDatabase db;
            MenuContext c;
            c.folder = folder;
            c.inArchive = picker.archive()->contains(folder);
            for (const QString &p : paths) {
                // as FileActions::contextFor: inside the archive the browser knows the folders
                const QFileInfo fi(p);
                const bool dir = c.inArchive ? picker.archive()->isFolder(p) : fi.isDir();
                c.items.append({p, dir ? QStringLiteral("inode/directory") : db.mimeTypeForFile(fi).name(), dir});
            }
            c.target = MenuContext::targetFor(c.items);
            return c;
        };
        const auto ids = [&](const MenuContext &c) {
            QStringList out;
            for (const MenuEntry &e : menu.build(c))
                if (!e.separator)
                    out.append(e.id);
            return out;
        };
        // Arke's order and words (explorer/menu/build.rs): 作为文件夹打开 with 打开, 解压到“X/”, 解压到当前文件夹; then ours
        const QStringList onDisk{QStringLiteral("archive.open"), QStringLiteral("archive.extractSubdir"), QStringLiteral("archive.extractHere"),
                                 QStringLiteral("archive.extractTo")};
        QCOMPARE(ids(context({m_zip}, m_dir.path())), onDisk);
        QCOMPARE(menu.build(context({m_zip}, m_dir.path())).at(0).text, QStringLiteral("作为文件夹打开"));
        // the extract rows in a group of their own, after a line
        const QList<MenuEntry> built = menu.build(context({m_zip}, m_dir.path()));
        const auto row = std::find_if(built.cbegin(), built.cend(), [](const MenuEntry &e) { return e.id == QLatin1String("archive.extractSubdir"); });
        QVERIFY(row != built.cend());
        QCOMPARE(row->text, QStringLiteral("解压到“game/”"));
        QVERIFY(built.at(1).separator); // between 作为文件夹打开 and the extract rows
        QVERIFY(ids(context({m_dir.filePath(QStringLiteral("views.json"))}, m_dir.path())).isEmpty());
        QVERIFY(ids(context({}, m_dir.path())).isEmpty());

        // a disguised one: the name and the MIME type say video, the engine's quick detect finds the zip
        const QString clip = m_dir.filePath(QStringLiteral("clip.mp4"));
        QVERIFY(QFile::copy(m_zip, clip));
        QCOMPARE(ids(context({clip}, m_dir.path())), onDisk);
        const QList<MenuEntry> builtClip = menu.build(context({clip}, m_dir.path()));
        const auto clipRow = std::find_if(builtClip.cbegin(), builtClip.cend(), [](const MenuEntry &e) { return e.id == QLatin1String("archive.extractSubdir"); });
        QVERIFY(clipRow != builtClip.cend());
        QCOMPARE(clipRow->text, QStringLiteral("解压到“clip/”"));
        const int reads = detect.reads();
        ids(context({clip}, m_dir.path())); // remembered: no second read
        QCOMPARE(detect.reads(), reads);

        QSignalSpy done(&tasks, &ArchiveTasks::allFinished);
        QVERIFY(menu.trigger(QStringLiteral("archive.extractSubdir"), context({m_zip}, m_dir.path())));
        QVERIFY(done.wait(20000));
        QCOMPARE(tasks.failed(), 0);
        QCOMPARE(readAll(m_dir.filePath(QStringLiteral("game/readme.txt"))), QByteArray("hello archive\n"));
        QCOMPARE(readAll(m_dir.filePath(QStringLiteral("game/CG/a.txt"))), QByteArray("cg text"));

        QVERIFY(menu.trigger(QStringLiteral("archive.open"), context({clip}, m_dir.path())));
        QCOMPARE(picker.folder(), clip);
        QTRY_COMPARE(picker.files()->rowCount(), 3);

        // inside: only the selected entries come out (a folder with its contents); the file manager's own rows stay out
        QCOMPARE(ids(context({clip + QStringLiteral("/CG")}, clip)),
                 (QStringList{QStringLiteral("archive.extractSelectedHere"), QStringLiteral("archive.extractSelectedTo")}));
        // the background: one row, all of it into a new folder beside the archive (Arke ExtractAll)
        QCOMPARE(ids(context({}, clip)), (QStringList{QStringLiteral("archive.extractAll")}));
        QCOMPARE(menu.build(context({}, clip)).at(0).text, QStringLiteral("解压到“clip/”"));
        // a zip: its own two columns; 属性 from the index (nothing unpacked)
        QVERIFY(picker.archive()->zip());
        const QVariantMap props = picker.archive()->properties({clip + QStringLiteral("/CG")});
        QCOMPARE(props.value(QStringLiteral("name")).toString(), QStringLiteral("CG"));
        QVERIFY2(props.value(QStringLiteral("size")).toString().contains(QStringLiteral("1 个文件")), qPrintable(props.value(QStringLiteral("size")).toString()));
        QVERIFY(props.contains(QStringLiteral("packed")));
        QCOMPARE(picker.archive()->properties({clip + QStringLiteral("/readme.txt")}).value(QStringLiteral("crc")).toString().size(), 8);
        QVERIFY(ids(context({clip + QStringLiteral("/readme.txt")}, clip)).contains(QStringLiteral("archive.preview")));
        const QString only = m_dir.filePath(QStringLiteral("only"));
        picker.archive()->extractSelected({clip + QStringLiteral("/CG")}, only);
        QVERIFY(done.wait(20000));
        QCOMPARE(tasks.failed(), 0);
        QCOMPARE(readAll(only + QStringLiteral("/CG/a.txt")), QByteArray("cg text"));
        QVERIFY(!QFileInfo::exists(only + QStringLiteral("/readme.txt")));

        // 解压到… for the selection: the window asks, then the chosen folder gets just those entries
        QSignalSpy ask(picker.archive(), &ArchiveBrowser::chooseDestination);
        QVERIFY(menu.trigger(QStringLiteral("archive.extractSelectedTo"), context({clip + QStringLiteral("/readme.txt")}, clip)));
        QCOMPARE(ask.count(), 1);
        QCOMPARE(ask.at(0).at(0).toString(), clip);
        QCOMPARE(ask.at(0).at(1).toInt(), 1);
        const QString chosen = m_dir.filePath(QStringLiteral("chosen"));
        picker.archive()->extractInto(clip, chosen);
        QVERIFY(done.wait(20000));
        QCOMPARE(readAll(chosen + QStringLiteral("/readme.txt")), QByteArray("hello archive\n"));
        QVERIFY(!QFileInfo::exists(chosen + QStringLiteral("/CG")));
        picker.reject();
    }

    // the app's own path: FileActions (what the QML menu calls) carries the archive rows for an archive on disk.
    // (QML uses main()'s instance only without a public default constructor: the static_assert above, tst_selftest)
    void fileActionsMenuHasArchiveRows()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        ArchiveTasks tasks(makeEngineTask);
        picker.archive()->setTasks(&tasks);
        FileActions actions(nullptr);
        DetectCache detect(2000);
        addArchiveActions(actions.registry(), detect);
        connectArchiveEditing(actions);
        picker.browse(m_dir.path());
        const QVariantMap view{{QStringLiteral("folder"), m_dir.path()}, {QStringLiteral("paths"), QStringList{m_zip}}};
        QStringList ids;
        for (const QVariant &v : actions.menu(view))
            ids.append(v.toMap().value(QStringLiteral("id")).toString());
        QVERIFY2(ids.contains(QStringLiteral("archive.open")), qPrintable(ids.join(u',')));
        QVERIFY(ids.contains(QStringLiteral("archive.extractSubdir")));
        picker.reject();
    }

    // a zip open as a folder takes changes (Arke remote_shell/archive_ops.rs, core/archive/edit.rs): each operation is
    // one rewrite, the pane lists it again, and FileActions' rows and calls reach it through connectArchiveEditing
    void zipChangesInPlace()
    {
        if (archive::sevenZipPath().isEmpty())
            QSKIP("no 7zz");
        const QString zip = m_dir.filePath(QStringLiteral("edit.zip"));
        writeZip(zip, {{"keep/", {}}, {"keep/k.txt", "k"}, {"gone.txt", "g"}, {"old.txt", "o"}}, true);
        Picker picker(m_dir.filePath(QStringLiteral("views-edit.json")));
        ArchiveTasks tasks(makeEngineTask);
        picker.archive()->setTasks(&tasks);
        picker.setDefaultApp({});
        FileActions actions(nullptr);
        DetectCache detect(2000);
        addArchiveActions(actions.registry(), detect);
        connectArchiveEditing(actions);
        picker.browse(m_dir.path());
        QCOMPARE(picker.accept({zip}), QStringLiteral("navigated"));
        ArchiveBrowser *b = picker.archive();
        QTRY_VERIFY(b->changeable());
        QVERIFY(b->fixedReason().isEmpty());
        QCOMPARE(ArchiveBrowser::forFolder(zip), b);
        const auto sorted = [&picker] { QStringList n = names(picker.files()); n.sort(); return n; };

        // the menu in a zip has the rows that change it (MenuWhere::InZip)
        const QVariantMap onItem{{QStringLiteral("folder"), zip}, {QStringLiteral("paths"), QStringList{zip + QStringLiteral("/old.txt")}}};
        QStringList ids;
        for (const QVariant &v : actions.menu(onItem)) {
            ids.append(v.toMap().value(QStringLiteral("id")).toString());
            for (const QVariant &b : v.toMap().value(QStringLiteral("buttons")).toList()) // the icon row's buttons
                ids.append(b.toMap().value(QStringLiteral("id")).toString());
        }
        for (const char *id : {"cut", "copy", "rename", "delete", "properties"})
            QVERIFY2(ids.contains(QLatin1String(id)), qPrintable(ids.join(u',')));
        QVERIFY2(!ids.contains(QStringLiteral("trash")), qPrintable(ids.join(u','))); // a zip has no trash

        QSignalSpy changed(b, &ArchiveBrowser::zipChanged);
        actions.deleteForGood({zip + QStringLiteral("/gone.txt")});
        QTRY_COMPARE(changed.count(), 1);
        QTRY_VERIFY(b->changeable()); // listed again: a change while it reads is refused
        QTRY_COMPARE(sorted(), (QStringList{QStringLiteral("keep"), QStringLiteral("old.txt")}));

        actions.rename(zip + QStringLiteral("/old.txt"), QStringLiteral("new.txt"));
        QTRY_COMPARE(changed.count(), 2);
        QTRY_VERIFY(b->changeable()); // listed again: a change while it reads is refused
        QTRY_COMPARE(sorted(), (QStringList{QStringLiteral("keep"), QStringLiteral("new.txt")}));

        QSignalSpy renameFirst(&actions, &FileActions::changed);
        actions.create(zip, true);
        QTRY_COMPARE(changed.count(), 3);
        QTRY_VERIFY(b->changeable()); // listed again: a change while it reads is refused
        QTRY_COMPARE(sorted(), (QStringList{QStringLiteral("keep"), QStringLiteral("new.txt"), QStringLiteral("新建文件夹")}));
        QTRY_COMPARE(renameFirst.count(), 1);
        QCOMPARE(renameFirst.at(0).at(1).toStringList(), QStringList{QStringLiteral("新建文件夹")});
        QVERIFY(renameFirst.at(0).at(2).toBool());

        // from the disk into a folder of the zip; a name already there is asked about, as a copy's (Arke run.rs:173-176
        // Keep both / Replace / Skip, edit.rs Clash): Esc changes nothing, 保留两者 puts it in under another name
        const QString src = m_dir.filePath(QStringLiteral("put.txt"));
        QFile f(src);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("put");
        f.close();
        actions.transfer({src}, zip + QStringLiteral("/keep"), false);
        QTRY_COMPARE(changed.count(), 4);
        QTRY_VERIFY(b->changeable()); // listed again: a change while it reads is refused
        QVERIFY(QFileInfo::exists(src));
        QSignalSpy notice(b, &ArchiveBrowser::notice);
        const auto asked = [b] { return b->prompt().value(QStringLiteral("kind")).toString(); };
        actions.transfer({src}, zip + QStringLiteral("/keep"), false);
        QTRY_COMPARE(asked(), QStringLiteral("conflict"));
        QCOMPARE(b->prompt().value(QStringLiteral("name")).toString(), QStringLiteral("put.txt"));
        b->answerConflict(QStringLiteral("cancel"), false);
        QVERIFY(b->prompt().isEmpty());
        QTest::qWait(50);
        QCOMPARE(changed.count(), 4);
        actions.transfer({src}, zip + QStringLiteral("/keep"), false);
        QTRY_COMPARE(asked(), QStringLiteral("conflict"));
        b->answerConflict(QStringLiteral("keepBoth"), false);
        QTRY_COMPARE(changed.count(), 5);
        QTRY_VERIFY(b->changeable()); // listed again: a change while it reads is refused
        QCOMPARE(notice.count(), 0);

        // cut and paste inside it moves
        actions.transfer({zip + QStringLiteral("/new.txt")}, zip + QStringLiteral("/keep"), true);
        QTRY_COMPARE(changed.count(), 6);
        QTRY_VERIFY(b->changeable()); // listed again: a change while it reads is refused
        QTRY_COMPARE(sorted(), (QStringList{QStringLiteral("keep"), QStringLiteral("新建文件夹")}));
        picker.navigate(zip + QStringLiteral("/keep"));
        QTRY_COMPARE(sorted(), (QStringList{QStringLiteral("k.txt"), QStringLiteral("new.txt"), QStringLiteral("put (2).txt"),
                                            QStringLiteral("put.txt")}));

        // copy out of it: taken out where it is pasted
        const QString out = m_dir.filePath(QStringLiteral("out"));
        QDir().mkpath(out);
        actions.transfer({zip + QStringLiteral("/keep/k.txt")}, out, false);
        QTRY_VERIFY(QFileInfo::exists(out + QStringLiteral("/k.txt")));
        QCOMPARE(readAll(out + QStringLiteral("/k.txt")), QByteArray("k"));

        // the file changed behind the pane's back: refused, nothing written
        QTest::qWait(20);
        QFile z(zip);
        QVERIFY(z.open(QIODevice::Append));
        z.write("x");
        z.close();
        actions.deleteForGood({zip + QStringLiteral("/keep/k.txt")});
        QTRY_COMPARE(notice.count(), 1);
        QVERIFY2(notice.at(0).at(0).toString().contains(QStringLiteral("在打开之后被更改过")), qPrintable(notice.at(0).at(0).toString()));
        picker.reject();
    }

    // an archive that cannot be changed (a zip under another name, found by its bytes) says why, and its menu has
    // no rows that would change it (Arke menu/build.rs not_in_fixed_archive)
    void fixedArchiveSaysWhy()
    {
        const QString clip = m_dir.filePath(QStringLiteral("fixed.mp4"));
        QFile::remove(clip);
        QVERIFY(QFile::copy(m_zip, clip));
        Picker picker(m_dir.filePath(QStringLiteral("views-fixed.json")));
        FileActions actions(nullptr);
        connectArchiveEditing(actions);
        picker.browse(clip);
        QTRY_VERIFY(!picker.archive()->fixedReason().isEmpty());
        QVERIFY(!picker.archive()->changeable());
        QStringList ids;
        for (const QVariant &v : actions.menu({{QStringLiteral("folder"), clip}, {QStringLiteral("paths"), QStringList{clip + QStringLiteral("/readme.txt")}}})) {
            ids.append(v.toMap().value(QStringLiteral("id")).toString());
            for (const QVariant &b : v.toMap().value(QStringLiteral("buttons")).toList()) // the icon row's buttons
                ids.append(b.toMap().value(QStringLiteral("id")).toString());
        }
        QVERIFY2(ids.contains(QStringLiteral("copy")) && !ids.contains(QStringLiteral("cut")) && !ids.contains(QStringLiteral("rename"))
                     && !ids.contains(QStringLiteral("delete")),
                 qPrintable(ids.join(u',')));
        picker.reject();
    }

    // the path bar (Arke path_edit.rs:224-229, enter.rs:42-48): `a.zip/` goes in whatever opens the type; `a.zip`
    // opens as a double click does
    void typedSeparatorGoesIn()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views-typed.json")));
        QStringList handed;
        picker.setOpener([&handed](const QUrl &u) { handed.append(u.toLocalFile()); return true; });
        const std::optional<DesktopApp> ark = DesktopApp{.id = QStringLiteral("org.kde.ark.desktop"), .mimeTypes = {QStringLiteral("application/zip")}};
        picker.setDefaultApp([&ark](const QString &) { return ark; });
        picker.browse(m_dir.path());
        picker.navigateTyped(m_zip);
        QCOMPARE(handed, QStringList{m_zip});
        QCOMPARE(picker.folder(), m_dir.path());
        picker.navigateTyped(m_zip + u'/');
        QTRY_COMPARE(picker.folder(), m_zip);
        QTRY_VERIFY(names(picker.files()).contains(QStringLiteral("readme.txt")));
        picker.reject();
    }

    // an archive in the archive goes in from a copy, which can't be changed (Arke packed.rs:88-90, Unchangeable::Nested)
    void nestedArchiveGoesInFixed()
    {
        const QString outer = m_dir.filePath(QStringLiteral("outer.zip"));
        QFile in(m_zip);
        QVERIFY(in.open(QIODevice::ReadOnly));
        writeZip(outer, {{"inner.zip", in.readAll()}}, true);
        Picker picker(m_dir.filePath(QStringLiteral("views-nested.json")));
        picker.setDefaultApp({});
        picker.setOpener([](const QUrl &) { return true; });
        picker.browse(m_dir.path());
        QCOMPARE(picker.accept({outer}), QStringLiteral("navigated"));
        QTRY_VERIFY(names(picker.files()).contains(QStringLiteral("inner.zip")));
        picker.accept({outer + QStringLiteral("/inner.zip")});
        QTRY_VERIFY(picker.folder().endsWith(QStringLiteral("inner.zip")) && picker.folder() != outer + QStringLiteral("/inner.zip"));
        QTRY_VERIFY(names(picker.files()).contains(QStringLiteral("readme.txt")));
        QVERIFY(!picker.archive()->changeable());
        QVERIFY2(picker.archive()->fixedReason().contains(QStringLiteral("另一个压缩文件")), qPrintable(picker.archive()->fixedReason()));
        picker.reject();
    }

    // each pane has its own browser (a split window): two archives at once, each menu acting on its own pane
    void twoPanesTwoArchives()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views-panes.json")));
        picker.setDefaultApp({});
        FolderModel otherFiles;
        ArchiveBrowser other(&otherFiles);
        picker.browse(m_dir.path());
        QCOMPARE(picker.accept({m_zip}), QStringLiteral("navigated"));
        const QString second = m_dir.filePath(QStringLiteral("second.zip"));
        writeZip(second, {{"only.txt", "1"}}, true);
        other.show(second);
        QTRY_COMPARE(names(&otherFiles), QStringList{QStringLiteral("only.txt")});
        QTRY_COMPARE(picker.files()->rowCount(), 3);
        QCOMPARE(ArchiveBrowser::forFolder(m_zip), picker.archive());
        QCOMPARE(ArchiveBrowser::forFolder(second), &other);
        QCOMPARE(ArchiveBrowser::holding(second + QStringLiteral("/only.txt")), &other);
        // the same archive in both panes, at two places
        other.show(m_zip + QStringLiteral("/CG"));
        QTRY_COMPARE(names(&otherFiles), QStringList{QStringLiteral("a.txt")});
        QCOMPARE(ArchiveBrowser::forFolder(m_zip + QStringLiteral("/CG")), &other);
        QCOMPARE(ArchiveBrowser::forFolder(m_zip), picker.archive());
        picker.reject();
    }

    void pickingReturnsTheArchive()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        QSignalSpy finished(&picker, &PickerHost::finished);
        PickRequest req;
        req.currentFolder = m_dir.path();
        picker.begin(9, req);
        QCOMPARE(picker.accept({m_zip}), QStringLiteral("accepted"));
        QCOMPARE(finished.count(), 1);
        QVERIFY(!picker.archive()->active());
    }
};

QTEST_MAIN(TstArchiveBrowse)
#include "tst_archivebrowse.moc"
