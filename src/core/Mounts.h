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

    bool isNetwork() const;
    // the root; /media, /run/media and /mnt; mounts inside home; anything marked x-gvfs-show. Never x-gvfs-hide,
    // the system's own file systems, or a point under a hidden folder (Arke Mount::is_listed)
    bool isListed(const QString &home) const;
};

// a drive as the sidebar shows it
struct Drive
{
    QString path;
    QString label;  // the device's label (/dev/disk/by-label), else the mount point's name; the source for a share
    bool root = false;
    bool remote = false;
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

// the label udev gives the device `source` in `byLabelDir` (/dev/disk/by-label); empty when none
QString deviceLabel(const QString &source, const QString &byLabelDir = QStringLiteral("/dev/disk/by-label"));
QString udevUnescape(const QString &linkName); // My\x20Disk -> My Disk

// a size as Arke writes it (crates/core/src/format.rs:69 `format_size_base`, base 1024): "512 B", "9.5 GB" with one
// decimal below 10, "12 GB" with none from 10 up
QString formatSize(qint64 bytes);

QString gvfsRoot(); // $XDG_RUNTIME_DIR/gvfs, or /run/user/<uid>/gvfs
QList<Share> gvfsShares(const QString &root);

} // namespace erabu
