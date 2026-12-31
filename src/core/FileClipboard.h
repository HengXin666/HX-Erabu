// Files on the clipboard the way Dolphin and Nautilus put them there: text/uri-list, KDE's
// application/x-kde-cutselection ("1" for cut), GNOME's x-special/gnome-copied-files and the plain paths
#pragma once

#include <QMimeData>
#include <QStringList>

namespace erabu {

struct ClipboardFiles
{
    QStringList paths; // local files only
    bool cut = false;
};

// a new QMimeData for these paths; the caller (or the clipboard) owns it
QMimeData *encodeClipboardFiles(const QStringList &paths, bool cut);
ClipboardFiles decodeClipboardFiles(const QMimeData *data);

} // namespace erabu
