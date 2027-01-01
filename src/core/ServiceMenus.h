// 更多选项 ▸ on Linux: KDE's service menus (Dolphin's kio/servicemenus and the older kservices5/ServiceMenus), read,
// matched and started as Arke's crates/platform/src/linux/file_actions.rs does (Catalog::read, parse_service_menu,
// ServiceMenu::applies / rows, kde_rows, tidy). Nemo's actions, Thunar's custom actions, Caja's and the GNOME / Nemo /
// Caja scripts that Arke also reads are not read here (docs/arke-parity/menu-ops.md). Qt Core only: the D-Bus
// questions (X-KDE-ShowIfRunning / X-KDE-ShowIfDBusCall) are asked through the probes the host gives
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace erabu {

class ServiceMenus
{
public:
    struct Item
    {
        QString path;
        bool isDir = false;
    };
    // a program to start (file_actions.rs Launch): argv, in dir, in a terminal or not
    struct Launch
    {
        QStringList argv;
        QString dir;
        bool terminal = false;
    };
    // a row (file_actions.rs Entry): an action, a submenu or a line
    struct Row
    {
        enum Kind { Action, Submenu, Separator } kind = Action;
        QString label;
        QString icon;             // icon theme name
        QList<Launch> launches;   // Action
        QList<Row> children;      // Submenu
        bool operator==(const Row &o) const
        {
            return kind == o.kind && label == o.label && icon == o.icon && children == o.children;
        }
    };
    // how the questions to the running system are answered; unset: they hold (Probe::Assume)
    struct Probes
    {
        std::function<bool(const QString &busName)> hasOwner;                    // X-KDE-ShowIfRunning
        std::function<bool(const QString &call, const QStringList &uris)> callSaysYes; // X-KDE-ShowIfDBusCall
    };
    using Types = std::function<QStringList(const Item &)>; // an item's type and its ancestors (MimeDb lineage)
    using Installed = std::function<bool(const QString &program)>;

    ServiceMenus() = default;
    // reads the .desktop files of <dataDir>/kio/servicemenus and <dataDir>/kservices5/ServiceMenus, dataDirs first
    // the user's ($XDG_DATA_HOME) then $XDG_DATA_DIRS; a file of the user's own counts only when executable
    static ServiceMenus read(const QStringList &dataDirs, const QString &dataHome, const QStringList &localeKeys,
                             const Installed &installed);
    // read() from the environment: $XDG_DATA_HOME / $XDG_DATA_DIRS, LC_ALL / LC_MESSAGES / LANG, PATH
    static ServiceMenus fromEnvironment();
    // one service menu file's text (path: the file) added; false when it is hidden, not a service, or has nothing
    bool add(const QString &text, const QString &path, const QStringList &localeKeys, const Installed &installed);
    bool isEmpty() const { return m_menus.isEmpty(); }

    // the rows for items in folder (none: the folder's empty space, which has the folder's menus)
    QList<Row> rows(const QList<Item> &items, const QString &folder, const Types &types, const Probes &probes = {}) const;

    // file_actions.rs locale_keys: "zh_CN.UTF-8" → zh_CN, zh; "sr_RS@latin" → sr_RS@latin, sr_RS, sr@latin, sr
    static QStringList localeKeys(const QString &posix);
    // a KDE type pattern (all/all, all/allfiles, image/*, text/plain) against an item of these types
    static bool typeMatches(const QString &pattern, const Item &item, const QStringList &lineage);
    // without lines at the ends or two in a row
    static QList<Row> tidy(const QList<Row> &rows);

private:
    struct Action
    {
        bool separator = false;
        QString name, icon, exec;
        bool terminal = false;
    };
    struct Menu
    {
        QString file;
        QStringList mimeTypes, excluded, protocols;
        QString submenu;
        int min = -1, max = -1;
        QList<int> required;
        QString showIfRunning, showIfCall;
        QList<Action> actions;
        bool applies(const QList<Item> &items, const Types &types, const Probes &probes) const;
        QList<Row> rows(const QList<Item> &items, const QString &folder) const;
    };
    QList<Menu> m_menus;
};

} // namespace erabu
