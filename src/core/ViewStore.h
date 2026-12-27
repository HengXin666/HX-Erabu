// Remembered per folder (sort, view) and per app (last folder), kept in one small JSON file
#pragma once

#include <QJsonObject>
#include <QString>

namespace erabu {

struct FolderView
{
    QString sort = QStringLiteral("name"); // name | size | modified | type
    bool ascending = true;
    QString view = QStringLiteral("list"); // list | grid
    bool operator==(const FolderView &o) const { return sort == o.sort && ascending == o.ascending && view == o.view; }
};

class ViewStore
{
public:
    explicit ViewStore(QString file);
    FolderView folderView(const QString &dir) const;
    void setFolderView(const QString &dir, const FolderView &v);
    QString lastFolder(const QString &appId) const;
    void setLastFolder(const QString &appId, const QString &dir);
    bool save() const; // atomic; returns false when it could not write
    static QString defaultFile();
    static constexpr int maxFolders = 500;

private:
    QString m_file;
    QJsonObject m_dirs;
    QJsonObject m_apps;
    qint64 m_tick = 0;
};

} // namespace erabu
