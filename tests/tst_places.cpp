// The sidebar's places without a desktop: KDE's places file read and changed in place, the mounts the sidebar
// lists (a mount table as the owner's machine has it), UDisks' answers reduced to what ejecting and the unmounted
// volumes need, the network location form and where gvfs shows a mount, and the favorites' tiles, list and groups
#include "Favorites.h"
#include "Mounts.h"
#include "NetPlaces.h"
#include "UDisksModel.h"
#include "UserPlaces.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

// KDE's file as Plasma writes it, trimmed: system items, two devices (one hidden), the user's own folder, and
// metadata this code never reads
#ifndef Q_MOC_RUN
#include "places_samples.h"
#endif

// the owner's mount table, the lines that matter: the disks, a bind mount in home and two elsewhere, mergerfs,
// tmpfs, an AppImage, the portal, docker's overlay and netns
const char *const mountinfo =
    "43 1 259:5 / / rw,relatime shared:1 - ext4 /dev/nvme1n1p4 rw\n"
    "40 43 0:9 / /dev rw,nosuid shared:2 - devtmpfs devtmpfs rw\n"
    "52 43 0:26 / /proc rw,nosuid shared:11 - proc proc rw\n"
    "53 43 0:30 / /run rw,nosuid,nodev shared:12 - tmpfs tmpfs rw\n"
    "64 43 259:7 / /boot rw,relatime shared:218 - vfat /dev/nvme1n1p6 rw\n"
    "71 43 259:3 / /data/nvme1_p2 rw,noatime shared:225 - ntfs3 /dev/nvme1n1p2 rw,uid=1000\n"
    "237 43 259:13 / /data/nvme0_p4 rw,noatime shared:232 - ntfs3 /dev/nvme0n1p4 rw\n"
    "281 43 259:6 / /data/games rw,relatime shared:246 - ext4 /dev/nvme1n1p5 rw\n"
    "288 43 0:54 / /data/library rw,relatime shared:253 - fuse.mergerfs library rw,user_id=0\n"
    "295 43 259:4 / /home rw,relatime shared:260 - ext4 /dev/nvme1n1p3 rw\n"
    "302 43 259:9 / /srv/p8 rw,relatime shared:267 - ext4 /dev/nvme1n1p8 rw\n"
    "309 295 259:9 /home /home/hx/Storage rw,relatime shared:267 - ext4 /dev/nvme1n1p8 rw\n"
    "315 43 0:55 / /tmp rw,nosuid,nodev shared:280 - tmpfs tmpfs rw\n"
    "323 43 259:9 /pacman-cache /var/cache/pacman rw,relatime shared:267 - ext4 /dev/nvme1n1p8 rw\n"
    "330 43 259:9 /libvirt-images /var/lib/libvirt/images rw,relatime shared:267 - ext4 /dev/nvme1n1p8 rw\n"
    "346 53 0:76 / /run/user/1000 rw,nosuid shared:716 - tmpfs tmpfs rw\n"
    "400 43 259:9 / /srv/p8again rw,relatime shared:267 - ext4 /dev/nvme1n1p8 rw\n"
    "500 302 0:200 / /srv/p8/docker/rootfs/overlayfs/aa rw shared:1 - overlay overlay rw\n"
    "501 53 0:4 net:[4026531833] /run/docker/netns/default rw shared:2 - nsfs nsfs rw\n"
    "1961 315 0:109 / /tmp/.mount_BotArk ro,nosuid shared:1368 - fuse.BotArk-1.13.32-x86_64.AppImage BotArk-1.13.32-x86_64.AppImage ro\n"
    "1962 43 0:110 / /opt/app ro shared:1369 - fuse.X.AppImage X.AppImage ro\n"
    "2067 346 0:111 / /run/user/1000/doc rw,nosuid shared:1404 - fuse.portal portal rw\n"
    "2100 43 0:112 / /mnt/nas rw shared:1405 - nfs4 nas:/export rw\n"
    "2101 43 0:113 / /run/media/hx/STICK rw shared:1406 - vfat /dev/sdb1 rw\n";

} // namespace

class TestPlaces : public QObject
{
    Q_OBJECT

private slots:
    void readsKdePlaces()
    {
        UserPlaces p;
        QVERIFY(p.parse(xbel));
        const QList<UserPlaces::Entry> e = p.entries();
        QCOMPARE(e.size(), 6);
        QCOMPARE(e[0].localPath(), QStringLiteral("/home/hx"));
        QCOMPARE(e[0].icon, QStringLiteral("user-home"));
        QVERIFY(e[0].system);
        QCOMPARE(e[2].href, QStringLiteral("remote:/"));
        QVERIFY(e[3].device);
        QCOMPARE(e[3].udi, QStringLiteral("/org/freedesktop/UDisks2/block_devices/nvme1n1p2"));
        QVERIFY(!e[3].hidden);
        QVERIFY(e[4].hidden);
        QCOMPARE(e[5].title, QStringLiteral("Loli"));
        QVERIFY(!e[5].system);
    }

    void writesBackWhatItDoesNotKnow()
    {
        UserPlaces p;
        QVERIFY(p.parse(xbel));
        const QByteArray out = p.toXml();
        QVERIFY(out.contains("<kde_places_version>4</kde_places_version>"));
        QVERIFY(out.contains("<kdepriv:unknown>kept</kdepriv:unknown>"));
        QVERIFY(out.contains("xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\""));
        QVERIFY(out.contains("<!DOCTYPE xbel>"));
        UserPlaces again;
        QVERIFY(again.parse(out));
        QCOMPARE(again.entries().size(), 6);
        QCOMPARE(again.toXml(), out); // stable
    }

    void editsInPlace()
    {
        UserPlaces p;
        QVERIFY(p.parse(xbel));
        p.setClock([] { return qint64(1800000000); });
        QVERIFY(p.add(placesHrefOf(QStringLiteral("/home/hx/Apps")), QStringLiteral("Apps"), QString()));
        QVERIFY(!p.add(placesHrefOf(QStringLiteral("/home/hx/Apps")), QStringLiteral("Apps"), QString()));
        QList<UserPlaces::Entry> e = p.entries();
        QCOMPARE(e.size(), 7);
        QCOMPARE(e.last().localPath(), QStringLiteral("/home/hx/Apps"));
        QCOMPARE(e.last().id, QStringLiteral("1800000000/0"));
        QCOMPARE(e.last().icon, QStringLiteral("inode-directory"));

        // a system item is hidden, the user's own removed
        QVERIFY(p.remove(QStringLiteral("file:///home/hx/Desktop")));
        QVERIFY(p.entries().at(1).hidden);
        QVERIFY(p.remove(QStringLiteral("file:///home/hx/Loli")));
        QCOMPARE(p.indexOfHref(QStringLiteral("file:///home/hx/Loli")), -1);

        QVERIFY(p.rename(QStringLiteral("file:///home/hx/Apps"), QStringLiteral("程序")));
        QVERIFY(p.setIcon(QStringLiteral("file:///home/hx/Apps"), QStringLiteral("folder-games")));
        QVERIFY(p.setHidden(QStringLiteral("/org/freedesktop/UDisks2/block_devices/nvme0n1p5"), false));
        // to the front
        QVERIFY(p.move(QStringLiteral("file:///home/hx/Apps"), 0));
        e = p.entries();
        QCOMPARE(e[0].title, QStringLiteral("程序"));
        QCOMPARE(e[0].icon, QStringLiteral("folder-games"));
        QVERIFY(!e[p.indexOfDevice(QStringLiteral("/org/freedesktop/UDisks2/block_devices/nvme0n1p5"))].hidden);
        // to the end
        QVERIFY(p.move(QStringLiteral("file:///home/hx/Apps"), -1));
        QCOMPARE(p.entries().last().title, QStringLiteral("程序"));
        UserPlaces again;
        QVERIFY(again.parse(p.toXml()));
        QCOMPARE(again.entries().size(), p.entries().size());
    }

    void startsAnEmptyFile()
    {
        UserPlaces p;
        QVERIFY(p.parse(QByteArray()));
        QVERIFY(p.entries().isEmpty());
        QVERIFY(p.add(QStringLiteral("file:///tmp/x"), QStringLiteral("x"), QStringLiteral("folder")));
        UserPlaces again;
        QVERIFY(again.parse(p.toXml()));
        QCOMPARE(again.entries().size(), 1);
        QVERIFY(!UserPlaces().parse("not xml <"));
    }

    void listsEveryStorageOnce()
    {
        const QList<Mount> mounts = parseMountInfo(mountinfo);
        const auto label = [](const QString &dev) {
            return dev == QLatin1String("/dev/nvme1n1p2") ? QStringLiteral("アニメ専門")
                   : dev == QLatin1String("/dev/nvme1n1p5") ? QStringLiteral("games")
                                                              : QString();
        };
        const QList<Drive> drives = storageDrives(mounts, QStringLiteral("/home/hx"), label);
        QStringList paths, labels;
        for (const Drive &d : drives) {
            paths.append(d.path);
            labels.append(d.label);
        }
        QCOMPARE(paths, (QStringList{"/", "/boot", "/data/nvme1_p2", "/data/nvme0_p4", "/data/games", "/data/library",
                                     "/home", "/srv/p8", "/home/hx/Storage", "/mnt/nas", "/run/media/hx/STICK"}));
        QCOMPARE(labels.at(0), QString()); // the root is named by the caller ("文件系统")
        QCOMPARE(labels.at(2), QStringLiteral("アニメ専門"));
        QCOMPARE(labels.at(4), QStringLiteral("games"));
        QCOMPARE(labels.at(5), QStringLiteral("library"));
        QVERIFY(drives.at(9).remote);
        QCOMPARE(drives.at(9).label, QStringLiteral("nas:/export"));
        QCOMPARE(drives.at(1).fsType, QStringLiteral("vfat"));
        // Arke's own rule still lists only its places
        QStringList arke;
        for (const Drive &d : listedDrives(mounts, QStringLiteral("/home/hx"), label))
            arke.append(d.path);
        QCOMPARE(arke, (QStringList{"/", "/home/hx/Storage", "/mnt/nas", "/run/media/hx/STICK"}));
    }

    void btrfsSubvolumesAreWhole()
    {
        const QList<Mount> mounts = parseMountInfo(
            "1 0 0:26 /@ / rw - btrfs /dev/sda2 rw,subvol=/@\n"
            "2 1 0:26 /@home /home rw - btrfs /dev/sda2 rw,subvol=/@home\n"
            "3 1 0:26 /@home/u/x /srv/x rw - btrfs /dev/sda2 rw,subvol=/@home\n");
        QStringList paths;
        for (const Drive &d : storageDrives(mounts, QStringLiteral("/home/u"), {}))
            paths.append(d.path);
        QCOMPARE(paths, (QStringList{"/", "/home"}));
    }

    void tellsEjectableDisks()
    {
        QTemporaryDir sys;
        QVERIFY(sys.isValid());
        const QString root = sys.path();
        // a stick on USB: sdb with partition sdb1; an internal disk nvme0n1p1
        QDir().mkpath(root + "/devices/pci0/usb2/2-1/host6/block/sdb/sdb1");
        QDir().mkpath(root + "/devices/pci0/nvme/nvme0/nvme0n1/nvme0n1p1");
        QDir().mkpath(root + "/class/block");
        QFile::link(root + "/devices/pci0/usb2/2-1/host6/block/sdb/sdb1", root + "/class/block/sdb1");
        QFile::link(root + "/devices/pci0/nvme/nvme0/nvme0n1/nvme0n1p1", root + "/class/block/nvme0n1p1");
        QFile f(root + "/devices/pci0/usb2/2-1/host6/block/sdb/sdb1/partition");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QFile r(root + "/devices/pci0/usb2/2-1/host6/block/sdb/removable");
        QVERIFY(r.open(QIODevice::WriteOnly));
        r.write("1\n");
        r.close();
        // the device nodes, as links to themselves are not needed: names are read as they are
        const DiskClass stick = diskClass(QStringLiteral("/nonexistent/sdb1"), root);
        QVERIFY(stick.usb);
        QVERIFY(stick.removable);
        QVERIFY(stick.ejectable());
        QVERIFY(!diskClass(QStringLiteral("/nonexistent/nvme0n1p1"), root).ejectable());
        QVERIFY(diskClass(QStringLiteral("/nonexistent/sr0"), root).optical);
        QVERIFY(!diskClass(QStringLiteral("nas:/x"), root).ejectable());
    }

    void plansAnEjectAsArke()
    {
        UdModel m;
        m.drives = {UdDrive{"/d/stick", "Stick", true, true, false, true}, UdDrive{"/d/dvd", "DVD", true, false, true, true},
                    UdDrive{"/d/nvme", "NVMe", false, false, false, false}};
        UdBlock p1;
        p1.path = "/b/sdb1";
        p1.drive = "/d/stick";
        p1.mounts = {"/run/media/hx/STICK"};
        p1.hasFilesystem = true;
        UdBlock crypt;
        crypt.path = "/b/sdb2";
        crypt.drive = "/d/stick";
        crypt.encrypted = true;
        UdBlock clear;
        clear.path = "/b/dm0";
        clear.backing = "/b/sdb2";
        clear.mounts = {"/run/media/hx/SECRET"};
        clear.hasFilesystem = true;
        UdBlock disc;
        disc.path = "/b/sr0";
        disc.drive = "/d/dvd";
        disc.mounts = {"/run/media/hx/DVD"};
        m.blocks = {p1, crypt, clear, disc};

        const UdModel::Plan stick = m.plan("/run/media/hx/SECRET");
        QCOMPARE(stick.unmount, (QStringList{"/b/sdb1", "/b/dm0"}));
        QCOMPARE(stick.lock, QStringList{"/b/sdb2"});
        QCOMPARE(stick.drive, QStringLiteral("/d/stick"));
        QCOMPARE(stick.action, UdModel::Plan::PowerOff);
        QCOMPARE(m.plan("/run/media/hx/DVD").action, UdModel::Plan::Eject);
        QCOMPARE(m.plan("/nowhere").error, QStringLiteral("notDrive"));
    }

    void findsWhatCanBeMounted()
    {
        UdModel m;
        const auto block = [](const char *path, const char *label, const char *type, const char *usage, bool fs,
                              QStringList mounts, bool ignore) {
            UdBlock b;
            b.path = path;
            b.label = label;
            b.fsType = type;
            b.usage = usage;
            b.hasFilesystem = fs;
            b.mounts = mounts;
            b.hintIgnore = ignore;
            b.size = qint64(24) << 30;
            return b;
        };
        m.blocks = {block("/b/p3", "OS", "ntfs", "filesystem", true, {"/data/nvme0_p3"}, false),
                    block("/b/p5", "RECOVERY", "ntfs", "filesystem", true, {}, false),
                    block("/b/p1", "SYSTEM", "vfat", "filesystem", true, {}, true),
                    block("/b/swap", "", "swap", "other", false, {}, false),
                    block("/b/p6", "", "ntfs", "filesystem", true, {}, false)};
        const QList<UdBlock> free = m.unmounted();
        QCOMPARE(free.size(), 2);
        QCOMPARE(volumeName(free[0]), QStringLiteral("RECOVERY"));
        QCOMPARE(volumeName(free[1]), QStringLiteral("24 GB 卷"));
    }

    void buildsNetworkLocations()
    {
        NetForm smb{"smb", "\\\\nas\\media\\tv", {}, {}, {}, {}};
        QCOMPARE(netTarget(smb).url.toString(), QStringLiteral("smb://nas/media/tv"));
        smb.folder = "smb://nas/media";
        QCOMPARE(netTarget(smb).url.toString(), QStringLiteral("smb://nas/media"));
        smb.folder = "\\\\nas";
        QVERIFY(!netTarget(smb).error.isEmpty());

        NetForm sftp{"sftp", {}, "nas.local", "2222", "srv/x", "bob"};
        QCOMPARE(netTarget(sftp).url.toString(), QStringLiteral("sftp://bob@nas.local:2222/srv/x"));
        sftp.port = "22";
        QCOMPARE(netTarget(sftp).url.toString(), QStringLiteral("sftp://bob@nas.local/srv/x"));
        sftp.user.clear();
        QCOMPARE(netTarget(sftp).error, QStringLiteral("请输入用户名"));
        sftp.user = "bob";
        sftp.port = "99999";
        QCOMPARE(netTarget(sftp).error, QStringLiteral("请检查服务器名称和端口"));

        NetForm dav{"webdav", {}, "https://cloud.example/remote.php/dav", {}, {}, "ann"};
        const QUrl d = netTarget(dav).url;
        QCOMPARE(d.toString(), QStringLiteral("webdavs://ann@cloud.example/remote.php/dav"));
        QCOMPARE(gioUrl(d), QStringLiteral("davs://ann@cloud.example/remote.php/dav"));
        NetForm none{"ftp", {}, "", {}, {}, {}};
        QCOMPARE(netTarget(none).error, QStringLiteral("请输入服务器名称或地址"));

        QCOMPARE(netLabel(QUrl("sftp://bob@nas.local:2222/srv/x")), QStringLiteral("x（nas.local:2222）"));
        QCOMPARE(netLabel(QUrl("smb://nas/media")), QStringLiteral("media（nas）"));
        QCOMPARE(netLabel(QUrl("ftp://host/")), QStringLiteral("host"));
        QCOMPARE(cleanName(QStringLiteral("  a\tb  ")), QStringLiteral("ab"));
    }

    void findsGvfsMounts()
    {
        QTemporaryDir gvfs;
        QVERIFY(gvfs.isValid());
        for (const char *name : {"smb-share:server=nas,share=media,user=bob", "sftp:host=nas.local,port=2222,user=bob",
                                 "dav:host=cloud.example,ssl=true,user=ann,prefix=%2Fremote.php%2Fdav", "ftp:host=ftp.example"})
            QVERIFY(QDir(gvfs.path()).mkpath(QString::fromLatin1(name)));
        const QString r = gvfs.path();
        QCOMPARE(gvfsFolderFor(QUrl("smb://NAS/Media/tv"), r), r + "/smb-share:server=nas,share=media,user=bob/tv");
        QCOMPARE(gvfsFolderFor(QUrl("sftp://bob@nas.local:2222/srv/x"), r), r + "/sftp:host=nas.local,port=2222,user=bob/srv/x");
        QCOMPARE(gvfsFolderFor(QUrl("sftp://bob@nas.local/srv/x"), r), QString()); // another port
        QCOMPARE(gvfsFolderFor(QUrl("webdavs://ann@cloud.example/remote.php/dav/files"), r),
                 r + "/dav:host=cloud.example,ssl=true,user=ann,prefix=%2Fremote.php%2Fdav/files");
        QCOMPARE(gvfsFolderFor(QUrl("webdav://ann@cloud.example/remote.php/dav"), r), QString()); // not over ssl
        QCOMPARE(gvfsFolderFor(QUrl("ftp://ftp.example/"), r), r + "/ftp:host=ftp.example");
    }

    void answersGioAsArke()
    {
        QCOMPARE(gioAnswers(QStringLiteral("WORK\\bob"), QStringLiteral("pw")), QStringLiteral("bob\nWORK\npw\n"));
        QCOMPARE(gioAnswers(QStringLiteral("bob"), QStringLiteral("pw")), QStringLiteral("bob\n\npw\n"));
        QCOMPARE(gioReason(QStringLiteral("gio: smb://nas/x/: Failed to mount Windows share: Permission denied\n")),
                 QStringLiteral("Failed to mount Windows share: Permission denied"));
        QCOMPARE(gioReason(QStringLiteral("gio: sftp://h/: Connection refused")), QStringLiteral("Connection refused"));
        QCOMPARE(gioReason(QStringLiteral("something else")), QStringLiteral("something else"));
    }

    void laysOutFavoritesAsArke()
    {
        Favorites f;
        const QStringList known{"/h/Desktop", "/h/Downloads", "/h/Documents"};
        f.setFavorites({"/h/Desktop", "/h/Documents", "/h/Downloads", "/h/Loli", "/h/Apps"}, known);
        QCOMPARE(f.tiles(), (QStringList{"/h/Desktop", "/h/Downloads", "/h/Documents"}));
        QCOMPARE(f.list(), (QStringList{"/h/Loli", "/h/Apps"}));
        QCOMPARE(f.pin("/h/Loli"), Favorites::Already);
        QCOMPARE(f.pin("/h/New"), Favorites::Tiles);
        QCOMPARE(f.tiles().last(), QStringLiteral("/h/New"));
        f.moveToList("/h/New");
        QVERIFY(!f.onTiles("/h/New"));
        QVERIFY(f.moveToTiles("/h/Loli"));
        QVERIFY(f.onTiles("/h/Loli"));

        const QString g = f.newGroup("/h/Apps");
        QCOMPARE(g, QStringLiteral("新分组"));
        QCOMPARE(f.newGroup("/h/New"), QStringLiteral("新分组 2"));
        QCOMPARE(f.groupOf("/h/Apps"), g);
        QVERIFY(!f.list().contains("/h/Apps"));
        QVERIFY(f.renameGroup(g, "工作"));
        QVERIFY(!f.renameGroup("工作", "新分组 2")); // taken
        f.moveToGroup("/h/New", "工作");
        QCOMPARE(f.groups().first().items, (QStringList{"/h/Apps", "/h/New"}));
        f.toggleGroup("工作");
        QVERIFY(f.groups().first().folded);
        f.moveGroup("新分组 2", 0);
        QCOMPARE(f.groups().first().name, QStringLiteral("新分组 2"));
        f.deleteGroup("工作");
        QVERIFY(f.groupOf("/h/Apps").isEmpty());
        QVERIFY(f.list().contains("/h/Apps"));

        f.setAsList(true);
        QVERIFY(f.tiles().isEmpty());
        QCOMPARE(f.pin("/h/Other"), Favorites::AsList);
        f.setAsList(false);
        QVERIFY(!f.tiles().isEmpty());

        Favorites back;
        back.fromJson(f.toJson());
        back.setFavorites({"/h/Desktop", "/h/Documents", "/h/Downloads", "/h/Loli", "/h/Apps", "/h/New", "/h/Other"}, known);
        f.setFavorites({"/h/Desktop", "/h/Documents", "/h/Downloads", "/h/Loli", "/h/Apps", "/h/New", "/h/Other"}, known);
        QCOMPARE(back.tiles(), f.tiles());
        // a favorite gone from the places file leaves the tiles
        f.setFavorites({"/h/Loli"}, known);
        QCOMPARE(f.tiles(), QStringList{"/h/Loli"});
    }
};

QTEST_GUILESS_MAIN(TestPlaces)
#include "tst_places.moc"
