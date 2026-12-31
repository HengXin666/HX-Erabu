// FolderModel: rows built on the worker thread and replayed as model signals; batches, stale folders dropped,
// natural sort (Chinese included), inotify diffs as single-row changes, hidden and noise rules, filters
#include "FolderListing.h"
#include "FolderModel.h"
#include "FolderWorker.h"
#include "HideRules.h"
#include "NaturalSort.h"

#include <QAbstractItemModelTester>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

#include <unistd.h>

using namespace erabu;

namespace {

QStringList names(const FolderModel &m)
{
    QStringList out;
    for (int i = 0; i < m.rowCount(); ++i)
        out << m.data(m.index(i), FolderModel::NameRole).toString();
    return out;
}

void touch(const QString &path, const QByteArray &content = "x")
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(content);
}

// waits for the rows to answer every request made so far
bool settle(FolderModel &m, int ms = 5000)
{
    if (m.isSettled())
        return true;
    QSignalSpy s(&m, &FolderModel::settled);
    return s.wait(ms);
}

// the natural order as the pre-worker code computed it, character by character (the reference for the keys)
int referenceCompare(const QString &a, const QString &b)
{
    qsizetype i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i].isDigit() && b[j].isDigit()) {
            qsizetype si = i, sj = j;
            while (si < a.size() && a[si] == QLatin1Char('0'))
                ++si;
            while (sj < b.size() && b[sj] == QLatin1Char('0'))
                ++sj;
            qsizetype ei = si, ej = sj;
            while (ei < a.size() && a[ei].isDigit())
                ++ei;
            while (ej < b.size() && b[ej].isDigit())
                ++ej;
            if (ei - si != ej - sj)
                return ei - si < ej - sj ? -1 : 1;
            if (const int c = QStringView(a).mid(si, ei - si).compare(QStringView(b).mid(sj, ej - sj)); c != 0)
                return c < 0 ? -1 : 1;
            i = ei;
            j = ej;
            continue;
        }
        const QChar ca = a[i].toCaseFolded(), cb = b[j].toCaseFolded();
        if (ca != cb)
            return ca < cb ? -1 : 1;
        ++i;
        ++j;
    }
    if (i < a.size() || j < b.size())
        return i < a.size() ? 1 : -1;
    const int c = a.compare(b);
    return c < 0 ? -1 : c > 0 ? 1 : 0;
}

std::shared_ptr<const Store> storeOf(const QStringList &ns)
{
    auto s = std::make_shared<Store>();
    s->folder = QStringLiteral("/x");
    const HideRules rules;
    for (const QString &n : ns)
        s->items.push_back(makeEntry(n, false, rules));
    return s;
}

QStringList viewNames(const View &v)
{
    QStringList out;
    for (int r = 0; r < v.size(); ++r)
        out << v.at(r).name;
    return out;
}

// replays steps on a plain list the way a view sees them and checks each step lands on the View it names
void disk()
{
    QTest::addColumn<bool>("inotify");
    QTest::newRow("inotify") << true;
    QTest::newRow("polling") << false;
}

void checkReplay(const ViewPtr &from, const ViewPtr &to, const std::vector<qint32> &remap, int *signalSteps = nullptr)
{
    QStringList rows = from ? viewNames(*from) : QStringList{};
    const std::vector<Step> steps = planSteps(from, to, remap);
    QVERIFY(!steps.empty());
    int n = 0;
    for (const Step &s : steps) {
        const QStringList after = viewNames(*s.after);
        switch (s.kind) {
        case Step::Remove:
            QCOMPARE(after.size(), rows.size() - (s.last - s.first + 1));
            rows.remove(s.first, s.last - s.first + 1);
            ++n;
            break;
        case Step::Insert:
            QCOMPARE(after.size(), rows.size() + (s.last - s.first + 1));
            for (int i = s.first; i <= s.last; ++i)
                rows.insert(i, after[i]);
            ++n;
            break;
        case Step::Reset:
        case Step::Layout:
            rows = after;
            ++n;
            break;
        case Step::Changed:
            QCOMPARE(after.size(), rows.size());
            for (int i = s.first; i <= s.last; ++i)
                rows[i] = after[i];
            ++n;
            break;
        case Step::Swap: break;
        }
        // every step keeps the rows it does not name where they were (a tail resize before a layout change too):
        // views and QAbstractItemModelTester read the neighbours of an insert or remove across it
        QCOMPARE(rows, after);
    }
    QVERIFY(steps.back().after == to);
    QCOMPARE(rows, viewNames(*to));
    if (signalSteps)
        *signalSteps = n;
}

} // namespace

class TstFolderModel : public QObject
{
    Q_OBJECT
private slots:
    void naturalKeysMatchTheReference()
    {
        const QList<QString> fixed = {QStringLiteral("ep2"), QStringLiteral("ep10"), QStringLiteral("Ep3"), QStringLiteral("a01"),
                                      QStringLiteral("a1"), QStringLiteral("a001b"), QStringLiteral("a"), QStringLiteral("A"),
                                      QStringLiteral("第2集"), QStringLiteral("第10集"), QStringLiteral("第02集"), QStringLiteral("会议纪要"),
                                      QStringLiteral("会议"), QStringLiteral("x 9.txt"), QStringLiteral("x 10.txt"), QStringLiteral("x_9"),
                                      QStringLiteral("0"), QStringLiteral("00"), QStringLiteral(""), QStringLiteral("Ärger"), QStringLiteral("ärger2")};
        for (const QString &a : fixed)
            for (const QString &b : fixed)
                QCOMPARE(naturalCompare(a, b), referenceCompare(a, b));
        // random names over letters, ASCII digits, zeros, CJK, punctuation
        const QString alphabet = QStringLiteral("aAbZz0019 ._-中文年会议ßÄ");
        QRandomGenerator rng(42);
        QStringList pool;
        for (int i = 0; i < 3000; ++i) {
            QString s;
            const int len = rng.bounded(0, 9);
            for (int k = 0; k < len; ++k)
                s += alphabet[rng.bounded(alphabet.size())];
            pool << s;
        }
        for (int i = 0; i + 1 < pool.size(); ++i) {
            const QString &a = pool[i];
            const QString &b = pool[i + 1];
            QCOMPARE(naturalCompare(a, b), referenceCompare(a, b));
            const int keys = naturalSortKey(a).compare(naturalSortKey(b));
            if (keys != 0)
                QCOMPARE(keys < 0 ? -1 : 1, referenceCompare(a, b));
        }
    }

    void sortsChineseAndNumbers()
    {
        QTemporaryDir d;
        const QStringList ordered = {QStringLiteral("第2集.mp4"), QStringLiteral("第10集.mp4"), QStringLiteral("第100集.mp4"),
                                     QStringLiteral("截图 2.png"), QStringLiteral("截图 11.png"), QStringLiteral("项目A"),
                                     QStringLiteral("项目b"), QStringLiteral("项目C")};
        QStringList shuffled = ordered;
        std::reverse(shuffled.begin(), shuffled.end());
        for (const QString &n : shuffled)
            touch(QDir(d.path()).filePath(n));
        FolderModel m;
        m.setFolder(d.path());
        QVERIFY(settle(m));
        // Chinese characters by code point (as before; the locale's pinyin collation is not used), digit runs
        // by value, ASCII letters case-insensitively
        QStringList expected = ordered;
        std::sort(expected.begin(), expected.end(), [](const QString &a, const QString &b) { return referenceCompare(a, b) < 0; });
        QCOMPARE(names(m), expected);
        QVERIFY(names(m).indexOf(QStringLiteral("第2集.mp4")) < names(m).indexOf(QStringLiteral("第10集.mp4")));
        QVERIFY(names(m).indexOf(QStringLiteral("第10集.mp4")) < names(m).indexOf(QStringLiteral("第100集.mp4")));
        QVERIFY(names(m).indexOf(QStringLiteral("项目A")) < names(m).indexOf(QStringLiteral("项目b")));
    }

    void listsFiltersAndSorts()
    {
        QTemporaryDir d;
        QDir dir(d.path());
        dir.mkdir(QStringLiteral("zdir"));
        dir.mkdir(QStringLiteral("node_modules"));
        for (const char *n : {"ep10.png", "ep2.png", "notes.txt", ".secret"})
            touch(dir.filePath(QString::fromLatin1(n)));
        touch(dir.filePath(QStringLiteral("big.txt")), QByteArray(5000, 'x'));

        FolderModel m;
        QAbstractItemModelTester tester(&m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy listed(&m, &FolderModel::listed);
        m.setFolder(d.path());
        QVERIFY(settle(m));
        QVERIFY(listed.count() >= 1);
        QVERIFY(!m.loading());
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir"), QStringLiteral("big.txt"), QStringLiteral("ep2.png"),
                                        QStringLiteral("ep10.png"), QStringLiteral("notes.txt")}));
        QCOMPARE(m.hiddenCount(), 2);

        m.setShowHidden(true);
        m.setShowNoise(true);
        QVERIFY(settle(m));
        QCOMPARE(m.rowCount(), 7);
        QCOMPARE(m.hiddenCount(), 0);
        m.setShowHidden(false);
        m.setShowNoise(false);

        FileFilter png;
        png.patterns.append({FilterPattern::Glob, QStringLiteral("*.png")});
        m.setTypeFilter(png);
        QVERIFY(settle(m));
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir"), QStringLiteral("ep2.png"), QStringLiteral("ep10.png")}));

        FileFilter text;
        text.patterns.append({FilterPattern::Mime, QStringLiteral("text/plain")});
        m.setTypeFilter(text);
        QVERIFY(settle(m));
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir"), QStringLiteral("big.txt"), QStringLiteral("notes.txt")}));
        m.setTypeFilter(png);

        m.setFilterText(QStringLiteral("10"));
        QVERIFY(settle(m));
        QCOMPARE(names(m), (QStringList{QStringLiteral("ep10.png")}));
        m.setFilterText({});

        m.sortBy(QStringLiteral("name"), false);
        QVERIFY(settle(m));
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir"), QStringLiteral("ep10.png"), QStringLiteral("ep2.png")}));

        m.setTypeFilter({});
        m.sortBy(QStringLiteral("size"), false);
        QVERIFY(settle(m));
        QCOMPARE(names(m).mid(0, 2), (QStringList{QStringLiteral("zdir"), QStringLiteral("big.txt")}));
        QCOMPARE(m.indexOfName(QStringLiteral("big.txt")), 1);
        QCOMPARE(m.data(m.index(1), FolderModel::SizeRole).toLongLong(), 5000);
        QCOMPARE(m.data(m.index(1), FolderModel::MimeRole).toString(), QStringLiteral("text/plain"));
        QCOMPARE(m.data(m.index(1), FolderModel::PathRole).toString(), dir.filePath(QStringLiteral("big.txt")));
        QVERIFY(m.data(m.index(1), FolderModel::ModifiedRole).toDateTime().isValid());

        m.sortBy(QStringLiteral("type"), true);
        QVERIFY(settle(m));
        QCOMPARE(names(m).first(), QStringLiteral("zdir"));
        QVERIFY(names(m).indexOf(QStringLiteral("ep2.png")) < names(m).indexOf(QStringLiteral("big.txt"))); // image/png < text/plain

        m.sortBy(QStringLiteral("name"), true);
        m.setDirectoriesOnly(true);
        QVERIFY(settle(m));
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir")}));
        QCOMPARE(m.get(0).value(QStringLiteral("isDir")).toBool(), true);
    }

    void hiddenRules()
    {
        QTemporaryDir d;
        QDir dir(d.path());
        for (const char *n : {"a.o", "b.pyc", ".hidden", "keep.c", "Thumbs.db"})
            touch(dir.filePath(QString::fromLatin1(n)));
        dir.mkdir(QStringLiteral("__pycache__"));
        dir.mkdir(QStringLiteral(".git"));
        FolderModel m;
        m.setFolder(d.path());
        QVERIFY(settle(m));
        QCOMPARE(names(m), QStringList{QStringLiteral("keep.c")});
        QCOMPARE(m.hiddenCount(), 6);
        m.setShowNoise(true);
        QVERIFY(settle(m));
        QCOMPARE(names(m), (QStringList{QStringLiteral("__pycache__"), QStringLiteral("a.o"), QStringLiteral("b.pyc"),
                                        QStringLiteral("keep.c"), QStringLiteral("Thumbs.db")}));
        QCOMPARE(m.hiddenCount(), 2);
        QCOMPARE(m.data(m.index(1), FolderModel::DimRole).toBool(), true);
        m.setShowHidden(true);
        QVERIFY(settle(m));
        QCOMPARE(m.rowCount(), 7);
        QCOMPARE(names(m).first(), QStringLiteral(".git"));
    }

    void firstBatchArrivesBeforeTheRest()
    {
        QTemporaryDir d;
        const int n = 6000;
        for (int i = 0; i < n; ++i)
            touch(QDir(d.path()).filePath(QStringLiteral("f%1.txt").arg(i)), {});
        FolderModel m;
        QAbstractItemModelTester tester(&m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QList<int> counts;
        bool loadingAtFirst = false;
        auto seen = [&] {
            if (m.rowCount() == 0)
                return; // setFolder's own reset to empty
            if (counts.isEmpty())
                loadingAtFirst = m.loading();
            counts << m.rowCount();
        };
        connect(&m, &QAbstractItemModel::modelReset, this, seen);
        connect(&m, &QAbstractItemModel::rowsInserted, this, seen);
        connect(&m, &QAbstractItemModel::layoutChanged, this, seen);
        m.setFolder(d.path());
        QVERIFY(settle(m, 20000));
        QVERIFY(!counts.isEmpty());
        QCOMPARE(counts.first(), FolderWorker::kFirstBatch); // the first screenful, while still reading
        QVERIFY(loadingAtFirst);
        QCOMPARE(m.rowCount(), n);
        // sorted in the end, whatever order the batches came in
        const QStringList got = names(m);
        for (int i = 1; i < got.size(); ++i)
            QVERIFY2(naturalCompare(got[i - 1], got[i]) < 0, qPrintable(got[i - 1] + QLatin1String(" / ") + got[i]));
        QVERIFY(m.data(m.index(0), FolderModel::ModifiedRole).toDateTime().isValid()); // stat'ed after the names
    }

    void staleFolderIsDropped()
    {
        QTemporaryDir a, b;
        for (int i = 0; i < 3000; ++i)
            touch(QDir(a.path()).filePath(QStringLiteral("old%1").arg(i)), {});
        touch(QDir(b.path()).filePath(QStringLiteral("new1")));
        touch(QDir(b.path()).filePath(QStringLiteral("new2")));
        FolderModel m;
        QAbstractItemModelTester tester(&m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        bool sawOld = false;
        auto check = [&] {
            for (int i = 0; i < m.rowCount(); ++i)
                sawOld |= m.data(m.index(i), FolderModel::NameRole).toString().startsWith(QLatin1String("old"));
        };
        m.setFolder(a.path());
        // the worker is busy with a; its batches are on their way when b is asked for
        QTest::qWait(1);
        connect(&m, &QAbstractItemModel::modelReset, this, check);
        connect(&m, &QAbstractItemModel::rowsInserted, this, check);
        connect(&m, &QAbstractItemModel::layoutChanged, this, check);
        m.setFolder(b.path());
        QCOMPARE(m.rowCount(), 0);
        QVERIFY(settle(m));
        QTest::qWait(50);
        QVERIFY(!sawOld);
        QCOMPARE(names(m), (QStringList{QStringLiteral("new1"), QStringLiteral("new2")}));
    }

    void sortSwitchDoesNotBlock()
    {
        QTemporaryDir d;
        for (int i = 0; i < 2000; ++i)
            touch(QDir(d.path()).filePath(QStringLiteral("f%1").arg(i)), QByteArray(i % 97, 'x'));
        FolderModel m;
        m.setFolder(d.path());
        QVERIFY(settle(m));
        const QStringList before = names(m);
        QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
        QSignalSpy layout(&m, &QAbstractItemModel::layoutChanged);
        m.sortBy(QStringLiteral("size"), true);
        QCOMPARE(names(m), before); // returned at once; the worker sorts
        QCOMPARE(m.sortKey(), QStringLiteral("size"));
        QVERIFY(settle(m));
        QCOMPARE(layout.count(), 1); // one sort-hint layout change, no reset: views keep their scroll position
        QCOMPARE(reset.count(), 0);
        for (int i = 1; i < m.rowCount(); ++i)
            QVERIFY(m.data(m.index(i - 1), FolderModel::SizeRole).toLongLong() <= m.data(m.index(i), FolderModel::SizeRole).toLongLong());
        // the newest of several quick requests wins
        m.sortBy(QStringLiteral("name"), false);
        m.sortBy(QStringLiteral("name"), true);
        m.setFilterText(QStringLiteral("f1"));
        QVERIFY(settle(m));
        QCOMPARE(names(m).first(), QStringLiteral("f1"));
        QVERIFY(names(m).size() < 2000);
    }

    void cleanup() { FolderWorker::setInotifyAvailable(true); }

    // with inotify, and polling as when inotify_init1 fails (EMFILE: the user's instances used up)
    void followsTheDiskByName_data() { disk(); }
    void followsTheDiskByName()
    {
        QFETCH(bool, inotify);
        FolderWorker::setInotifyAvailable(inotify);
        QTemporaryDir d;
        QDir dir(d.path());
        for (int i = 0; i < 500; ++i)
            touch(dir.filePath(QStringLiteral("f%1.txt").arg(i)));
        FolderModel m;
        QAbstractItemModelTester tester(&m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy listed(&m, &FolderModel::listed);
        m.setFolder(d.path());
        QVERIFY(settle(m));
        listed.clear();
        QSignalSpy inserted(&m, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&m, &QAbstractItemModel::rowsRemoved);
        QSignalSpy changed(&m, &QAbstractItemModel::dataChanged);
        QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
        QSignalSpy layout(&m, &QAbstractItemModel::layoutChanged);

        touch(dir.filePath(QStringLiteral("f250a.txt")));
        QVERIFY(listed.wait(3000));
        QCOMPARE(inserted.count(), 1);
        const int at = inserted.first().at(1).toInt();
        QCOMPARE(inserted.first().at(2).toInt(), at); // one row
        QCOMPARE(m.data(m.index(at), FolderModel::NameRole).toString(), QStringLiteral("f250a.txt"));
        QCOMPARE(m.rowCount(), 501);

        const int row = m.indexOfName(QStringLiteral("f7.txt"));
        touch(dir.filePath(QStringLiteral("f7.txt")), QByteArray(1234, 'y'));
        QTRY_COMPARE_WITH_TIMEOUT(m.data(m.index(row), FolderModel::SizeRole).toLongLong(), 1234, 3000);
        QVERIFY(changed.count() >= 1);
        for (const auto &c : changed) {
            QCOMPARE(c.at(0).value<QModelIndex>().row(), row); // only that row
            const auto roles = c.at(2).value<QList<int>>(); // and only the roles a size or date shows in
            QVERIFY(roles.contains(FolderModel::SizeRole) && !roles.contains(FolderModel::NameRole)
                    && !roles.contains(FolderModel::SourceRole));
        }

        QVERIFY(QFile::remove(dir.filePath(QStringLiteral("f3.txt"))));
        QTRY_COMPARE_WITH_TIMEOUT(m.rowCount(), 500, 3000);
        QCOMPARE(removed.count(), 1);
        QCOMPARE(m.indexOfName(QStringLiteral("f3.txt")), -1);

        QVERIFY(QFile::rename(dir.filePath(QStringLiteral("f4.txt")), dir.filePath(QStringLiteral("zz.txt"))));
        QTRY_COMPARE_WITH_TIMEOUT(m.indexOfName(QStringLiteral("zz.txt")), 499, 3000);
        QCOMPARE(m.indexOfName(QStringLiteral("f4.txt")), -1);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(layout.count(), 0);

        // a burst of new files lands as one update
        listed.clear();
        for (int i = 0; i < 50; ++i)
            touch(dir.filePath(QStringLiteral("burst%1").arg(i)));
        QTRY_COMPARE_WITH_TIMEOUT(m.rowCount(), 550, 3000);
        QVERIFY(listed.count() <= 3);
    }

    // polling, a folder above kPollStatAll: a file rewritten in place (the folder's own date does not move) is seen
    // within a turn of the looks, and one written again shortly after on the next look
    void pollingSeesRewritesInABigFolder()
    {
        FolderWorker::setInotifyAvailable(false);
        QTemporaryDir d;
        QDir dir(d.path());
        const int n = FolderWorker::kPollStatAll + 1000;
        const QDateTime old = QDateTime::currentDateTime().addYears(-3);
        for (int i = 0; i < n; ++i) {
            const QString path = dir.filePath(QStringLiteral("f%1").arg(i));
            touch(path);
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(old, QFileDevice::FileModificationTime));
        }
        FolderModel m;
        m.setFolder(d.path());
        QVERIFY(settle(m));
        QCOMPARE(m.rowCount(), n);
        QSignalSpy listed(&m, &FolderModel::listed);
        const int looks = (n + FolderWorker::kPollStatAll - 1) / FolderWorker::kPollStatAll;
        const int turn = looks * FolderWorker::kPollMs + 1500;
        for (const QString &name : {QStringLiteral("f5"), QStringLiteral("f2900")}) {
            const int row = m.indexOfName(name);
            touch(dir.filePath(name), QByteArray(777, 'y'));
            QTRY_COMPARE_WITH_TIMEOUT(m.data(m.index(row), FolderModel::SizeRole).toLongLong(), 777, turn);
            touch(dir.filePath(name), QByteArray(4321, 'z'));
            QTRY_COMPARE_WITH_TIMEOUT(m.data(m.index(row), FolderModel::SizeRole).toLongLong(), 4321,
                                      FolderWorker::kPollMs + 1500);
        }
        QCOMPARE(m.rowCount(), n);
        QVERIFY(listed.count() >= 4);
    }

    void emptiedAndDeletedFolder_data() { disk(); }
    void emptiedAndDeletedFolder()
    {
        QFETCH(bool, inotify);
        FolderWorker::setInotifyAvailable(inotify);
        QTemporaryDir d;
        const QString sub = QDir(d.path()).filePath(QStringLiteral("sub"));
        QDir().mkdir(sub);
        touch(QDir(sub).filePath(QStringLiteral("a")));
        FolderModel m;
        m.setFolder(sub);
        QVERIFY(settle(m));
        QCOMPARE(m.rowCount(), 1);
        QVERIFY(QDir(sub).removeRecursively());
        QTRY_COMPARE_WITH_TIMEOUT(m.error(), QStringLiteral("not-found"), 3000);
        QCOMPARE(m.rowCount(), 0);
        // the folder comes back under the same name: seen again, and followed from then on
        QDir().mkdir(sub);
        touch(QDir(sub).filePath(QStringLiteral("b")));
        QTRY_COMPARE_WITH_TIMEOUT(m.rowCount(), 1, 3000);
        QCOMPARE(m.error(), QString());
        touch(QDir(sub).filePath(QStringLiteral("c")));
        QTRY_COMPARE_WITH_TIMEOUT(m.rowCount(), 2, 3000);
    }

    void missingAndDeniedFolder()
    {
        FolderModel m;
        QSignalSpy listed(&m, &FolderModel::listed);
        m.setFolder(QStringLiteral("/nonexistent/erabu"));
        QVERIFY(listed.wait(3000));
        QCOMPARE(m.error(), QStringLiteral("not-found"));
        if (geteuid() != 0) {
            QTemporaryDir d;
            const QString locked = QDir(d.path()).filePath(QStringLiteral("locked"));
            QDir().mkdir(locked);
            QFile::setPermissions(locked, {});
            m.setFolder(locked);
            QVERIFY(listed.wait(3000));
            QCOMPARE(m.error(), QStringLiteral("denied"));
            QFile::setPermissions(locked, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
    }

    void reloadKeepsRowsAndDiffs()
    {
        QTemporaryDir d;
        for (int i = 0; i < 100; ++i)
            touch(QDir(d.path()).filePath(QStringLiteral("f%1").arg(i)));
        FolderModel m;
        QAbstractItemModelTester tester(&m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        m.setFolder(d.path());
        QVERIFY(settle(m));
        QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
        m.reload();
        QVERIFY(settle(m));
        QCOMPARE(m.rowCount(), 100);
        QCOMPARE(reset.count(), 0);
    }

    void stepsReplayExactly()
    {
        // the planner, without threads: every step lands on the View it names
        std::vector<QString> mimes;
        const ViewParams p;
        const QStringList base = {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d"), QStringLiteral("e")};
        const auto s0 = storeOf(base);
        const ViewPtr v0 = buildView(s0, p, mimes);

        // appended entries: precise inserts when few runs
        auto s1 = std::make_shared<Store>(*s0);
        s1->items.push_back(makeEntry(QStringLiteral("bb"), false, HideRules()));
        s1->items.push_back(makeEntry(QStringLiteral("zz"), false, HideRules()));
        const ViewPtr v1 = buildView(s1, p, mimes);
        int n = 0;
        checkReplay(v0, v1, {}, &n);
        QCOMPARE(n, 2);
        QCOMPARE(planSteps(v0, v1, {}).back().kind, Step::Insert);

        // a listing batch: many rows in few runs land at the tail and one layout change, not as run after run
        QStringList batch = base;
        for (int i = 0; i < 1000; ++i)
            batch << QStringLiteral("c%1").arg(i, 4, 10, QLatin1Char('0'));
        const ViewPtr vMany = buildView(storeOf(batch), p, mimes);
        const auto stMany = planSteps(v0, vMany, {});
        QCOMPARE(stMany.back().kind, Step::Layout);
        QVERIFY(std::none_of(stMany.cbegin(), stMany.cend(), [&](const Step &s) {
            return s.kind == Step::Insert && s.first < v0->size(); // nothing inserted among the rows a view shows
        }));
        checkReplay(v0, vMany, {});

        // removals with a remap
        const auto s2 = storeOf({QStringLiteral("a"), QStringLiteral("c"), QStringLiteral("e")});
        const ViewPtr v2 = buildView(s2, p, mimes);
        checkReplay(v0, v2, {0, -1, 1, -1, 2}, &n);
        QCOMPARE(n, 2);

        // changed data only: dataChanged for that row
        auto s3 = std::make_shared<Store>(*s0);
        s3->items[2].size = 99;
        s3->items[2].statted = true;
        const ViewPtr v3 = buildView(s3, p, mimes);
        const auto st = planSteps(v0, v3, {});
        QCOMPARE(int(st.size()), 1);
        QCOMPARE(st[0].kind, Step::Changed);
        QCOMPARE(st[0].first, 2);
        QCOMPARE(st[0].last, 2);

        // a new order: one layout change
        ViewParams desc = p;
        desc.ascending = false;
        const ViewPtr v4 = buildView(s0, desc, mimes);
        const auto st4 = planSteps(v0, v4, {});
        QCOMPARE(int(st4.size()), 1);
        QCOMPARE(st4[0].kind, Step::Layout);

        // many scattered inserts: tail insert + layout
        QStringList many;
        for (int i = 0; i < 200; ++i)
            many << QStringLiteral("n%1").arg(i);
        auto s5 = std::make_shared<Store>(*storeOf(many));
        const ViewPtr v5a = buildView(s5, p, mimes);
        auto s6 = std::make_shared<Store>(*s5);
        for (int i = 0; i < 200; ++i)
            s6->items.push_back(makeEntry(QStringLiteral("n%1x").arg(i), false, HideRules()));
        const ViewPtr v6 = extendView(v5a, s6, 200, p, mimes);
        QCOMPARE(viewNames(*v6), viewNames(*buildView(s6, p, mimes)));
        const auto st6 = planSteps(v5a, v6, {});
        QCOMPARE(int(st6.size()), 2);
        QCOMPARE(st6[0].kind, Step::Insert);
        QCOMPARE(st6[0].first, 200);
        QCOMPARE(st6[1].kind, Step::Layout);
        checkReplay(v5a, v6, {});

        // from nothing and to nothing
        QCOMPARE(planSteps(nullptr, v0, {}).front().kind, Step::Reset);
        const ViewPtr empty = buildView(storeOf({}), p, mimes);
        QCOMPARE(planSteps(v0, empty, std::vector<qint32>(5, -1)).front().kind, Step::Remove);
    }
};

QTEST_MAIN(TstFolderModel)
#include "tst_foldermodel.moc"
