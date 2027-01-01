// Files on the clipboard the way Dolphin and Nautilus put them there: text/uri-list, KDE's
// application/x-kde-cutselection ("1" for cut), GNOME's x-special/gnome-copied-files and the plain paths
#pragma once

#include <QDateTime>
#include <QMimeData>
#include <QSet>
#include <QStringList>

#include <functional>
#include <optional>

namespace erabu {

struct ClipboardFiles
{
    QStringList paths; // local files only
    bool cut = false;
};

// a new QMimeData for these paths; the caller (or the clipboard) owns it
QMimeData *encodeClipboardFiles(const QStringList &paths, bool cut);
ClipboardFiles decodeClipboardFiles(const QMimeData *data);

// Paste with no files on the clipboard (Arke explorer/paste_data.rs, #675): a picture becomes a .png and text a UTF-8
// .txt in the folder, named "粘贴 2026-12-06 153012" (ops.pasted_name and the date and time)
struct PastedData
{
    QString ext;      // png | txt
    QByteArray bytes; // what the new file holds
};
// whether the offered formats hold a picture or text to paste (platform linux/clipboard.rs offers_data)
bool offersPasteData(const QStringList &formats);
// the picture (image/png first) or text (text/plain;charset=utf-8, UTF8_STRING, text/plain) of those formats; `read`
// gives one format's bytes (linux/clipboard.rs read_data); none when neither is there or both are empty
std::optional<PastedData> readPasteData(const QStringList &formats, const std::function<QByteArray(const QString &)> &read);
// a PNG cut after its IEND chunk and checksum (paste_data.rs trim_png)
QByteArray trimPng(QByteArray png);
// "<word> yyyy-MM-dd HHmmss.<ext>", numbered "(2)" on when taken among `existingLower` (the folder's names, lowercase;
// arke_core path::unique_file_name)
QString pastedFileName(const QString &word, const QDateTime &when, const QString &ext, const QSet<QString> &existingLower);

} // namespace erabu
