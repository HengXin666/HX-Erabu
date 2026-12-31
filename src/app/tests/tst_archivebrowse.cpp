// Browsing into an archive on the real engine: a zip opens as a folder, its folders walk in and out, a file opens
// from the cache, Space previews it, the name encoding switches, the archive menu extracts, and picking (the
// portal) still returns the archive instead of walking in
#include "ArchiveTasks.h"
#include "EngineTask.h"
#include "Picker.h"

#include <QDataStream>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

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
        picker.archive()->setEncoding(QStringLiteral("CP932"));
        QTRY_COMPARE(names(picker.files()), QStringList{QStringLiteral("ゲーム")});
        picker.reject();
    }

    void menuExtracts()
    {
        Picker picker(m_dir.filePath(QStringLiteral("views.json")));
        ArchiveTasks tasks(makeEngineTask);
        picker.archive()->setTasks(&tasks);
        picker.browse(m_dir.path());

        QStringList ids;
        for (const QVariant &v : picker.archive()->menuItems({m_zip}))
            ids.append(v.toMap().value(QStringLiteral("id")).toString());
        QCOMPARE(ids, (QStringList{QStringLiteral("archive-open"), QStringLiteral("extract-here"), QStringLiteral("extract-subdir"),
                                   QStringLiteral("extract-to")}));
        QVERIFY(picker.archive()->menuItems({m_dir.filePath(QStringLiteral("views.json"))}).isEmpty());

        QSignalSpy done(&tasks, &ArchiveTasks::allFinished);
        picker.archive()->trigger(QStringLiteral("extract-subdir"), {m_zip});
        QVERIFY(done.wait(20000));
        QCOMPARE(tasks.failed(), 0);
        QCOMPARE(readAll(m_dir.filePath(QStringLiteral("game/readme.txt"))), QByteArray("hello archive\n"));
        QCOMPARE(readAll(m_dir.filePath(QStringLiteral("game/CG/a.txt"))), QByteArray("cg text"));

        QSignalSpy nav(picker.archive(), &ArchiveBrowser::navigateRequested);
        picker.archive()->trigger(QStringLiteral("archive-open"), {m_zip});
        QCOMPARE(picker.folder(), m_zip);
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
