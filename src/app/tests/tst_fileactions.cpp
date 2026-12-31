// FileActions without QML: the menu of a click, copy / cut / paste through the real clipboard (Dolphin's formats),
// open with through the launcher, rename and new folder with undo, a conflict answered, view actions handed back
#include "FileActions.h"
#include "FileClipboard.h"
#include "Trash.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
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
        src = m_d.filePath(QStringLiteral("src"));
        dst = m_d.filePath(QStringLiteral("dst"));
        QDir().mkpath(src);
        QDir().mkpath(dst);
        const QString apps = m_d.filePath(QStringLiteral("sys/applications"));
        write(apps + QStringLiteral("/viewer.desktop"), "[Desktop Entry]\nType=Application\nName=Viewer\nExec=viewer --open %F\nMimeType=text/plain;\n");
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

        // paste again: the conflict is asked; keep both
        QSignalSpy asked(&a, &FileActions::conflictChanged);
        a.paste(dst);
        QVERIFY(asked.wait(5000));
        QCOMPARE(a.conflict().value(QStringLiteral("name")).toString(), QStringLiteral("a.txt"));
        a.answerConflict(QStringLiteral("keepBoth"), false);
        QVERIFY(waitJobs(a, changed, 2));
        QCOMPARE(names(dst), (QStringList{QStringLiteral("a (2).txt"), QStringLiteral("a.txt")}));
        QVERIFY(a.conflict().isEmpty());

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
