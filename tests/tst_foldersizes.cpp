// FolderSizes: folder sizes walked in the background, shared between lists, asked only where wanted
#include "FolderSizes.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

void write(const QString &path, int bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray(bytes, 'x'));
}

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
};

QTEST_GUILESS_MAIN(TstFolderSizes)
#include "tst_foldersizes.moc"
