// Readers for user-places.xbel, recently-used.xbel, kdeglobals and mountinfo; hide rules; the view store
#include "DesktopFiles.h"
#include "HideRules.h"
#include "Mounts.h"
#include "ViewStore.h"
#include "fixtures.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QString write(const QTemporaryDir &dir, const QString &name, const QByteArray &body)
{
    const QString p = dir.filePath(name);
    QFile f(p);
    f.open(QIODevice::WriteOnly);
    f.write(body);
    return p;
}

} // namespace

class TstDesktopFiles : public QObject
{
    Q_OBJECT
private slots:
    void places()
    {
        QTemporaryDir d;
        const QString p = write(d, QStringLiteral("p.xbel"), kPlacesXbel);
        const QList<Place> pl = readPlaces(p);
        QCOMPARE(pl.size(), 2);
        QCOMPARE(pl[0].path, QStringLiteral("/home/hx"));
        QCOMPARE(pl[0].icon, QStringLiteral("user-home"));
        QVERIFY(pl[0].system);
        QCOMPARE(pl[1].path, QStringLiteral("/home/hx/下载"));
        QVERIFY(readPlaces(d.filePath(QStringLiteral("missing"))).isEmpty());
    }

    void recent()
    {
        QTemporaryDir d;
        const QString p = write(d, QStringLiteral("r.xbel"), kRecentXbel);
        const QList<RecentFile> r = readRecent(p, 10);
        QCOMPARE(r.size(), 2);
        QCOMPARE(r[0].path, QStringLiteral("/b.txt"));
        QCOMPARE(r[1].path, QStringLiteral("/a.txt"));
        QCOMPARE(readRecent(p, 1).size(), 1);
    }

    void kdeConfig()
    {
        QTemporaryDir d;
        const QString p = write(d, QStringLiteral("kdeglobals"), "[General]\nShow hidden files=false\n\n"
                                                                 "[KFileDialog Settings]\nShow hidden files[$e]=true\n[Icons]\nTheme=Papirus\n");
        QCOMPARE(readKdeConfig(p, QStringLiteral("KFileDialog Settings"), QStringLiteral("Show hidden files")), QStringLiteral("true"));
        QCOMPARE(readKdeConfig(p, QStringLiteral("Icons"), QStringLiteral("Theme")), QStringLiteral("Papirus"));
        QCOMPARE(readKdeConfig(p, QStringLiteral("Icons"), QStringLiteral("Nope")), QString());
    }

    // Arke kde_icon_theme (crates/platform/src/linux/icons.rs:426-432): the first kdeglobals in the XDG config
    // dirs that names a theme; Plasma writes the user's choice to ~/.config/kdedefaults (in $XDG_CONFIG_DIRS)
    void iconThemeFromConfigDirs()
    {
        QTemporaryDir home, defaults;
        const QByteArray oldHome = qgetenv("XDG_CONFIG_HOME"), oldDirs = qgetenv("XDG_CONFIG_DIRS");
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(home.path()));
        qputenv("XDG_CONFIG_DIRS", QFile::encodeName(defaults.path()));
        write(home, QStringLiteral("kdeglobals"), "[General]\nColorScheme=BreezeDark\n");
        write(defaults, QStringLiteral("kdeglobals"), "[Icons]\nTheme=breeze-dark\n");
        QCOMPARE(kdeIconTheme(), QStringLiteral("breeze-dark"));
        write(home, QStringLiteral("kdeglobals"), "[Icons]\nTheme=Papirus\n");
        QCOMPARE(kdeIconTheme(), QStringLiteral("Papirus"));
        qputenv("XDG_CONFIG_HOME", oldHome);
        qputenv("XDG_CONFIG_DIRS", oldDirs);
    }

    void hideRules()
    {
        const HideRules r;
        QVERIFY(r.hides(QStringLiteral("node_modules")));
        QVERIFY(r.hides(QStringLiteral("x.pyc")));
        QVERIFY(!r.hides(QStringLiteral("src")));
        QVERIFY(!r.hides(QStringLiteral("node_modules2")));
    }

    void viewStore()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("s/views.json"));
        {
            ViewStore s(file);
            s.setFolderView(QStringLiteral("/a"), FolderView{QStringLiteral("size"), false, QStringLiteral("grid"), 192});
            s.setLastFolder(QStringLiteral("firefox"), QStringLiteral("/a"));
            QVERIFY(s.save());
        }
        ViewStore s(file);
        QCOMPARE(s.folderView(QStringLiteral("/a")).view, QStringLiteral("grid"));
        QCOMPARE(s.folderView(QStringLiteral("/a")).icon, 192); // Arke's extra large icons, kept per folder
        QCOMPARE(s.folderView(QStringLiteral("/b")).icon, 88); // a folder never set: large icons (Arke's default)
        QVERIFY(!s.folderView(QStringLiteral("/a")).ascending);
        QCOMPARE(s.folderView(QStringLiteral("/b")), FolderView{});
        QCOMPARE(s.lastFolder(QStringLiteral("firefox")), QStringLiteral("/a"));
        for (int i = 0; i < ViewStore::maxFolders + 20; ++i)
            s.setFolderView(QStringLiteral("/d%1").arg(i), FolderView{QStringLiteral("size"), true, QStringLiteral("list")});
        QCOMPARE(s.folderView(QStringLiteral("/a")), FolderView{}); // oldest dropped
        QCOMPARE(s.folderView(QStringLiteral("/d%1").arg(ViewStore::maxFolders + 19)).sort, QStringLiteral("size"));
    }

    void mounts()
    {
        const QByteArray info =
            "22 1 259:2 / / rw,relatime shared:1 - btrfs /dev/nvme0n1p2 rw\n"
            "90 22 8:17 / /run/media/hx/My\\040Disk rw,nosuid shared:50 - exfat /dev/sdb1 rw\n"
            "91 22 0:50 / /run/media/hx/net rw - fuse.sshfs host:/ rw\n"
            "92 22 8:18 /sub /mnt/bind rw - ext4 /dev/sdb2 rw\n"
            "93 22 8:19 / /mnt/data rw - ext4 /dev/sdc1 rw\n";
        const QList<Mount> m = parseMountInfo(info);
        QCOMPARE(m.size(), 2);
        QCOMPARE(m[0].path, QStringLiteral("/run/media/hx/My Disk"));
        QCOMPARE(m[0].label, QStringLiteral("My Disk"));
        QCOMPARE(m[1].path, QStringLiteral("/mnt/data"));
    }
};

QTEST_GUILESS_MAIN(TstDesktopFiles)
#include "tst_desktopfiles.moc"
