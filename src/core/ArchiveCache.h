// The cache files inside archives are taken out to (Space preview, opening one with its app): one folder per
// archive under $XDG_CACHE_HOME/hx-erabu/archive. It is pruned by least recent use: after every take-out down to a
// size cap, and when the app quits down to nothing but what was used in the last minutes (an app opened on one of
// those files may still be reading it; a file deleted under an open descriptor stays readable on Linux anyway).
#pragma once

#include <QString>
#include <QStringList>

namespace erabu::archivecache {

QString root(); // $XDG_CACHE_HOME/hx-erabu/archive (QStandardPaths::GenericCacheLocation)

// marks an archive's folder as used now (its modification time)
void touch(const QString &dir);

struct PruneResult
{
    qint64 keptBytes = 0;
    qint64 removedBytes = 0;
    int removedFolders = 0;
};

// removes whole folders under root, least recently used first, until the rest is at most maxBytes; folders used
// within keepRecentMs and the ones in keep are never removed. Files directly in root (not ours) are left alone
PruneResult prune(const QString &root, qint64 maxBytes, qint64 keepRecentMs, const QStringList &keep = {});

inline constexpr qint64 kDefaultCap = 1ll << 30;        // 1 GiB after each take-out
inline constexpr qint64 kKeepOnQuitMs = 10 * 60 * 1000; // what was used in the last 10 minutes survives a quit

} // namespace erabu::archivecache
