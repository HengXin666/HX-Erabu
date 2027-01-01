#include "PeerFolder.h"

#include <QFileInfo>

namespace erabu {

namespace {

std::function<QString(const QString &)> &lookup()
{
    static std::function<QString(const QString &)> f;
    return f;
}

} // namespace

void setPeerFolderLookup(std::function<QString(const QString &folder)> f)
{
    lookup() = std::move(f);
}

QString peerFolderOf(const QString &folder)
{
    if (!lookup())
        return {};
    const QString peer = lookup()(folder);
    return peer.startsWith(u'/') && QFileInfo(peer).isDir() ? peer : QString();
}

} // namespace erabu
