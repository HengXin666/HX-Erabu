// Compressing from the file manager: the menu rows Compressor adds to FileActions, a quick "压缩为 zip" that lands
// in the folder as a task row (then "name (2).zip"), cancel and pause from the task panel, the dialog's request with
// 记入密码本, and qml/CompressDialog.qml on its own (format switches, the request it sends). ERABU_SHOT_DIR set: the
// dialog is also saved as compress-dialog-{light,dark}.png (7z) and compress-dialog-zip-{light,dark}.png (offscreen).
#include "CompressActions.h"
#include "PeerFolder.h"
#include "FileActions.h"

#include <HxUi/HxUi.h>

#include <QDir>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QStringList ids(const QVariantList &menu)
{
    QStringList out;
    for (const QVariant &v : menu)
        out.append(v.toMap().value(QStringLiteral("id")).toString());
    return out;
}

int rowOf(FileActions &a, quint64 id)
{
    return a.jobs()->indexOf(id);
}

} // namespace

class TstCompressUi : public QObject
{
    Q_OBJECT
    QTemporaryDir m_d;
    QString m_folder;
    std::unique_ptr<FileActions> m_actions;
    std::unique_ptr<Compressor> m_compressor;

    QVariantMap view(const QString &folder, const QStringList &paths) const
    {
        return {{QStringLiteral("folder"), folder}, {QStringLiteral("paths"), paths}, {QStringLiteral("rowCount"), 2}};
    }
    static archive::Result resultOf(const QSignalSpy &spy, quint64 id)
    {
        for (const auto &args : spy)
            if (args.at(0).toULongLong() == id)
                return args.at(1).value<archive::Result>();
        return {};
    }
    static bool hasResult(const QSignalSpy &spy, quint64 id)
    {
        for (const auto &args : spy)
            if (args.at(0).toULongLong() == id)
                return true;
        return false;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_d.isValid());
        // the vault: a file under this test's data home, never the user's keyring
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_d.filePath(QStringLiteral("data"))));
        hxui::init(*qGuiApp);
        m_folder = m_d.filePath(QStringLiteral("文件夹"));
        write(m_folder + QStringLiteral("/照片.jpg"), QByteArray(50000, 'j'));
        write(m_folder + QStringLiteral("/sub/a.txt"), "a\n");
        m_actions = std::make_unique<FileActions>(nullptr);
        m_compressor = std::make_unique<Compressor>(*m_actions);
        Compressor::setInstance(m_compressor.get());
    }

    void menuRows()
    {
        const QStringList one = ids(m_actions->menu(view(m_folder, {m_folder + QStringLiteral("/照片.jpg")})));
        QVERIFY(one.contains(QStringLiteral("archive.compressZip")));
        QVERIFY(one.contains(QStringLiteral("archive.compressTo")));
        QCOMPARE(one.contains(QStringLiteral("archive.compress7z")), !archive::sevenZipPath().isEmpty());
        const QStringList many = ids(m_actions->menu(view(m_folder, {m_folder + QStringLiteral("/照片.jpg"), m_folder + QStringLiteral("/sub")})));
        QVERIFY(many.contains(QStringLiteral("archive.compressZip")));
        QVERIFY(!ids(m_actions->menu(view(m_folder, {}))).contains(QStringLiteral("archive.compressZip")));
        QVERIFY(!ids(m_actions->menu(view(QStringLiteral("recent:///"), {m_folder + QStringLiteral("/照片.jpg")}))).contains(QStringLiteral("archive.compressZip")));
        // Arke's words and name (menu/build.rs:934-945, zip_stem_for_targets): one item by its own name, several in the
        // folder shown by the folder's
        const auto text = [this](const QStringList &paths, const QString &id) {
            for (const QVariant &v : m_actions->menu(view(m_folder, paths)))
                if (v.toMap().value(QStringLiteral("id")).toString() == id)
                    return v.toMap().value(QStringLiteral("text")).toString();
            return QString();
        };
        QCOMPARE(text({m_folder + QStringLiteral("/照片.jpg")}, QStringLiteral("archive.compressZip")), QStringLiteral("压缩为“照片.zip”"));
        QCOMPARE(text({m_folder + QStringLiteral("/照片.jpg"), m_folder + QStringLiteral("/sub")}, QStringLiteral("archive.compressZip")),
                 QStringLiteral("压缩为“%1.zip”").arg(QFileInfo(m_folder).fileName()));
        // a split window: the zip can go to the other pane (Arke #1501)
        QVERIFY(!one.contains(QStringLiteral("archive.compressToPeer")));
        setPeerFolderLookup([this](const QString &) { return m_folder + QStringLiteral("/sub"); });
        QVERIFY(ids(m_actions->menu(view(m_folder, {m_folder + QStringLiteral("/照片.jpg")}))).contains(QStringLiteral("archive.compressToPeer")));
        setPeerFolderLookup({});
    }

    void quickZipLandsBesideAndKeepsBoth()
    {
        QSignalSpy finished(m_compressor.get(), &Compressor::finished);
        QSignalSpy changed(m_actions.get(), &FileActions::changed);
        m_actions->menu(view(m_folder, {m_folder + QStringLiteral("/sub")}));
        QVERIFY(m_actions->trigger(QStringLiteral("archive.compressZip")));
        QCOMPARE(finished.size(), 0); // a worker does it
        QCOMPARE(m_actions->jobs()->rowCount(), 1);
        QVERIFY(QTest::qWaitFor([&] { return finished.size() == 1; }, 30000));
        auto r = finished.constFirst().at(1).value<archive::Result>();
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(r.written, QStringList{m_folder + QStringLiteral("/sub.zip")});
        const int row = rowOf(*m_actions, finished.constFirst().at(0).toULongLong());
        QVERIFY(row >= 0);
        QCOMPARE(m_actions->jobs()->at(row).state, QStringLiteral("done"));
        QVERIFY(m_actions->jobs()->at(row).detail.contains(QStringLiteral("sub.zip")));
        QVERIFY(!changed.isEmpty());
        QCOMPARE(changed.constLast().at(1).toStringList(), QStringList{QStringLiteral("sub.zip")});

        m_actions->menu(view(m_folder, {m_folder + QStringLiteral("/sub")}));
        QVERIFY(m_actions->trigger(QStringLiteral("archive.compressZip")));
        QVERIFY(QTest::qWaitFor([&] { return finished.size() == 2; }, 30000));
        r = finished.constLast().at(1).value<archive::Result>();
        QCOMPARE(r.written, QStringList{m_folder + QStringLiteral("/sub (2).zip")});
    }

    void dialogRequestAndRemember()
    {
        QSignalSpy asked(m_compressor.get(), &Compressor::dialogRequested);
        m_actions->menu(view(m_folder, {m_folder + QStringLiteral("/照片.jpg")}));
        QVERIFY(m_actions->trigger(QStringLiteral("archive.compressTo")));
        QCOMPARE(asked.size(), 1);
        QCOMPARE(asked.constFirst().at(0).toStringList(), QStringList{m_folder + QStringLiteral("/照片.jpg")});
        QCOMPARE(asked.constFirst().at(1).toString(), m_folder);
        QCOMPARE(asked.constFirst().at(2).toString(), QStringLiteral("照片"));
        QVERIFY(m_compressor->exists(m_folder, QStringLiteral("sub.zip")));
        QCOMPARE(m_compressor->freeName(m_folder, QStringLiteral("sub.zip")), QStringLiteral("sub (3).zip"));

        QSignalSpy finished(m_compressor.get(), &Compressor::finished);
        QVERIFY(m_compressor->compress({{QStringLiteral("paths"), QStringList{m_folder + QStringLiteral("/照片.jpg")}},
                                        {QStringLiteral("folder"), m_folder},
                                        {QStringLiteral("name"), QStringLiteral("带密码")},
                                        {QStringLiteral("format"), QStringLiteral("zip")},
                                        {QStringLiteral("password"), QStringLiteral("记住我-pw")},
                                        {QStringLiteral("remember"), true}}));
        QVERIFY(QTest::qWaitFor([&] { return finished.size() == 1; }, 30000));
        const auto r = finished.constFirst().at(1).value<archive::Result>();
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(r.written, QStringList{m_folder + QStringLiteral("/带密码.zip")});
        bool remembered = false;
        for (const archive::VaultRecord &v : archive::PasswordVault::instance().records())
            remembered |= v.password == QStringLiteral("记住我-pw");
        QVERIFY(remembered);
        // a name that is not one
        QVERIFY(!m_compressor->compress({{QStringLiteral("paths"), QStringList{m_folder}}, {QStringLiteral("folder"), m_folder},
                                         {QStringLiteral("name"), QStringLiteral("a/b")}, {QStringLiteral("format"), QStringLiteral("zip")}}));
    }

    void pauseAndCancelFromThePanel()
    {
        QByteArray noise(64 * 1024 * 1024, Qt::Uninitialized);
        QRandomGenerator(7).fillRange(reinterpret_cast<quint32 *>(noise.data()), noise.size() / 4);
        const QString big = m_d.filePath(QStringLiteral("big/noise.bin"));
        write(big, noise);
        const QString out = m_d.filePath(QStringLiteral("big-out"));
        QDir().mkpath(out);
        QSignalSpy finished(m_compressor.get(), &Compressor::finished);
        archive::CompressOptions opt;
        opt.sources = {big};
        opt.output = out + QStringLiteral("/noise.zip");
        opt.level = 9;
        const quint64 id = m_compressor->start(opt);
        QVERIFY(id);
        const int row = rowOf(*m_actions, id);
        QVERIFY(row >= 0);
        m_actions->pauseJob(row, true);
        QCOMPARE(m_actions->jobs()->at(rowOf(*m_actions, id)).state, QStringLiteral("paused"));
        m_actions->pauseJob(rowOf(*m_actions, id), false);
        QCOMPARE(m_actions->jobs()->at(rowOf(*m_actions, id)).state, QStringLiteral("running"));
        m_actions->cancelJob(rowOf(*m_actions, id));
        QVERIFY(QTest::qWaitFor([&] { return hasResult(finished, id); }, 60000));
        const archive::Result r = resultOf(finished, id);
        QCOMPARE(r.status, archive::Status::Cancelled);
        QCOMPARE(m_actions->jobs()->at(rowOf(*m_actions, id)).detail, QStringLiteral("已取消"));
        QVERIFY(QDir(out).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }

    void dialog()
    {
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("compressor"), m_compressor.get());
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR)).toString().toUtf8() + R"("
            B.ApplicationWindow {
                id: root
                width: 760; height: 720; visible: true
                color: Theme.background
                property var sent: null
                function setMode(m) { Theme.mode = m }
                CompressDialog {
                    objectName: "dlg"
                    formats: compressor.formats
                    exists: (f, n) => compressor.exists(f, n)
                    freeName: (f, n) => compressor.freeName(f, n)
                    onCompressRequested: r => root.sent = r
                }
            })",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *dlg = win->findChild<QObject *>(QStringLiteral("dlg"));
        QVERIFY(dlg);
        QVERIFY(QMetaObject::invokeMethod(dlg, "show", Q_ARG(QVariant, QStringList{m_folder + QStringLiteral("/sub")}),
                                          Q_ARG(QVariant, m_folder), Q_ARG(QVariant, QStringLiteral("sub"))));
        QTRY_VERIFY(dlg->property("opened").toBool());
        auto find = [&](const char *name) { return dlg->findChild<QObject *>(QLatin1String(name)); };
        QObject *name = find("name"), *format = find("format"), *password = find("password"),
                *names = find("encryptNames"), *conflict = find("conflict");
        QVERIFY(name && format && password && names && conflict);
        // sub.zip exists already: the dialog says so and offers keep both / overwrite
        QCOMPARE(dlg->property("fileName").toString(), QStringLiteral("sub.zip"));
        QVERIFY(dlg->property("taken").toBool());
        QVERIFY(conflict->property("visible").toBool());

        const auto shoot = [&](const QString &tag) {
            const QString dir = qEnvironmentVariable("ERABU_SHOT_DIR");
            if (dir.isEmpty())
                return;
            QDir().mkpath(dir);
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(dir + QStringLiteral("/compress-dialog-%1.png").arg(tag)));
        };
        // 7z with a password and hidden names (when 7zz is here), else zip with a password
        const bool sevenZip = !archive::sevenZipPath().isEmpty();
        const QVariantList usable = dlg->property("usable").toList();
        int idx = 0;
        for (int i = 0; i < usable.size(); ++i)
            if (usable.at(i).toMap().value(QStringLiteral("id")).toString() == QLatin1String(sevenZip ? "7z" : "zip"))
                idx = i;
        QVERIFY(QMetaObject::invokeMethod(format, "select", Q_ARG(QVariant, idx)));
        QCOMPARE(dlg->property("fileName").toString(), sevenZip ? QStringLiteral("sub.7z") : QStringLiteral("sub.zip"));
        password->setProperty("text", QStringLiteral("pw-123"));
        QVERIFY(dlg->property("encrypted").toBool());
        names->setProperty("checked", true);
        QVERIFY(QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QStringLiteral("light"))));
        shoot(QStringLiteral("light"));
        QVERIFY(QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QStringLiteral("dark"))));
        shoot(QStringLiteral("dark"));
        QObject *zipNote = find("zipNote");
        QVERIFY(zipNote);
        QCOMPARE(zipNote->property("visible").toBool(), !sevenZip);

        // zip with a password: the note that names and link targets stay readable, and sub.zip is taken
        for (int i = 0; i < usable.size(); ++i)
            if (usable.at(i).toMap().value(QStringLiteral("id")).toString() == QLatin1String("zip"))
                QVERIFY(QMetaObject::invokeMethod(format, "select", Q_ARG(QVariant, i)));
        QVERIFY(dlg->property("encrypted").toBool());
        QVERIFY(zipNote->property("visible").toBool());
        QVERIFY(dlg->property("taken").toBool());
        QVERIFY(QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QStringLiteral("light"))));
        shoot(QStringLiteral("zip-light"));
        QVERIFY(QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QStringLiteral("dark"))));
        shoot(QStringLiteral("zip-dark"));

        // tar.zst: no password, so the request carries none even with text left in the field
        for (int i = 0; i < usable.size(); ++i)
            if (usable.at(i).toMap().value(QStringLiteral("id")).toString() == QLatin1String("tar.zst"))
                QVERIFY(QMetaObject::invokeMethod(format, "select", Q_ARG(QVariant, i)));
        QVERIFY(!password->property("enabled").toBool());
        QVERIFY(!dlg->property("encrypted").toBool());
        name->setProperty("text", QStringLiteral("新名字.tar.zst"));
        QCOMPARE(dlg->property("baseName").toString(), QStringLiteral("新名字"));
        QVERIFY(QMetaObject::invokeMethod(dlg, "accept"));
        const QVariantMap sent = win->property("sent").toMap();
        QCOMPARE(sent.value(QStringLiteral("format")).toString(), QStringLiteral("tar.zst"));
        QCOMPARE(sent.value(QStringLiteral("name")).toString(), QStringLiteral("新名字"));
        QCOMPARE(sent.value(QStringLiteral("password")).toString(), QString());
        QCOMPARE(sent.value(QStringLiteral("encryptNames")).toBool(), false);
        QCOMPARE(sent.value(QStringLiteral("overwrite")).toBool(), false);
        QCOMPARE(sent.value(QStringLiteral("paths")).toStringList(), QStringList{m_folder + QStringLiteral("/sub")});
        QTRY_VERIFY(!dlg->property("visible").toBool());
    }

    void cleanupTestCase()
    {
        Compressor::setInstance(nullptr);
        m_compressor.reset();
        m_actions.reset();
    }
};

QTEST_MAIN(TstCompressUi)
#include "tst_compressui.moc"
