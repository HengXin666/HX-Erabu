// The 回收站 page's list (Arke crates/app/src/recycle_bin.rs and recycle_bin/*: columns.rs, sort.rs, rows.rs,
// menu.rs), over the freedesktop trashes as Arke's Linux build lists them: the home trash and each mount's
// $topdir/.Trash/$uid and $topdir/.Trash-$uid. Rows: name, original location (原位置), deletion date (删除日期), size;
// sorted by a column, filtered by the search box (name or original location, recycle_bin page_filter). Restore
// (还原), restore all (全部还原), delete permanently (永久删除), empty (清空回收站). Listing and the actions run on the
// calling thread here; the page's host runs them off the UI thread when the bin is big
#pragma once

#include "Trash.h"

#include <QAbstractListModel>
#include <QDateTime>

namespace erabu {

class TrashBin : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int total READ total NOTIFY countChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY countChanged)
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY sortChanged)
    Q_PROPERTY(bool ascending READ ascending NOTIFY sortChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY countChanged)
public:
    enum Role { NameRole = Qt::UserRole + 1, FromRole, DeletedRole, DeletedTextRole, SizeRole, SizeTextRole, PathRole, IsDirRole, OriginalRole, IconNameRole };
    struct Item
    {
        TrashedItem t;
        QString name;
        QDateTime deleted;
        qint64 size = 0;
        bool dir = false;
    };

    explicit TrashBin(QObject *parent = nullptr);
    // the trash folders to list (default: the home trash and the mounts'); tests give their own
    void setTrashDirs(const QStringList &dirs) { m_dirs = dirs; }
    static QStringList trashDirs();

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_shown.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int total() const { return int(m_items.size()); }
    QString filter() const { return m_filter; }
    void setFilter(const QString &f);
    QString sortKey() const { return m_sortKey; }
    bool ascending() const { return m_ascending; }
    QString summary() const; // recycle.summary: "%1 个项目，共 %2"

    // reads the trashes again (F5, after an action)
    Q_INVOKABLE void reload();
    // name | from | deleted | size (recycle_bin/sort.rs); the same key again turns the order round
    Q_INVOKABLE void sortBy(const QString &key);
    // the rows' trashed paths (their keys)
    Q_INVOKABLE QStringList pathsOf(const QList<int> &rows) const;
    // 还原: back where they were; the ones that could not be are named in failed(); returns how many went
    Q_INVOKABLE int restore(const QStringList &trashedPaths);
    Q_INVOKABLE int restoreAll();
    // 永久删除 / 清空回收站 (the page asks first)
    Q_INVOKABLE int purge(const QStringList &trashedPaths);
    Q_INVOKABLE int empty();
    // 打开原位置: the folder it was deleted from
    Q_INVOKABLE QString originalFolder(const QString &trashedPath) const;

    // reads a .trashinfo: Path (percent-encoded, relative to the trash's topdir when not absolute) and DeletionDate
    static bool parseInfo(const QByteArray &text, const QString &topdir, QString *path, QDateTime *when);

signals:
    void countChanged();
    void sortChanged();
    // recycle.restored / purged and what failed, for the page's toast
    void done(const QString &text, bool ok);
    // a restore ran (restore_undo.rs): `places` are where the restored items are now; `undoable` when every one of
    // them was new where it went, so Ctrl+Z can send them back to the trash; otherwise Ctrl+Z says it can't
    void restored(const QStringList &places, bool undoable);

private:
    void arrange();
    int act(const QStringList &paths, bool restore);
    QStringList m_dirs;
    QList<Item> m_items;
    QList<int> m_shown;
    QString m_filter;
    QString m_sortKey = QStringLiteral("deleted");
    bool m_ascending = false;
};

} // namespace erabu
