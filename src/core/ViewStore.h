// Remembered per folder (sort, view), per app (last folder) and for the window (folded sidebar sections), kept in one small JSON file (StateFile, schema 1)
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
    QString view = QStringLiteral("list"); // list | grid
    // the Icons view's size, the edge of a tile's picture in px: Arke's IconSize (crates/app/src/explorer/icons.rs:157-184),
    // 48 small, 64 medium, 88 large (the default), 192 extra large, up to 256
    int icon = 88;
    bool operator==(const FolderView &o) const
    {
        return sort == o.sort && ascending == o.ascending && view == o.view && icon == o.icon;
    }
};

class ViewStore
{
public:
    explicit ViewStore(QString file);
    FolderView folderView(const QString &dir) const;
    void setFolderView(const QString &dir, const FolderView &v);
    QString lastFolder(const QString &appId) const;
    void setLastFolder(const QString &appId, const QString &dir);
    // the sidebar sections folded to their headings ("favorites", "thisPc", "network")
    QStringList collapsedSections() const;
    void setSectionCollapsed(const QString &section, bool collapsed);
    // atomic; false when it could not write, or the file is of a newer build (then it is left as it is)
    bool save();
    bool readOnly() const { return m_readOnly; }
    static QString defaultFile();
    static constexpr int maxFolders = 500;
    static constexpr int schema = 1; // 0: the file before it had "version"

private:
    hxui::update::StateFile m_file;
    QJsonObject m_dirs;
    QJsonObject m_apps;
    QJsonObject m_ui; // "ui": sidebar state; an additive key, carried by older builds' StateFile
    qint64 m_tick = 0;
    bool m_readOnly = false;
};

} // namespace erabu
