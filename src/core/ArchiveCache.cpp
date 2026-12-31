#include "ArchiveCache.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>

namespace erabu::archivecache {

QString root()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/hx-erabu/archive");
}

void touch(const QString &dir)
{
    // utimensat on the folder itself: QFile::setFileTime needs an open file
    ::utimensat(AT_FDCWD, QFile::encodeName(dir).constData(), nullptr, 0);
}

namespace {

qint64 sizeOf(const QString &dir)
{
    qint64 total = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

} // namespace

PruneResult prune(const QString &root, qint64 maxBytes, qint64 keepRecentMs, const QStringList &keep)
{
    struct Folder
    {
        QString path;
        qint64 used = 0; // ms since epoch
        qint64 bytes = 0;
        bool pinned = false;
    };
    PruneResult out;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    std::vector<Folder> folders;
    const QFileInfoList list = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::NoSymLinks);
    for (const QFileInfo &fi : list) {
        Folder f{fi.absoluteFilePath(), fi.lastModified().toMSecsSinceEpoch(), sizeOf(fi.absoluteFilePath()), false};
        f.pinned = now - f.used < keepRecentMs || keep.contains(f.path) || keep.contains(QDir::cleanPath(f.path));
        out.keptBytes += f.bytes;
        folders.push_back(std::move(f));
    }
    std::sort(folders.begin(), folders.end(), [](const Folder &a, const Folder &b) { return a.used < b.used; });
    for (const Folder &f : folders) {
        if (out.keptBytes <= maxBytes)
            break;
        if (f.pinned)
            continue;
        if (QDir(f.path).removeRecursively()) {
            out.keptBytes -= f.bytes;
            out.removedBytes += f.bytes;
            ++out.removedFolders;
        }
    }
    return out;
}

} // namespace erabu::archivecache
