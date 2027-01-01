// Desktop integration for the current user, written under XDG_DATA_HOME with no sudo: the application entry with
// the archive MimeTypes, Dolphin's service menu (extract here, into "<archive name>/", open as a folder), one row
// for videos and pictures (查找并解压藏着的压缩包: a disguised archive is not an archive MIME type), a MIME
// package for split volumes shared-mime-info has no glob for, and the icon (48, 128 and 256 px PNG and the SVG). The
// templates are the files in packaging/; every Exec line is pointed at the binary or AppImage that installs them.
// Install also makes HX-Erabu the default program for those archive types in the user's mimeapps.list
// (ArchiveDefaults.h), uninstall puts back what was there. Install and uninstall are idempotent, and uninstall
// leaves a mark so the first-run install does not bring the files back.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace erabu::integration {

// the desktop entry's name (without .desktop), its icon's name and the Wayland app_id / X11 WM_CLASS of every window,
// so the task manager and Alt+Tab match a window to its entry and icon
inline constexpr char kAppId[] = "hx-erabu";

struct File
{
    QString path; // relative to the data home, e.g. kio/servicemenus/hx-erabu-extract.desktop
    QByteArray data;
    bool executable = false; // KIO only runs service menus outside system dirs when they are executable
};

// the files install writes, every "Exec=hx-erabu ..." and "TryExec=hx-erabu" pointing at exec
QList<File> files(const QString &exec);

// exec quoted for a desktop entry's Exec key (spec: double quotes, \ " ` $ escaped, then \ escaped again)
QString quoteExec(const QString &exec);

// write each file beside its target and rename over it; returns the absolute paths written
QStringList install(const QString &dataHome, const QString &exec, QString *error = nullptr);
// remove what install wrote and mark the integration as declined; returns the paths removed
QStringList uninstall(const QString &dataHome);
bool installed(const QString &dataHome);
bool declined(const QString &dataHome);
// best effort, after install or uninstall: the MIME, desktop entry and KDE service caches, and the user's icon theme
// cache when there is one; each tool is optional. wait=false starts them detached
void refreshCaches(const QString &dataHome, bool wait);

QString defaultDataHome(); // $XDG_DATA_HOME or ~/.local/share
QString selfExec();        // $APPIMAGE when running from one, else this binary

} // namespace erabu::integration
