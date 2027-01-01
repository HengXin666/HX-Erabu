// One name conflict of a copy or move (Arke crates/app/src/explorer/conflicts.rs Conflict, Side) and the scan that finds
// them before the job runs; ConflictResolver.h is the dialog's state
#pragma once

#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include <atomic>

namespace erabu {

struct ConflictSide
{
    bool dir = false;
    bool link = false;
    bool known = false;  // it could be read
    qint64 size = 0;
    QDateTime modified;
};

struct Conflict
{
    QString source;      // the item being copied or moved
    QString target;      // where it would land: taken
    QString rel;         // its path below the destination ("a/b.txt" when it sits in a merged folder)
    ConflictSide incoming, existing;

    bool allowsReplace() const; // a file against a file (conflicts.rs:97-101)
    // 1: the incoming one is newer, 0: what is there is, -1: as old or unknown (conflicts.rs:103-109)
    int newer() const;
};

// what copying or moving `sources` into `dest` meets there, folders merged at every depth (conflicts.rs:377-470).
// Stops early (and returns what it has) when cancel is set
QList<Conflict> scanConflicts(const QStringList &sources, const QString &dest, bool move, const std::atomic_bool *cancel = nullptr);

// "12 KB · 2027/1/1 10:00" for a file, "文件夹 · …" for a folder (conflict_dialog.rs:204-226)
QString conflictDetails(const ConflictSide &side);

} // namespace erabu

Q_DECLARE_METATYPE(QList<erabu::Conflict>)
