// Drives as UDisks2 knows them, reduced to what the sidebar uses: which drive a mounted folder is on and what
// ejecting it takes (Arke crates/platform/src/linux/udisks.rs:38-293, `Block`, `DriveInfo`, `Model::plan`), and the
// file systems that are not mounted yet, which Dolphin lists and mounts on a click (the owner's own feature; Arke
// lists mounted file systems only). Plain data: the app reads GetManagedObjects on the system bus into it
// (src/app/Disks.cpp), tests fill it by hand
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace erabu {

struct UdBlock
{
    QString path;        // object path
    QString device;      // /dev/nvme0n1p5 (PreferredDevice, else Device)
    QString drive;       // the drive's object path; empty for none ("/")
    QString backing;     // CryptoBackingDevice: for an unlocked volume, the encrypted device under it
    QString label;       // IdLabel
    QString uuid;        // IdUUID
    QString fsType;      // IdType: ntfs, ext4, vfat, swap...
    QString usage;       // IdUsage: filesystem, crypto, other, raid
    QString hintName;    // HintName: a name the system gives it
    qint64 size = 0;
    bool hasFilesystem = false; // the org.freedesktop.UDisks2.Filesystem interface
    QStringList mounts;         // where its file system is mounted
    bool encrypted = false;     // the Encrypted interface: can be locked
    bool hintIgnore = false;    // HintIgnore: not to be shown
    bool hintSystem = false;
    bool partitionTable = false; // a whole disk with partitions on it, nothing to mount itself
};

struct UdDrive
{
    QString path;
    QString id; // vendor, model and serial; empty when it has none
    bool ejectable = false;
    bool canPowerOff = false;
    bool optical = false;   // Optical, or an optical_* MediaCompatibility
    bool removable = false; // MediaRemovable or Removable
};

struct UdModel
{
    QList<UdBlock> blocks;
    QList<UdDrive> drives;

    const UdDrive *driveOf(const UdBlock &b) const;          // its own, or the encrypted device's under it
    const UdBlock *blockAt(const QString &mountPoint) const; // the block mounted there
    const UdBlock *blockOfDevice(const QString &device) const;
    const UdDrive *driveAt(const QString &mountPoint) const;

    // what Arke's eject does for the folder mounted at root (udisks.rs:235 `plan`): unmount every file system on
    // its drive, lock the unlocked encrypted volumes, then eject a disc, power off a drive that can be, else eject
    // one that can be, else nothing more
    struct Plan
    {
        enum Action { Eject, PowerOff, Nothing };
        QStringList unmount;
        QStringList lock;
        QString drive;
        Action action = Eject;
        QString error; // "notFound": mounted but on no drive UDisks knows; "notDrive": nothing mounted there
    };
    Plan plan(const QString &root) const;

    // the file systems that could be mounted and are not: a file system UDisks may show (not HintIgnore), no
    // mount, not swap, not an unlocked volume's backing; in the order UDisks gave them
    QList<UdBlock> unmounted() const;
};

// the name a file system not mounted goes by: its HintName, its label, else "<size> 卷" as KDE words it
QString volumeName(const UdBlock &b);

} // namespace erabu
