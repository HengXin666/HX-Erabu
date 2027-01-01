// The names Arke gives what compressing makes (crates/app/src/explorer/menu/archive.rs:439-489): the zip of one item
// is named after it (a file without its extension, a folder whole), the zip of several items that sit directly in the
// folder shown after that folder (as WinRAR, 7-Zip and Bandizip do, Arke #409), unless they all share one name but
// for their extensions (trip.jpg, trip.raw: "trip"), come from other folders, or the folder has no name (a root).
#pragma once

#include <QList>
#include <QString>

namespace erabu {

struct NamedItem
{
    QString path;
    bool isDir = false;
};

// the zip's name without ".zip" for items compressed in the folder `dir` (empty: none shown); items is not empty
QString zipStemForTargets(const QString &dir, const QList<NamedItem> &items);

} // namespace erabu
