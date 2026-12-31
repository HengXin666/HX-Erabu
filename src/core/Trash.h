// The freedesktop.org Trash (spec 1.0), shared with Dolphin: files on the home partition go to
// $XDG_DATA_HOME/Trash, files on other mounts to $topdir/.Trash/$uid (when the admin made it) or
// $topdir/.Trash-$uid. Each item gets a .trashinfo written first (O_EXCL picks the free name), then one rename
#pragma once

#include <QDateTime>
#include <QString>

#include <optional>

namespace erabu {

struct TrashedItem
{
    QString originalPath; // absolute
    QString trashedPath;  // <trash>/files/<name>
    QString infoPath;     // <trash>/info/<name>.trashinfo
    bool isValid() const { return !trashedPath.isEmpty(); }
};

namespace Trash {

enum class Error { None, NotFound, NoTrash, Failed };

// moves path into the trash of its mount; NoTrash when that mount has no usable trash (ask before deleting)
std::optional<TrashedItem> move(const QString &path, Error *error = nullptr, QString *message = nullptr);
// moves the item back to where it was; false when that place is taken or the item is gone
bool restore(const TrashedItem &item, QString *message = nullptr);
// $XDG_DATA_HOME/Trash
QString homeTrash();
// the trash directory for a path on another mount with this top directory ("" when none is usable)
QString topdirTrash(const QString &topdir);
// the .trashinfo text
QByteArray infoText(const QString &pathForInfo, const QDateTime &when);
// the mount point that holds path (longest mountinfo prefix)
QString mountPointOf(const QString &path);

} // namespace Trash

} // namespace erabu
