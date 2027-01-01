// Mounted file systems and the drives the sidebar lists, as Arke decides them on Linux
// (Arke crates/platform/src/linux/mounts.rs, crates/app/src/platform/linux/shell.rs `drive_places`,
// crates/platform/src/linux/smb.rs `shares`): the root first, then the disks the user browses in mount order;
// network file systems are listed under Network, as are the SMB shares gvfs mounted
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace erabu {

// one line of /proc/self/mountinfo
struct Mount
{
    QString path;        // where it is mounted
    QString device;      // what is mounted: /dev/sda1, //nas/media, nas:/export, or a name the file system picks
    QString fsType;      // ext4, nfs4, fuse.sshfs
    QStringList options; // the mount's options, then its file system's (ro, x-gvfs-show)
    QString label;       // last part of the mount point
    QString root;        // the folder of the file system mounted here: "/", or a bind mount's folder (mountinfo field 4)
    QString devNo;       // major:minor of the file system (mountinfo field 3): a bind mount shares its disk's

    bool isNetwork() const;
    // the root; /media, /run/media and /mnt; mounts inside home; anything marked x-gvfs-show. Never x-gvfs-hide,
    // the system's own file systems, or a point under a hidden folder (Arke Mount::is_listed)
    bool isListed(const QString &home) const;
    // the owner's rule, wider than Arke's (docs/arke-parity/sidebar.md "全部挂载"): every storage the machine has
    // mounted, also /data/games or /srv/p8 outside Arke's places; not what the system keeps for itself (/proc, /sys,
    // /dev, /run but /run/media, snaps, tmpfs, overlays), not an AppImage's or a portal's FUSE mount, nothing in a
    // hidden folder, never x-gvfs-hide
    bool isStorage() const;
    // the file system mounted whole, not a folder of it bound elsewhere (btrfs: its own subvolume)
    bool isWhole() const;
};

// a drive as the sidebar shows it
struct Drive
{
    QString path;
    QString label;  // the device's label (/dev/disk/by-label), else the mount point's name; the source for a share
    bool root = false;
    bool remote = false;
    QString device; // the mount's source
    QString fsType;
    qint64 free = -1; // bytes this user may write; -1 when not asked (never for a network mount: it can block)
    qint64 total = -1;
};

// an SMB share gvfs mounted: <runtime>/gvfs/smb-share:server=<server>,share=<share>[,user=...]
struct Share
{
    QString server;
    QString share;
    QString folder;
};

// every mount, in the order they were mounted (a later mount at the same point hides the earlier)
QList<Mount> parseMountInfo(const QByteArray &mountinfo);
QList<Mount> currentMounts();

// the listed mounts as drives: the root first, then the rest in mount order, each point once (its last mount).
// labelOf gives a device's label (empty when it has none); spaces are not read here
QList<Drive> listedDrives(const QList<Mount> &mounts, const QString &home,
                          const std::function<QString(const QString &)> &labelOf);
// the same from the mount table and /dev/disk/by-label, with the space of each local drive
QList<Drive> currentDrives(const QString &home);
// every storage mount (Mount::isStorage) as a drive, named and ordered as listedDrives names and orders Arke's, each
// file system once: a second mount of the same file system and a folder of it bound elsewhere are left out, unless
// Arke's rule lists that one itself (a bind mount in home, as /home/hx/Storage)
QList<Drive> storageDrives(const QList<Mount> &mounts, const QString &home,
                           const std::function<QString(const QString &)> &labelOf);
QList<Drive> currentStorageDrives(const QString &home);

// what the kernel tells of the disk behind a device, for ejecting (Arke udisks.rs:446 `Class`, :455 `class_of`):
// an optical drive (sr0, scd1), the disk's removable flag, on the USB bus. `sys` is /sys
struct DiskClass
{
    bool optical = false;
    bool removable = false;
    bool usb = false;
    bool ejectable() const { return optical || removable || usb; } // Arke udisks.rs:491 `is_ejectable`
};
DiskClass diskClass(const QString &device, const QString &sys = QStringLiteral("/sys"));

// the label udev gives the device `source` in `byLabelDir` (/dev/disk/by-label); empty when none
QString deviceLabel(const QString &source, const QString &byLabelDir = QStringLiteral("/dev/disk/by-label"));
QString udevUnescape(const QString &linkName); // My\x20Disk -> My Disk

// a size as Arke writes it (crates/core/src/format.rs:69 `format_size_base`, base 1024): "512 B", "9.5 GB" with one
// decimal below 10, "12 GB" with none from 10 up
QString formatSize(qint64 bytes);

QString gvfsRoot(); // $XDG_RUNTIME_DIR/gvfs, or /run/user/<uid>/gvfs
QList<Share> gvfsShares(const QString &root);

} // namespace erabu
