// Removable and extra drives the picker lists under 设备, read from /proc/self/mountinfo
#pragma once

#include <QList>
#include <QString>

namespace erabu {

struct Mount
{
    QString path;
    QString device;
    QString fsType;
    QString label; // last part of the mount point
};

// mount points under /run/media, /media and /mnt, plus any other block device outside the system tree
QList<Mount> parseMountInfo(const QByteArray &mountinfo);
QList<Mount> currentMounts();

} // namespace erabu
