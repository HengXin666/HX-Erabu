#include "UDisksModel.h"

#include "Mounts.h"

#include <QCoreApplication>

namespace erabu {

const UdDrive *UdModel::driveOf(const UdBlock &b) const
{
    const UdBlock *at = &b;
    // encrypted devices stack at most a few deep (udisks.rs:205)
    for (int i = 0; i < 4 && at; ++i) {
        if (!at->drive.isEmpty()) {
            for (const UdDrive &d : drives)
                if (d.path == at->drive)
                    return &d;
            return nullptr;
        }
        if (at->backing.isEmpty())
            return nullptr;
        const UdBlock *under = nullptr;
        for (const UdBlock &o : blocks)
            if (o.path == at->backing)
                under = &o;
        at = under;
    }
    return nullptr;
}

const UdBlock *UdModel::blockAt(const QString &mountPoint) const
{
    for (const UdBlock &b : blocks)
        if (b.mounts.contains(mountPoint))
            return &b;
    return nullptr;
}

const UdBlock *UdModel::blockOfDevice(const QString &device) const
{
    for (const UdBlock &b : blocks)
        if (b.device == device)
            return &b;
    return nullptr;
}

const UdDrive *UdModel::driveAt(const QString &mountPoint) const
{
    const UdBlock *b = blockAt(mountPoint);
    return b ? driveOf(*b) : nullptr;
}

UdModel::Plan UdModel::plan(const QString &root) const
{
    Plan p;
    const UdDrive *drive = driveAt(root);
    if (!drive) {
        p.error = blockAt(root) ? QStringLiteral("notFound") : QStringLiteral("notDrive");
        return p;
    }
    QList<const UdBlock *> ours;
    for (const UdBlock &b : blocks) {
        const UdDrive *d = driveOf(b);
        if (d && d->path == drive->path)
            ours.append(&b);
    }
    for (const UdBlock *b : std::as_const(ours))
        if (!b->mounts.isEmpty())
            p.unmount.append(b->path);
    // only a volume that was unlocked has a device on top of it
    for (const UdBlock *b : std::as_const(ours)) {
        if (!b->encrypted)
            continue;
        for (const UdBlock &o : blocks)
            if (o.backing == b->path) {
                p.lock.append(b->path);
                break;
            }
    }
    p.drive = drive->path;
    p.action = drive->optical ? Plan::Eject : drive->canPowerOff ? Plan::PowerOff : drive->ejectable ? Plan::Eject : Plan::Nothing;
    return p;
}

QList<UdBlock> UdModel::unmounted() const
{
    QList<UdBlock> out;
    for (const UdBlock &b : blocks) {
        if (!b.hasFilesystem || !b.mounts.isEmpty() || b.hintIgnore || b.partitionTable)
            continue;
        if (b.usage != QLatin1String("filesystem") || b.fsType == QLatin1String("swap"))
            continue;
        out.append(b);
    }
    return out;
}

QString volumeName(const UdBlock &b)
{
    if (!b.hintName.isEmpty())
        return b.hintName;
    if (!b.label.isEmpty())
        return b.label;
    return QCoreApplication::translate("erabu::Places", "%1 卷").arg(formatSize(b.size));
}

} // namespace erabu
