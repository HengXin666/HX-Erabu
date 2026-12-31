// "Open with": which programs open a MIME type, read the way the XDG specs say (mime-apps, desktop-entry) and
// KDE follows: mimeapps.list in config and data dirs ([Default Applications], [Added Associations],
// [Removed Associations], desktop-specific files first), then mimeinfo.cache / the desktop files' MimeType,
// parent types and aliases through QMimeDatabase. Also the Exec line turned into argument lists, and the terminal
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
};

class MimeApps
{
public:
    // configDirs: $XDG_CONFIG_HOME then $XDG_CONFIG_DIRS; dataDirs: $XDG_DATA_HOME then $XDG_DATA_DIRS;
    // desktops: $XDG_CURRENT_DESKTOP lowercased (kde)
    MimeApps(QStringList configDirs, QStringList dataDirs, QStringList desktops);
    // from the environment
    static MimeApps fromEnvironment();

    // the program that opens this type (its own default, else a parent's, else the first association)
    std::optional<DesktopApp> defaultFor(const QString &mime) const;
    // programs for this type: the default first, then the associations; each once, hidden ones left out
    QList<DesktopApp> appsFor(const QString &mime) const;
    // programs for every one of these types (a multi-selection), default of the first type first
    QList<DesktopApp> appsForAll(const QStringList &mimes) const;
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
    static std::optional<DesktopApp> parseDesktopFile(const QString &path, const QString &id);

private:
    struct ListFile
    {
        QString path;
        QHash<QString, QStringList> defaults, added, removed;
    };
    void load();
    QString desktopFilePath(const QString &id) const;
    QStringList typeChain(const QString &mime) const;
    QStringList associated(const QString &mime) const;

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
