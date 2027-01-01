// The inside of one archive as folders. The engine lists flat paths ("CG/001.png", often with no entry for "CG"
// itself); ArchiveIndex keeps them by parent folder, with the missing folders made up, so the browser can show
// any folder of the archive at once while the rest of a 100k-entry listing still streams in.
// A path that goes through an archive file ("/d/game.7z/CG") is how the browser names a folder inside it.
#pragma once

#include "archive/ArchiveEngine.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>

#include <algorithm>
#include <functional>
#include <optional>

namespace erabu {

struct ArchivePath
{
    QString archive; // the archive file on disk
    QString inner;   // '/'-separated path inside it, "" = its root
};

// Walks up from path to the first thing that exists on disk; when that is an archive file, the rest is the path
// inside it. nullopt for a plain file or folder (or nothing at all)
std::optional<ArchivePath> splitArchivePath(const QString &path, const std::function<bool(const QString &)> &isArchiveFile);

class ArchiveIndex
{
public:
    void clear();
    void add(const QList<archive::Entry> &batch);
    // re-decode every name stored as raw bytes with another encoding (engine's decodeName), keeping the order
    void redecode(const std::function<QString(const QByteArray &)> &decode);

    // the direct children of a folder ("" = root); made-up folders have index -1
    QList<archive::Entry> children(const QString &dir) const;
    bool isDir(const QString &inner) const;
    // what the archive says of these items, as one (Arke archive_fs.rs ItemFacts): sizes summed over everything
    // below a folder, packed -1 when not known for all of it, the files and folders below (a folder itself not
    // counted), whether anything needs the password, the newest modification
    struct Facts
    {
        qint64 size = 0;
        qint64 packed = 0;
        qint64 files = 0;
        qint64 dirs = 0;
        bool encrypted = false;
        QDateTime modified;
        // the part of the size compression saves, in percent; -1 without a packed size or for nothing
        int savedPercent() const { return packed < 0 || size <= 0 ? -1 : int((std::max<qint64>(0, size - packed) * 100) / size); }
    };
    Facts facts(const QStringList &inner) const;
    const archive::Entry *file(const QString &inner) const;
    // the Entry::index values that extract these paths: a file's own, a folder's (when listed) and everything
    // under it (made-up folders have no index of their own); sorted, no duplicates
    QList<int> selection(const QStringList &inner) const;
    qsizetype size() const { return m_entries.size(); }
    bool anyEncrypted() const { return m_encrypted; }
    bool anyRaw() const { return m_raw; } // some names are bytes: the encoding menu applies
    bool anyGarbled() const { return m_garbled; } // a name has U+FFFD: the encoding is probably wrong

private:
    void insert(archive::Entry e);
    void ensureDir(const QString &dir);

    QList<archive::Entry> m_entries;       // what the engine listed plus made-up folders
    QHash<QString, qsizetype> m_byPath;     // path -> position in m_entries
    QHash<QString, QList<qsizetype>> m_children; // folder -> positions of its direct children
    bool m_encrypted = false;
    bool m_raw = false;
    bool m_garbled = false;
};

} // namespace erabu
