// FolderModel: async listing, filters, hidden and noise toggles, natural sort, live updates from inotify
#include "FolderModel.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QStringList names(const FolderModel &m)
{
    QStringList out;
    for (int i = 0; i < m.rowCount(); ++i)
        out << m.data(m.index(i), FolderModel::NameRole).toString();
    return out;
}

void touch(const QString &path)
{
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write("x");
}

} // namespace

class TstFolderModel : public QObject
{
    Q_OBJECT
private slots:
    void listsFiltersAndSorts()
    {
        QTemporaryDir d;
        QDir dir(d.path());
        dir.mkdir(QStringLiteral("zdir"));
        dir.mkdir(QStringLiteral("node_modules"));
        for (const char *n : {"ep10.png", "ep2.png", "notes.txt", ".secret"})
            touch(dir.filePath(QString::fromLatin1(n)));

        FolderModel m;
        QSignalSpy listed(&m, &FolderModel::listed);
        m.setFolder(d.path());
        QVERIFY(listed.wait(3000));
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir"), QStringLiteral("ep2.png"), QStringLiteral("ep10.png"), QStringLiteral("notes.txt")}));
        QCOMPARE(m.hiddenCount(), 2);

        m.setShowHidden(true);
        m.setShowNoise(true);
        QCOMPARE(m.rowCount(), 6);
        m.setShowHidden(false);
        m.setShowNoise(false);

        FileFilter png;
        png.patterns.append({FilterPattern::Glob, QStringLiteral("*.png")});
        m.setTypeFilter(png);
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir"), QStringLiteral("ep2.png"), QStringLiteral("ep10.png")}));

        m.setFilterText(QStringLiteral("10"));
        QCOMPARE(names(m), (QStringList{QStringLiteral("ep10.png")}));
        m.setFilterText({});

        m.sortBy(QStringLiteral("name"), false);
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir"), QStringLiteral("ep10.png"), QStringLiteral("ep2.png")}));

        m.setDirectoriesOnly(true);
        QCOMPARE(names(m), (QStringList{QStringLiteral("zdir")}));
        QCOMPARE(m.get(0).value(QStringLiteral("isDir")).toBool(), true);
    }

    void followsTheDisk()
    {
        QTemporaryDir d;
        FolderModel m;
        QSignalSpy listed(&m, &FolderModel::listed);
        m.setFolder(d.path());
        QVERIFY(listed.wait(3000));
        QCOMPARE(m.rowCount(), 0);
        QSignalSpy inserted(&m, &QAbstractItemModel::rowsInserted);
        touch(QDir(d.path()).filePath(QStringLiteral("new.txt")));
        QVERIFY(listed.wait(3000));
        QCOMPARE(names(m), QStringList{QStringLiteral("new.txt")});
        QVERIFY(QFile::remove(QDir(d.path()).filePath(QStringLiteral("new.txt"))));
        QVERIFY(listed.wait(3000));
        QCOMPARE(m.rowCount(), 0);
    }

    void missingFolder()
    {
        FolderModel m;
        QSignalSpy listed(&m, &FolderModel::listed);
        m.setFolder(QStringLiteral("/nonexistent/erabu"));
        QVERIFY(listed.wait(3000));
        QCOMPARE(m.error(), QStringLiteral("not-found"));
    }
};

QTEST_GUILESS_MAIN(TstFolderModel)
#include "tst_foldermodel.moc"
