// Remembered per folder (sort, view), per app (last folder) and for the window (folded sidebar sections), kept in one small JSON file (StateFile, schema 1); app-wide switches ("ui" too)
#pragma once

#include "update/state_file.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace erabu {

struct FolderView
{
    QString sort = QStringLiteral("name"); // name | size | modified | type
    bool ascending = true;
    QString view = QStringLiteral("list"); // list (Arke's Details) | grid (Icons) | flow (Arke's List, #364)
    // the Icons view's size, the edge of a tile's picture in px: Arke's IconSize (crates/app/src/explorer/icons.rs:157-184),
    // 48 small, 64 medium, 88 large (the default), 192 extra large, up to 256
    int icon = 88;
    // the Details columns picked in this folder (ListColumns::toJson; folder_views.rs:78-79, #732 #1020); empty: the
    // app-wide ones
    QJsonObject columns;
    // grouped by the sort column (folder_views.rs: its grouping, #478); off by default as Arke's group_by
    bool grouped = false;
    bool operator==(const FolderView &o) const
    {
        return sort == o.sort && ascending == o.ascending && view == o.view && icon == o.icon && columns == o.columns
               && grouped == o.grouped;
    }
};

class ViewStore
{
public:
    explicit ViewStore(QString file);
    FolderView folderView(const QString &dir) const;
    void setFolderView(const QString &dir, const FolderView &v);
    // app-wide switches, kept under "ui" (e.g. archivesAsFolders)
    bool pref(const QString &key, bool fallback = false) const { return m_ui.value(key).toBool(fallback); }
    void setPref(const QString &key, bool on) { m_ui.insert(key, on); }
    QString lastFolder(const QString &appId) const;
    void setLastFolder(const QString &appId, const QString &dir);
    // the sidebar sections folded to their headings ("favorites", "thisPc", "network")
    QStringList collapsedSections() const;
    void setSectionCollapsed(const QString &section, bool collapsed);
    // other window-wide state under "ui": "columns" (the app-wide Details columns), "tags" (tag colors)
    QJsonObject uiObject(const QString &key) const;
    void setUiObject(const QString &key, const QJsonObject &o);
    // the folders visited or typed lately, newest first, each once, at most maxRecent (Arke session_state.rs:191
    // `remember`, settings.rs:51 RECENT_MAX = 50); false when it was first already
    bool rememberLocation(const QString &path);
    QStringList recentLocations() const;
    void clearRecentLocations();
    static constexpr int maxRecent = 50;
    // the sidebar's other state under "ui" (SidebarState): hidden sections and places, their order, the tiles,
    // the favorites' groups, the width; additive keys, so older builds carry them as they are
    QJsonValue uiValue(const QString &key) const { return m_ui.value(key); }
    void setUiValue(const QString &key, const QJsonValue &value);
    // the browse window's tabs and sides when it closed (PanesController::save), under "ui"/"session"
    QJsonObject session() const;
    void setSession(const QJsonObject &session);
    // atomic; false when it could not write, or the file is of a newer build (then it is left as it is)
    bool save();
    bool readOnly() const { return m_readOnly; }
    static QString defaultFile();
    // the Downloads folder (XDG_DOWNLOAD_DIR, as Arke's places read it: platform/linux/shell.rs:109): with nothing
    // remembered it opens newest first (folder_view.rs:312-331 is_downloads / unremembered_view); empty: none
    void setDownloads(const QString &dir) { m_downloads = dir; }
    static QString downloadsFolder();
    static constexpr int maxFolders = 500;
    static constexpr int schema = 1; // 0: the file before it had "version"

private:
    hxui::update::StateFile m_file;
    QJsonObject m_dirs;
    QJsonObject m_apps;
    QJsonObject m_ui; // "ui": sidebar state, recent locations; an additive key, carried by older builds' StateFile
    QString m_downloads = downloadsFolder();
    qint64 m_tick = 0;
    bool m_readOnly = false;
};

} // namespace erabu
