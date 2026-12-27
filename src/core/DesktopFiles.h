// Readers for the KDE / freedesktop files the picker shares with Dolphin: places, recent files, kdeglobals
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

namespace erabu {

struct Place
{
    QString label;
    QString path; // local path; non-file places (trash:/, remote:/) are dropped
    QString icon; // freedesktop icon name
    bool system = false;
};

struct RecentFile
{
    QString path;
    QDateTime modified;
};

// ~/.local/share/user-places.xbel; hidden entries skipped, order kept
QList<Place> readPlaces(const QString &xbelPath);
// ~/.local/share/recently-used.xbel; newest first, local files only, at most `limit`
QList<RecentFile> readRecent(const QString &xbelPath, int limit = 200);
// value of key in [group] of an ini-style KDE config file ("" when missing)
QString readKdeConfig(const QString &path, const QString &group, const QString &key);

QString placesFile();
QString recentFile();
QString kdeglobalsFile();
// kdeglobals [KFileDialog Settings] "Show hidden files"
bool kdeShowHidden();
// kdeglobals [Icons] Theme, breeze when unset
QString kdeIconTheme();

} // namespace erabu
