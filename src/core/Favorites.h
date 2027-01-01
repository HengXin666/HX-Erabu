// The favorites as Arke lays them out (crates/app/src/settings/favorites.rs, settings/groups.rs): up to twelve
// tiles, the list under them, the list's groups, and "Show all as list". Which folders are favorites, their order in
// the list and their names and icons are KDE's places file's (UserPlaces); this keeps only what Arke adds on top:
// which of them are tiles and in what order, the groups and whether each is folded. Plain data, kept in the view
// store's "ui" as JSON
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace erabu {

class Favorites
{
public:
    static constexpr int max = 12; // Arke settings.rs:53 FAVORITES_MAX

    struct Group
    {
        QString name;
        QStringList items;
        bool folded = false;
    };

    // `all`: every favorite folder in the places file's order; `defaults`: the folders that are tiles while the user
    // has not arranged them (Arke favorites.rs:13: the known folders Desktop, Downloads, Documents, Pictures, Music,
    // Videos that are there)
    void setFavorites(const QStringList &all, const QStringList &defaults);

    QStringList tiles() const;       // the tiles in order; none while shown as a list
    QStringList list() const;        // the rows not in a group, in the file's order
    QList<Group> groups() const;     // each with its favorites in the file's order
    bool asList() const { return m_asList; }
    QString groupOf(const QString &path) const;
    bool onTiles(const QString &path) const { return tiles().contains(path); }
    // whether a favorite in the list could go back to the tiles: "Show all as list" offered while shown as a list
    // (Arke sections.rs:291 `has_row_for_tiles`)
    bool hasRowForTiles() const;

    enum Placed { Already, Tiles, List, AsList };
    // where a folder made a favorite goes (favorites.rs:62 `pin`): Already when it is one; the caller then adds it to
    // the places file
    Placed pin(const QString &path);
    void remove(const QString &path);
    void moveToList(const QString &path);  // a tile down to the list
    bool moveToTiles(const QString &path); // a row up to the tiles, while they are not full
    void moveTile(const QString &path, int to);
    void setAsList(bool on);
    // groups (settings/groups.rs): a new one with the favorite in it, named "新分组" (with a number when taken)
    QString newGroup(const QString &path);
    void moveToGroup(const QString &path, const QString &group); // empty: out of its group
    bool renameGroup(const QString &name, const QString &to);
    void deleteGroup(const QString &name);
    void toggleGroup(const QString &name);
    void moveGroup(const QString &name, int to);

    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);

private:
    QStringList m_all;
    QStringList m_defaults;
    bool m_explicit = false; // tiles arranged by the user (Arke `favorites: Some`)
    QStringList m_tiles;
    bool m_asList = false;
    QList<Group> m_groups;
    void materialize();
};

} // namespace erabu
