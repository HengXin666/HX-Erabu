// Readers for user-places.xbel, recently-used.xbel, kdeglobals and mountinfo; hide rules; the view store
#include "DesktopFiles.h"
#include "HideRules.h"
#include "Mounts.h"
#include "ViewStore.h"
#include "fixtures.h"

#include <QDir>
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

void writeFile(const QString &path, const QByteArray &body)
{
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write(body);
}

} // namespace

class TstDesktopFiles : public QObject
{
    Q_OBJECT
private slots:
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

    // Arke crates/platform/src/linux/bookmarks.rs tests
    void bookmarkLinesGiveLocalPathsInOrder()
    {
        const QString text = QStringLiteral("file:///home/me/Projects\n"
                                            "file:///home/me/My%20Music Tunes\n"
                                            "\n"
                                            "sftp://host/srv Server\n"
                                            "smb://nas/share\n"
                                            "file:///home/me/Projects Again\n"
                                            "file:///mnt/%E6%96%87%E4%BB%B6\n");
        QCOMPARE(parseGtkBookmarks(text), (QStringList{"/home/me/Projects", "/home/me/My Music", QStringLiteral("/mnt/文件")}));
    }

    void theBookmarksFileIsFoundUnderConfigThenInTheOldPlace()
    {
        QTemporaryDir dir;
        const QString config = dir.filePath("cfg"), home = dir.filePath("home");
        QDir().mkpath(config + "/gtk-3.0");
        QDir().mkpath(home);
        QCOMPARE(readGtkBookmarks(config, home), QStringList{});
        writeFile(home + "/.gtk-bookmarks", "file:///old\n");
        QCOMPARE(readGtkBookmarks(config, home), QStringList{"/old"});
        writeFile(config + "/gtk-3.0/bookmarks", "file:///new Label\n");
        QCOMPARE(readGtkBookmarks(config, home), QStringList{"/new"});
    }

    // Arke crates/platform/src/linux/mounts.rs tests, the same table
    static QByteArray arkeMountInfo()
    {
        return "22 1 259:2 / / rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw,errors=remount-ro\n"
               "23 22 0:21 / /proc rw,nosuid shared:12 - proc proc rw\n"
               "24 22 259:1 / /boot/efi rw,relatime shared:30 - vfat /dev/nvme0n1p1 rw,fmask=0077\n"
               "25 22 8:17 / /mnt/hdd16tb_01 rw,relatime shared:31 - ext4 /dev/sdb1 rw\n"
               "26 22 7:0 / /snap/bare/5 ro,nodev shared:32 - squashfs /dev/loop0 ro\n"
               "27 22 8:33 / /media/me/My\\040Stick rw,nosuid shared:40 - vfat /dev/sdc1 rw,uid=1000\n"
               "28 22 0:50 / /home/me/nas rw,relatime shared:41 - nfs4 nas:/export rw,vers=4.2\n"
               "29 22 0:51 / /srv/data rw shared:42 master:1 - xfs /dev/sdd1 rw,x-gvfs-show\n"
               "30 22 0:52 / /home/me/.cache/doc rw shared:43 - fuse.portal portal rw\n"
               "31 22 8:49 / /mnt/.hidden rw shared:44 - ext4 /dev/sde1 rw\n";
    }

    void mountinfoLinesGiveTheirMount()
    {
        const QList<Mount> m = parseMountInfo(arkeMountInfo());
        QCOMPARE(m.size(), 10);
        QCOMPARE(m[5].path, QStringLiteral("/media/me/My Stick"));
        QCOMPARE(m[5].fsType, QStringLiteral("vfat"));
        QCOMPARE(m[5].device, QStringLiteral("/dev/sdc1"));
        QVERIFY(m[5].options.contains(QStringLiteral("uid=1000")));
        QCOMPARE(m[7].fsType, QStringLiteral("xfs")); // optional fields (master:1) don't shift the rest
        QVERIFY(m[6].isNetwork());
        QVERIFY(!m[3].isNetwork());
    }

    void theUserSeesTheRootAndDisksButNotTheSystem()
    {
        QStringList listed;
        for (const Mount &m : parseMountInfo(arkeMountInfo()))
            if (m.isListed(QStringLiteral("/home/me")))
                listed << m.path;
        QCOMPARE(listed, (QStringList{"/", "/mnt/hdd16tb_01", "/media/me/My Stick", "/home/me/nas", "/srv/data"}));
    }

    void drivesPutTheRootFirstAndShareTheirSource()
    {
        // the root mounted last still comes first; a point mounted twice shows its last mount
        const QByteArray info = "25 22 8:17 / /mnt/a rw - ext4 /dev/sdb1 rw\n"
                                "22 1 259:2 / / rw - btrfs /dev/nvme0n1p2 rw\n"
                                "28 22 0:50 / /home/me/nas rw - nfs4 nas:/export rw\n"
                                "40 25 8:18 / /mnt/a rw - ext4 /dev/sdb2 rw\n";
        const QList<Drive> d = listedDrives(parseMountInfo(info), QStringLiteral("/home/me"),
                                            [](const QString &dev) { return dev == QLatin1String("/dev/sdb2") ? QStringLiteral("Data") : QString(); });
        QCOMPARE(d.size(), 3);
        QVERIFY(d[0].root);
        QCOMPARE(d[0].path, QStringLiteral("/"));
        QCOMPARE(d[1].path, QStringLiteral("/home/me/nas"));
        QVERIFY(d[1].remote);
        QCOMPARE(d[1].label, QStringLiteral("nas:/export"));
        QCOMPARE(d[2].path, QStringLiteral("/mnt/a"));
        QCOMPARE(d[2].label, QStringLiteral("Data"));
        QVERIFY(!d[2].remote);
    }

    void escapesAreUndone()
    {
        QCOMPARE(udevUnescape(QStringLiteral("My\\x20Disk")), QStringLiteral("My Disk"));
        QCOMPARE(udevUnescape(QStringLiteral("a\\xZZ")), QStringLiteral("a\\xZZ"));
    }

    void deviceLabelFollowsTheByLabelLinks()
    {
        QTemporaryDir dir;
        QVERIFY(QFile(dir.filePath("sdz1")).open(QIODevice::WriteOnly));
        QDir().mkpath(dir.filePath("by-label"));
        QVERIFY(QFile::link(dir.filePath("sdz1"), dir.filePath("by-label/My\\x20Disk")));
        QCOMPARE(deviceLabel(dir.filePath("sdz1"), dir.filePath("by-label")), QStringLiteral("My Disk"));
        QCOMPARE(deviceLabel(QStringLiteral("nas:/export"), dir.filePath("by-label")), QString());
    }

    // Arke crates/core/src/format.rs tests for format_size_base (base 1024)
    void sizesHaveOneDecimalOnlyBelowTen()
    {
        QCOMPARE(formatSize(0), QStringLiteral("0 B"));
        QCOMPARE(formatSize(1023), QStringLiteral("1023 B"));
        QCOMPARE(formatSize(1024), QStringLiteral("1.0 KB"));
        QCOMPARE(formatSize(1536), QStringLiteral("1.5 KB"));
        QCOMPARE(formatSize(10 * 1024), QStringLiteral("10 KB"));
        QCOMPARE(formatSize(qint64(9.5 * 1024 * 1024 * 1024)), QStringLiteral("9.5 GB"));
        QCOMPARE(formatSize(qint64(123) * 1024 * 1024 * 1024), QStringLiteral("123 GB"));
        QCOMPARE(formatSize(qint64(2) * 1024 * 1024 * 1024 * 1024), QStringLiteral("2.0 TB"));
    }

    void gvfsSharesAreNamedByServerAndShare()
    {
        QTemporaryDir dir;
        for (const char *n : {"smb-share:server=nas,share=media,user=bob", "smb-share:domain=W,server=pc%20one,share=d%24",
                              "mtp:host=phone", "sftp:host=srv"})
            QVERIFY(QDir().mkpath(dir.filePath(QString::fromUtf8(n))));
        const QList<Share> s = gvfsShares(dir.path());
        QCOMPARE(s.size(), 2);
        // in the order of their folders, as Arke's smb.rs sorts them
        QCOMPARE(s[0].server, QStringLiteral("pc one"));
        QCOMPARE(s[0].share, QStringLiteral("d$"));
        QVERIFY(s[0].folder.endsWith(QStringLiteral("share=d%24")));
        QCOMPARE(s[1].server, QStringLiteral("nas"));
        QCOMPARE(s[1].share, QStringLiteral("media"));
    }
};

QTEST_GUILESS_MAIN(TstDesktopFiles)
#include "tst_desktopfiles.moc"
