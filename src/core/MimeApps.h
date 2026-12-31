// "Open with": which programs open a MIME type, as Arke's apps::all_for reads it (crates/platform/src/linux/apps.rs):
// mimeapps.list in config and data dirs ([Default Applications], [Added Associations], [Removed Associations],
// desktop-specific files first), then mimeinfo.cache, for the type and what it is a kind of; entries the desktop
// does not list (NoDisplay, OnlyShowIn / NotShowIn) left out unless named the default. Also a program's icon as
// Arke's icons::named finds it beyond the icon theme, the Exec line turned into argument lists, and the terminal
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace erabu {

struct DesktopApp
{
    QString id;            // desktop file id: org.kde.kate.desktop
    QString name;
    QString icon;
    QString exec;
    QString path;          // the .desktop file
    QString workingDir;    // Path=
    bool terminal = false;
    QStringList mimeTypes;
    bool shown = true;     // not NoDisplay, and OnlyShowIn / NotShowIn let the current desktop list it
};

class MimeApps
{
public:
    // configDirs: $XDG_CONFIG_HOME then $XDG_CONFIG_DIRS; dataDirs: $XDG_DATA_HOME then $XDG_DATA_DIRS;
    // desktops: $XDG_CURRENT_DESKTOP lowercased (kde)
    MimeApps(QStringList configDirs, QStringList dataDirs, QStringList desktops);
    // from the environment
    static MimeApps fromEnvironment();

    // the program that opens this type: the first that is installed of the type's candidates, then its parents'
    std::optional<DesktopApp> defaultFor(const QString &mime) const;
    // every program for this type, the default first, each once: the candidates of the type and of what it is a
    // kind of (text types include plain text; nothing includes application/octet-stream); entries the desktop
    // does not list are left out, except the default a mimeapps.list names
    QList<DesktopApp> appsFor(const QString &mime) const;
    std::optional<DesktopApp> app(const QString &id) const;
    // writes [Default Applications] mime=id to the user's mimeapps.list
    bool setDefault(const QString &mime, const QString &id) const;
    // re-reads the files when one changed (cheap: a stat per file)
    void refresh();

    // the command lines that open these files with app: one when Exec takes a list (%F %U), one per file for
    // %f %u, files appended as %f would when Exec has no field code
    static QList<QStringList> commandLines(const DesktopApp &app, const QStringList &files);
    // Exec split into arguments by the desktop-entry quoting rules
    static QStringList splitExec(const QString &exec);
    // desktops: lowercased $XDG_CURRENT_DESKTOP, for OnlyShowIn / NotShowIn (empty: every entry is shown)
    static std::optional<DesktopApp> parseDesktopFile(const QString &path, const QString &id, const QStringList &desktops = {});
    // Icon= as an icon theme name: without a .png / .svg / .xpm extension
    static QString themeIconName(const QString &icon);
    // the loose icon file of that name when the theme has none: <name>.png or .svg in ~/.icons, each data dir's
    // icons, /usr/share/pixmaps (Arke icons.rs base_dirs); empty when there is none
    QString looseIconFile(const QString &icon) const;

private:
    struct ListFile
    {
        QString path;
        QHash<QString, QStringList> defaults, added, removed;
    };
    void load();
    QString desktopFilePath(const QString &id) const;
    QStringList lineage(const QString &mime) const;
    QStringList candidates(const QString &mime) const;
    QStringList chosen(const QString &mime) const;

    QStringList m_configDirs, m_dataDirs, m_desktops;
    QList<ListFile> m_lists;                    // in precedence order
    QHash<QString, QStringList> m_cache;        // mime → ids from mimeinfo.cache / MimeType=, data dir order
    QHash<QString, QString> m_idPaths;          // id → .desktop path (first data dir wins)
    mutable QHash<QString, std::optional<DesktopApp>> m_apps;
    QHash<QString, QByteArray> m_stamps;        // watched files and dirs → inode, size, mtime at load
};

// the user's terminal: kdeglobals [General] TerminalService / TerminalApplication, else konsole,
// x-terminal-emulator, xdg-terminal-exec, gnome-terminal, xterm on PATH; argv to open it in folder
QStringList terminalCommand(const QString &kdeglobalsPath);

} // namespace erabu
