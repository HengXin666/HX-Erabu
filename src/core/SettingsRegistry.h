// Every row of Settings as data, as Arke's own table (crates/app/src/workspace/settings_panel/registry.rs): the page
// and group it is on, its place, what it holds (a field of settings.json, SettingsStore) and how it is drawn, its
// zh-CN words and the words search finds it by. The pages are drawn from this table in its order; the rows a reset
// copies are those that hold a setting. SettingsRegistryData.cpp is generated from Arke's table
// (scripts/arke/gen_settings_registry.py); this header and SettingsRegistry.cpp are the code around it.
#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace erabu {

struct SettingsPageDef
{
    QString id;    // PageId (registry.rs:30-43)
    QString title; // zh-CN
    QString icon;  // HX-UI icon name for Arke's Icon
};

struct SettingsRowDef
{
    QString key;     // Row::key, stable
    QString page;    // PageId
    QString group;   // GroupId
    int order;       // its place in the group
    bool sub;        // drawn under the row before it, in the same card
    QString setting; // the settings.json field it holds ("" for a button, a status, a note)
    // how it is drawn: toggle | choice | theme | accent | background | font | text | folder:<field> | homePart:<part> |
    // shortcuts | about | action:<name> | custom (a card of its own another area draws)
    QString kind;
    QString title;
    QString desc;
    QList<QPair<QString, QString>> choices; // value (as settings.json holds it, as text) -> zh-CN words
    QStringList keywords;
    int arkeLine;  // registry.rs line of the row
    QString notOnLinux; // why HX-Erabu does not show it ("" = shown)
    QString owner; // the area whose code reads the setting, when not this one ("listview", "window", ...): until it
                   // does, the row is not shown (SettingsRegistry::shown)
};

class SettingsRegistry
{
public:
    static const QList<SettingsPageDef> &pages();
    static const QList<SettingsRowDef> &rows();
    static QString groupTitle(const QString &group);
    // the rows HX-Erabu shows on a page, in order
    static QList<const SettingsRowDef *> rowsOf(const QString &page);
    static const SettingsRowDef *row(const QString &key);
    // search.rs: a row matches when every word of the query is in its title, its second line, a choice or a keyword,
    // case and width folded; in table order
    static QList<const SettingsRowDef *> search(const QString &query);
    // the rows of a page that hold a setting of the store ("Reset this page", reset.rs)
    static QStringList settingsOf(const QString &page);
    // keys of the areas that read their setting now; the registry's owner marks the rest (see SettingsRegistry.cpp)
    static bool inEffect(const SettingsRowDef &row);
    // drawn on its page and found by search: on Linux and in effect (a row nothing reads yet is left out, #69)
    static bool shown(const SettingsRowDef &row);
    // the pages with at least one row shown, in order
    static QList<SettingsPageDef> shownPages();
};

} // namespace erabu
