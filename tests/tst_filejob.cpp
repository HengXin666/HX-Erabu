// File jobs: copy / move with conflicts (keep both, overwrite, skip, for all), cancel leaves no half file,
// the freedesktop trash and restore, undo of each job kind, the threaded FileJob asking over signals
#include "FileJob.h"
#include "Trash.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

using namespace erabu;

namespace {

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
}

QStringList names(const QString &dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

JobHooks answering(ConflictChoice c, bool all = false, int *asked = nullptr)
{
    JobHooks h;
    h.ask = [=](const QString &, const QString &) {
        if (asked)
            ++*asked;
        return ConflictAnswer{c, all};
    };
    return h;
}

} // namespace

class TstFileJob : public QObject
{
    Q_OBJECT
    QTemporaryDir m_root;
    QString src, dst;

private slots:
    void initTestCase()
    {
        // the home trash inside the test dir (same drive as the files)
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_root.filePath(QStringLiteral("xdg"))));
    }
    void init()
    {
        src = m_root.filePath(QStringLiteral("src"));
        dst = m_root.filePath(QStringLiteral("dst"));
        QDir(src).removeRecursively();
        QDir(dst).removeRecursively();
        QDir(Trash::homeTrash()).removeRecursively();
        QDir().mkpath(src);
        QDir().mkpath(dst);
    }

    void freeNames()
    {
        write(dst + QStringLiteral("/a.txt"), "x");
        QCOMPARE(QFileInfo(freeName(dst + QStringLiteral("/a.txt"))).fileName(), QStringLiteral("a (2).txt"));
        write(dst + QStringLiteral("/a (2).txt"), "x");
        QCOMPARE(QFileInfo(freeName(dst + QStringLiteral("/a.txt"))).fileName(), QStringLiteral("a (3).txt"));
        QCOMPARE(QFileInfo(freeName(dst + QStringLiteral("/a (2).txt"))).fileName(), QStringLiteral("a (3).txt"));
        QCOMPARE(QFileInfo(freeName(dst + QStringLiteral("/b.tar.gz"))).fileName(), QStringLiteral("b (2).tar.gz"));
        QDir().mkpath(dst + QStringLiteral("/v1.2"));
        QCOMPARE(QFileInfo(freeName(dst + QStringLiteral("/v1.2"))).fileName(), QStringLiteral("v1.2 (2)"));
        QCOMPARE(QFileInfo(freeName(dst + QStringLiteral("/.bashrc"))).fileName(), QStringLiteral(".bashrc (2)"));
    }

    void copyTreeKeepsContentAndUndo()
    {
        write(src + QStringLiteral("/d/inner/x.bin"), QByteArray(3 << 20, 'q'));
        write(src + QStringLiteral("/d/y.txt"), "y");
        QVERIFY(QFile::link(QStringLiteral("y.txt"), src + QStringLiteral("/d/link")));
        write(src + QStringLiteral("/f.txt"), "f");
        QList<JobProgress> ticks;
        JobHooks h;
        h.progress = [&](const JobProgress &p) { ticks.append(p); };
        const JobResult r = runJob({JobKind::Copy, {src + QStringLiteral("/d"), src + QStringLiteral("/f.txt")}, dst, {}}, h);
        QVERIFY(r.errors.isEmpty());
        QCOMPARE(read(dst + QStringLiteral("/d/inner/x.bin")).size(), 3 << 20);
        QCOMPARE(QFileInfo(dst + QStringLiteral("/d/link")).symLinkTarget(), dst + QStringLiteral("/d/y.txt"));
        QCOMPARE(r.created, (QStringList{dst + QStringLiteral("/d"), dst + QStringLiteral("/f.txt")}));
        QVERIFY(!ticks.isEmpty());
        QCOMPARE(ticks.constLast().bytesDone, ticks.constLast().bytesTotal);
        QCOMPARE(ticks.constLast().bytesTotal, qint64((3 << 20) + 2));

        // undo: the copies leave (non-empty ones through the trash), the sources stay
        const JobResult u = runJob({JobKind::Undo, {}, {}, r.undo});
        QVERIFY(u.errors.isEmpty());
        QCOMPARE(names(dst), QStringList{});
        QCOMPARE(names(src), (QStringList{QStringLiteral("d"), QStringLiteral("f.txt")}));
    }

    void copyIntoOwnFolderMakesACopyBeside()
    {
        write(src + QStringLiteral("/a.txt"), "a");
        const JobResult r = runJob({JobKind::Copy, {src + QStringLiteral("/a.txt")}, src, {}});
        QCOMPARE(names(src), (QStringList{QStringLiteral("a (2).txt"), QStringLiteral("a.txt")}));
        QCOMPARE(r.created, QStringList{src + QStringLiteral("/a (2).txt")});
        QVERIFY(!runJob({JobKind::Copy, {src}, src + QStringLiteral("/sub/..") , {}}).errors.isEmpty()
                || names(src).size() == 2);
    }

    void folderIntoItselfIsRefused()
    {
        QDir().mkpath(src + QStringLiteral("/d/e"));
        const JobResult r = runJob({JobKind::Move, {src + QStringLiteral("/d")}, src + QStringLiteral("/d/e"), {}});
        QCOMPARE(r.errors.size(), 1);
        QVERIFY(QFileInfo(src + QStringLiteral("/d/e")).isDir());
    }

    void conflicts_data()
    {
        QTest::addColumn<int>("choice");
        QTest::addColumn<QStringList>("after");
        QTest::addColumn<QByteArray>("aContent");
        QTest::newRow("keep both") << int(ConflictChoice::KeepBoth)
                                   << QStringList{QStringLiteral("a (2).txt"), QStringLiteral("a.txt"), QStringLiteral("b (2).txt"), QStringLiteral("b.txt")}
                                   << QByteArray("old");
        QTest::newRow("overwrite") << int(ConflictChoice::Overwrite) << QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt")} << QByteArray("new");
        QTest::newRow("skip") << int(ConflictChoice::Skip) << QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt")} << QByteArray("old");
    }
    void conflicts()
    {
        QFETCH(int, choice);
        QFETCH(QStringList, after);
        QFETCH(QByteArray, aContent);
        for (const char *n : {"a.txt", "b.txt"}) {
            write(src + QLatin1Char('/') + QLatin1String(n), "new");
            write(dst + QLatin1Char('/') + QLatin1String(n), "old");
        }
        int asked = 0;
        const JobResult r = runJob({JobKind::Copy, {src + QStringLiteral("/a.txt"), src + QStringLiteral("/b.txt")}, dst, {}},
                                   answering(ConflictChoice(choice), true, &asked));
        QCOMPARE(asked, 1); // "for all" answers the second one
        QCOMPARE(names(dst), after);
        QCOMPARE(read(dst + QStringLiteral("/a.txt")), aContent);
        if (ConflictChoice(choice) == ConflictChoice::Overwrite) {
            // the replaced files are in the trash, and undo brings them back
            QCOMPARE(names(Trash::homeTrash() + QStringLiteral("/files")), (QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
            runJob({JobKind::Undo, {}, {}, r.undo});
            QCOMPARE(read(dst + QStringLiteral("/a.txt")), QByteArray("old"));
            QCOMPARE(read(dst + QStringLiteral("/b.txt")), QByteArray("old"));
        }
    }

    void folderMergeAsksPerFile()
    {
        write(src + QStringLiteral("/d/same.txt"), "new");
        write(src + QStringLiteral("/d/only-src.txt"), "s");
        write(dst + QStringLiteral("/d/same.txt"), "old");
        write(dst + QStringLiteral("/d/only-dst.txt"), "d");
        int asked = 0;
        const JobResult r = runJob({JobKind::Move, {src + QStringLiteral("/d")}, dst, {}}, answering(ConflictChoice::Skip, false, &asked));
        QCOMPARE(asked, 1);
        QCOMPARE(names(dst + QStringLiteral("/d")), (QStringList{QStringLiteral("only-dst.txt"), QStringLiteral("only-src.txt"), QStringLiteral("same.txt")}));
        QCOMPARE(read(dst + QStringLiteral("/d/same.txt")), QByteArray("old"));
        QCOMPARE(names(src + QStringLiteral("/d")), QStringList{QStringLiteral("same.txt")}); // the skipped one stays
        runJob({JobKind::Undo, {}, {}, r.undo});
        QCOMPARE(names(src + QStringLiteral("/d")), (QStringList{QStringLiteral("only-src.txt"), QStringLiteral("same.txt")}));
        QCOMPARE(names(dst + QStringLiteral("/d")), (QStringList{QStringLiteral("only-dst.txt"), QStringLiteral("same.txt")}));
    }

    void cancelLeavesNoHalfFile()
    {
        write(src + QStringLiteral("/big.bin"), QByteArray(24 << 20, 'z'));
        write(src + QStringLiteral("/after.txt"), "a");
        std::atomic_bool stop{false};
        JobHooks h;
        h.cancel = &stop;
        h.progress = [&](const JobProgress &p) {
            if (p.bytesDone > 0)
                stop = true;
        };
        const JobResult r = runJob({JobKind::Copy, {src + QStringLiteral("/big.bin"), src + QStringLiteral("/after.txt")}, dst, {}}, h);
        QVERIFY(r.cancelled);
        QCOMPARE(names(dst), QStringList{});
        QCOMPARE(names(src).size(), 2);
    }

    void cancelWhileAskingStops()
    {
        write(src + QStringLiteral("/a.txt"), "new");
        write(dst + QStringLiteral("/a.txt"), "old");
        write(src + QStringLiteral("/b.txt"), "b");
        const JobResult r = runJob({JobKind::Move, {src + QStringLiteral("/a.txt"), src + QStringLiteral("/b.txt")}, dst, {}},
                                   answering(ConflictChoice::Cancel));
        QVERIFY(r.cancelled);
        QCOMPARE(names(dst), QStringList{QStringLiteral("a.txt")});
        QCOMPARE(names(src).size(), 2);
    }

    void trashAndRestore()
    {
        write(src + QStringLiteral("/a.txt"), "a");
        write(src + QStringLiteral("/d/inner.txt"), "i");
        const JobResult r = runJob({JobKind::Trash, {src + QStringLiteral("/a.txt"), src + QStringLiteral("/d")}, {}, {}});
        QVERIFY2(r.errors.isEmpty() && r.noTrash.isEmpty(), qPrintable(r.noTrash.join(u',') + names(src).join(u',')));
        QCOMPARE(names(src), QStringList{});
        const QString trash = Trash::homeTrash();
        QCOMPARE(names(trash + QStringLiteral("/files")), (QStringList{QStringLiteral("a.txt"), QStringLiteral("d")}));
        const QByteArray info = read(trash + QStringLiteral("/info/a.txt.trashinfo"));
        QVERIFY(info.startsWith("[Trash Info]\nPath=" + QUrl::toPercentEncoding(src + QStringLiteral("/a.txt"), "/") + "\nDeletionDate="));

        // a second a.txt gets the next free name in the trash
        write(src + QStringLiteral("/a.txt"), "a2");
        const auto second = Trash::move(src + QStringLiteral("/a.txt"));
        QVERIFY(second);
        QCOMPARE(QFileInfo(second->trashedPath).fileName(), QStringLiteral("a.txt (2)"));
        QVERIFY(Trash::restore(*second));

        // undo of the first job: a.txt is taken again, so it asks; keep both
        int asked = 0;
        runJob({JobKind::Undo, {}, {}, r.undo}, answering(ConflictChoice::KeepBoth, false, &asked));
        QCOMPARE(asked, 1);
        QCOMPARE(names(src), (QStringList{QStringLiteral("a (2).txt"), QStringLiteral("a.txt"), QStringLiteral("d")}));
        QCOMPARE(read(src + QStringLiteral("/d/inner.txt")), QByteArray("i"));
        QCOMPARE(names(trash + QStringLiteral("/info")), QStringList{});
        QCOMPARE(names(trash + QStringLiteral("/files")), QStringList{});
    }

    void topdirTrashDirectory()
    {
        const QString top = m_root.filePath(QStringLiteral("drive"));
        QDir().mkpath(top);
        const QString t = Trash::topdirTrash(top);
        QCOMPARE(t, top + QStringLiteral("/.Trash-") + QString::number(::getuid()));
        QVERIFY(QFileInfo(t + QStringLiteral("/files")).isDir() && QFileInfo(t + QStringLiteral("/info")).isDir());
        // a .Trash-$uid that is a symlink is not used
        const QString top2 = m_root.filePath(QStringLiteral("drive2"));
        QDir().mkpath(top2);
        QVERIFY(QFile::link(top, top2 + QStringLiteral("/.Trash-") + QString::number(::getuid())));
        QCOMPARE(Trash::topdirTrash(top2), QString());
    }

    void renameNewAndUndo()
    {
        write(src + QStringLiteral("/a.txt"), "a");
        write(src + QStringLiteral("/b.txt"), "b");
        JobResult r = runJob({JobKind::Rename, {src + QStringLiteral("/a.txt")}, src + QStringLiteral("/c.txt"), {}});
        QCOMPARE(names(src), (QStringList{QStringLiteral("b.txt"), QStringLiteral("c.txt")}));
        runJob({JobKind::Undo, {}, {}, r.undo});
        QCOMPARE(names(src), (QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt")}));

        // onto a taken name: keep both numbers it
        r = runJob({JobKind::Rename, {src + QStringLiteral("/a.txt")}, src + QStringLiteral("/b.txt"), {}}, answering(ConflictChoice::KeepBoth));
        QCOMPARE(r.created, QStringList{src + QStringLiteral("/b (2).txt")});
        // a change of case only is not a conflict
        r = runJob({JobKind::Rename, {src + QStringLiteral("/b (2).txt")}, src + QStringLiteral("/B (2).txt"), {}}, answering(ConflictChoice::Cancel));
        QVERIFY(!r.cancelled);
        QVERIFY(QFileInfo::exists(src + QStringLiteral("/B (2).txt")));
        QVERIFY(!runJob({JobKind::Rename, {src + QStringLiteral("/b.txt")}, src + QStringLiteral("/x/y"), {}}).errors.isEmpty());

        r = runJob({JobKind::Mkdir, {}, src + QStringLiteral("/新建文件夹"), {}});
        JobResult r2 = runJob({JobKind::Mkdir, {}, src + QStringLiteral("/新建文件夹"), {}});
        QCOMPARE(r2.created, QStringList{src + QStringLiteral("/新建文件夹 (2)")});
        JobResult r3 = runJob({JobKind::Touch, {}, src + QStringLiteral("/new.txt"), {}});
        QVERIFY(QFileInfo(src + QStringLiteral("/new.txt")).isFile());
        for (const JobResult &x : {r, r2, r3})
            runJob({JobKind::Undo, {}, {}, x.undo});
        QCOMPARE(names(src), (QStringList{QStringLiteral("B (2).txt"), QStringLiteral("b.txt")}));
        QCOMPARE(names(Trash::homeTrash() + QStringLiteral("/files")), QStringList{}); // empty ones are removed, not trashed
    }

    void deleteForGood()
    {
        write(src + QStringLiteral("/d/x"), "x");
        const JobResult r = runJob({JobKind::Delete, {src + QStringLiteral("/d")}, {}, {}});
        QVERIFY(r.errors.isEmpty() && r.undo.isEmpty());
        QCOMPARE(names(src), QStringList{});
    }

    void measures()
    {
        write(src + QStringLiteral("/d/a"), "12345");
        write(src + QStringLiteral("/d/e/b"), "12");
        const TreeSize t = measure({src + QStringLiteral("/d")});
        QCOMPARE(t.bytes, 7);
        QCOMPARE(t.files, 2);
        QCOMPARE(t.folders, 1);
    }

    void threadedJobAsksOverSignals()
    {
        write(src + QStringLiteral("/a.txt"), "new");
        write(dst + QStringLiteral("/a.txt"), "old");
        FileJob job({JobKind::Copy, {src + QStringLiteral("/a.txt")}, dst, {}});
        QSignalSpy finished(&job, &FileJob::finished);
        connect(&job, &FileJob::conflictAsked, &job, [&](const QString &s, const QString &t) {
            QCOMPARE(s, src + QStringLiteral("/a.txt"));
            QCOMPARE(t, dst + QStringLiteral("/a.txt"));
            job.answer({ConflictChoice::KeepBoth, false});
        });
        job.start();
        QVERIFY(finished.wait(5000));
        const JobResult r = finished.at(0).at(0).value<JobResult>();
        QCOMPARE(r.created, QStringList{dst + QStringLiteral("/a (2).txt")});
        QVERIFY(!job.running());
    }

    void threadedPauseHoldsTheJob()
    {
        write(src + QStringLiteral("/a.txt"), "a");
        FileJob job({JobKind::Copy, {src + QStringLiteral("/a.txt")}, dst, {}});
        QSignalSpy finished(&job, &FileJob::finished);
        job.setPaused(true);
        job.start();
        QVERIFY(!finished.wait(300));
        QVERIFY(!QFileInfo::exists(dst + QStringLiteral("/a.txt")));
        job.setPaused(false);
        QVERIFY(finished.wait(5000));
        QVERIFY(QFileInfo::exists(dst + QStringLiteral("/a.txt")));
    }

    void threadedCancelWhileWaiting()
    {
        write(src + QStringLiteral("/a.txt"), "new");
        write(dst + QStringLiteral("/a.txt"), "old");
        FileJob job({JobKind::Move, {src + QStringLiteral("/a.txt")}, dst, {}});
        QSignalSpy finished(&job, &FileJob::finished);
        connect(&job, &FileJob::conflictAsked, &job, [&] { job.cancel(); });
        job.start();
        QVERIFY(finished.wait(5000));
        QVERIFY(finished.at(0).at(0).value<JobResult>().cancelled);
        QCOMPARE(read(dst + QStringLiteral("/a.txt")), QByteArray("old"));
    }
};

QTEST_GUILESS_MAIN(TstFileJob)
#include "tst_filejob.moc"
