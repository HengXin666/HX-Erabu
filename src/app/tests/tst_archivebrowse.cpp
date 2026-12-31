// Browsing into an archive on the real engine: a zip opens as a folder, its folders walk in and out, a file opens
// from the cache, Space previews it, the name encoding switches, the archive menu extracts, and picking (the
// portal) still returns the archive instead of walking in
#include "ArchiveMenu.h"
#include "ArchiveTasks.h"
#include "EngineTask.h"
#include "FileActions.h"
#include "Picker.h"

#include <QDataStream>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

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

    void walksInAndOut()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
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
        addArchiveActions(menu, *picker.archive(), detect);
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
        const QStringList onDisk{QStringLiteral("archive.open"), QStringLiteral("archive.extractHere"), QStringLiteral("archive.extractSubdir"),
                                 QStringLiteral("archive.extractTo")};
        QCOMPARE(ids(context({m_zip}, m_dir.path())), onDisk);
        QCOMPARE(menu.build(context({m_zip}, m_dir.path())).at(2).text, QStringLiteral("解压到 “game/”"));
        QVERIFY(ids(context({m_dir.filePath(QStringLiteral("views.json"))}, m_dir.path())).isEmpty());
        QVERIFY(ids(context({}, m_dir.path())).isEmpty());

        // a disguised one: the name and the MIME type say video, the engine's quick detect finds the zip
        const QString clip = m_dir.filePath(QStringLiteral("clip.mp4"));
        QVERIFY(QFile::copy(m_zip, clip));
        QCOMPARE(ids(context({clip}, m_dir.path())), onDisk);
        QCOMPARE(menu.build(context({clip}, m_dir.path())).at(2).text, QStringLiteral("解压到 “clip/”"));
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
        QCOMPARE(ids(context({}, clip)), (QStringList{QStringLiteral("archive.extractAllHere"), QStringLiteral("archive.extractAllSubdir")}));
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
        addArchiveActions(actions.registry(), *picker.archive(), detect);
        actions.setArchiveView([&picker](const QString &f) { return picker.archive()->contains(f); },
                               [&picker](const QString &p) { return picker.archive()->isFolder(p); });
        picker.browse(m_dir.path());
        const QVariantMap view{{QStringLiteral("folder"), m_dir.path()}, {QStringLiteral("paths"), QStringList{m_zip}}};
        QStringList ids;
        for (const QVariant &v : actions.menu(view))
            ids.append(v.toMap().value(QStringLiteral("id")).toString());
        QVERIFY2(ids.contains(QStringLiteral("archive.open")), qPrintable(ids.join(u',')));
        QVERIFY(ids.contains(QStringLiteral("archive.extractSubdir")));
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
