// FolderSizes: folder sizes walked in the background, shared between lists, asked only where wanted
#include "FolderModel.h"
#include "FolderSizes.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

#include <sys/resource.h>

using namespace erabu;

namespace {

void write(const QString &path, int bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray(bytes, 'x'));
}

QStringList names(const FolderModel &m)
{
    QStringList out;
    for (int i = 0; i < m.rowCount(); ++i)
        out << m.data(m.index(i), FolderModel::NameRole).toString();
    return out;
}

// RLIMIT_NOFILE lowered for one scope
struct FdLimit
{
    rlimit old{};
    explicit FdLimit(rlim_t soft)
    {
        getrlimit(RLIMIT_NOFILE, &old);
        rlimit low = old;
        low.rlim_cur = std::min<rlim_t>(soft, old.rlim_cur);
        setrlimit(RLIMIT_NOFILE, &low);
    }
    ~FdLimit() { setrlimit(RLIMIT_NOFILE, &old); }
};

} // namespace

class TstFolderSizes : public QObject
{
    Q_OBJECT
private slots:
    void walkSums()
    {
        QTemporaryDir dir;
        write(dir.filePath(QStringLiteral("a/1")), 100);
        write(dir.filePath(QStringLiteral("a/b/2")), 250);
        write(dir.filePath(QStringLiteral("a/b/c/3")), 50);
        QVERIFY(QFile::link(dir.filePath(QStringLiteral("a/1")), dir.filePath(QStringLiteral("a/link"))));
        const FolderSizes::Size s = FolderSizes::walk(dir.filePath(QStringLiteral("a")));
        QCOMPARE(s.state, FolderSizes::Size::Known);
        QCOMPARE(s.bytes, qint64(400));
        QCOMPARE(s.files, qint64(3));
        QVERIFY(FolderSizes::walkable(dir.path()));
    }

    void wantedInBackgroundAndShared()
    {
        FolderSizes::clearCache();
        QTemporaryDir dir;
        write(dir.filePath(QStringLiteral("x/f")), 1000);
        write(dir.filePath(QStringLiteral("y/f")), 10);
        const QString x = dir.filePath(QStringLiteral("x")), y = dir.filePath(QStringLiteral("y"));
        FolderSizes one, two;
        QCOMPARE(one.size(x).state, FolderSizes::Size::Unknown); // never walked unasked
        QSignalSpy sized(&one, &FolderSizes::sized);
        const qint64 mt = QFileInfo(x).lastModified().toMSecsSinceEpoch();
        one.want({{x, mt}, {y, QFileInfo(y).lastModified().toMSecsSinceEpoch()}});
        QTRY_COMPARE_WITH_TIMEOUT(one.size(x).state, FolderSizes::Size::Known, 10000);
        QTRY_COMPARE_WITH_TIMEOUT(one.size(y).state, FolderSizes::Size::Known, 10000);
        QCOMPARE(one.size(x).bytes, qint64(1000));
        QVERIFY(sized.count() >= 2);
        // another list sees it at once (the shared cache)
        QCOMPARE(two.size(x).bytes, qint64(1000));
        QCOMPARE(two.size(x).state, FolderSizes::Size::Known);
        one.cancel();
        QVERIFY(!one.busy());
    }

    // a walk holds one folder open at a time: 1100 subfolders under a limit of 64 descriptors (a stack of open
    // folders ran out at ~1000 and came back short)
    void manySubfoldersKeepDescriptors()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("many"));
        for (int i = 0; i < 1100; ++i)
            write(root + QStringLiteral("/d%1/f").arg(i), 3);
        write(root + QStringLiteral("/d7/deep/er/g"), 5);
        FolderSizes::Size s;
        {
            FdLimit low(64);
            s = FolderSizes::walk(root);
        }
        QCOMPARE(s.state, FolderSizes::Size::Known);
        QVERIFY(!s.partial);
        QCOMPARE(s.files, qint64(1101));
        QCOMPARE(s.bytes, qint64(1100 * 3 + 5));
    }

    // a stop asked mid-walk: no size, no signal, nothing left running; a list destroyed while walking waits for it
    void cancelAndDestroyMidWalk()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(QStringLiteral("big"));
        for (int i = 0; i < 300; ++i)
            write(root + QStringLiteral("/d%1/e/f").arg(i), 1);
        std::atomic_bool stop{true};
        QCOMPARE(FolderSizes::walk(root, &stop).state, FolderSizes::Size::Unknown);

        FolderSizes::clearCache();
        {
            FolderSizes sizes;
            QSignalSpy sized(&sizes, &FolderSizes::sized);
            sizes.want({{root, 0}});
            QCoreApplication::processEvents(); // the walk starts on the worker
            QVERIFY(sizes.busy());
            sizes.cancel();
            QTRY_VERIFY_WITH_TIMEOUT(!sizes.busy(), 10000);
            QCOMPARE(sized.count(), 0);
            QCOMPARE(sizes.size(root).state, FolderSizes::Size::Unknown);
        }
        for (int k = 0; k < 5; ++k) {
            FolderSizes::clearCache();
            auto sizes = std::make_unique<FolderSizes>();
            sizes->want({{root, 0}});
            QTest::qWait(k);
            sizes.reset(); // joins the walk: no late result reaches a freed object
        }
        // and a walk asked again after all that still sums it
        FolderSizes again;
        again.want({{root, 0}});
        QTRY_COMPARE_WITH_TIMEOUT(again.size(root).state, FolderSizes::Size::Known, 10000);
        QCOMPARE(again.size(root).bytes, qint64(300));
    }

    // sorting by size puts folders in the order of the sizes walked for them, re-sorted as they come in
    // (Arke sort.rs:1991 size_order_uses_computed_folder_sizes, sort_filter.rs ensure_sorted)
    void sortBySizeUsesFolderSizes()
    {
        FolderSizes::clearCache();
        QTemporaryDir dir;
        write(dir.filePath(QStringLiteral("small/f")), 10);
        write(dir.filePath(QStringLiteral("large/f")), 9000);
        write(dir.filePath(QStringLiteral("middle/a/f")), 500);
        write(dir.filePath(QStringLiteral("file.txt")), 100);
        FolderModel m;
        m.setFolder(dir.path());
        QTRY_COMPARE_WITH_TIMEOUT(m.rowCount(), 4, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(m.isSettled(), 5000);
        m.sortBy(QStringLiteral("size"), false);
        m.wantSizes({}); // by size all the folders are walked
        // descending: the folder block trails (folders_lead), the largest folder first in it
        QTRY_COMPARE_WITH_TIMEOUT(names(m), (QStringList{QStringLiteral("file.txt"), QStringLiteral("large"),
                                                         QStringLiteral("middle"), QStringLiteral("small")}),
                                  10000);
        m.sortBy(QStringLiteral("size"), true);
        QTRY_COMPARE_WITH_TIMEOUT(names(m), (QStringList{QStringLiteral("small"), QStringLiteral("middle"),
                                                         QStringLiteral("large"), QStringLiteral("file.txt")}),
                                  10000);
        // by name the walked sizes play no part
        m.sortBy(QStringLiteral("name"), true);
        QTRY_COMPARE_WITH_TIMEOUT(names(m), (QStringList{QStringLiteral("large"), QStringLiteral("middle"),
                                                         QStringLiteral("small"), QStringLiteral("file.txt")}),
                                  5000);
    }
};

QTEST_GUILESS_MAIN(TstFolderSizes)
#include "tst_foldersizes.moc"
