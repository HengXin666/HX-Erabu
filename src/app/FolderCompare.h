// Comparing the two sides' folders, as Arke's arke_core::compare (crates/core/src/compare.rs): items are matched by
// name without case; an item on one side only is "unique"; two files are "newer" / "older" by modification time
// (within TIME_TOLERANCE, 2 s, the same time), else "differs" when their sizes differ; a file against a folder
// "differs"; two folders match. Pure: the rows come in, the marks by name come out (unit tested in tst_panes).
#pragma once

#include <QHash>
#include <QList>
#include <QString>

namespace erabu::compare {

struct Item {
    QString name;
    bool isDir = false;
    qint64 size = 0;
    qint64 mtime = -1; // ms since epoch, -1 unknown
};

struct Result {
    QHash<QString, QString> left, right; // name -> unique | newer | older | differs
};

inline constexpr qint64 kTimeTolerance = 2000; // TIME_TOLERANCE

inline Result compare(const QList<Item> &left, const QList<Item> &right)
{
    Result out;
    QHash<QString, const Item *> byKey;
    for (const Item &b : right)
        byKey.insert(b.name.toCaseFolded(), &b);
    QHash<QString, bool> matched;
    for (const Item &a : left) {
        const QString key = a.name.toCaseFolded();
        const Item *b = byKey.value(key);
        if (!b) {
            out.left.insert(a.name, QStringLiteral("unique"));
            continue;
        }
        matched.insert(key, true);
        if (a.isDir && b->isDir)
            continue;
        if (a.isDir != b->isDir) {
            out.left.insert(a.name, QStringLiteral("differs"));
            out.right.insert(b->name, QStringLiteral("differs"));
            continue;
        }
        const bool timed = a.mtime >= 0 && b->mtime >= 0 && qAbs(a.mtime - b->mtime) > kTimeTolerance;
        if (timed) {
            const bool newer = a.mtime > b->mtime;
            out.left.insert(a.name, newer ? QStringLiteral("newer") : QStringLiteral("older"));
            out.right.insert(b->name, newer ? QStringLiteral("older") : QStringLiteral("newer"));
        } else if (a.size != b->size) {
            out.left.insert(a.name, QStringLiteral("differs"));
            out.right.insert(b->name, QStringLiteral("differs"));
        }
    }
    for (const Item &b : right)
        if (!matched.contains(b.name.toCaseFolded()))
            out.right.insert(b.name, QStringLiteral("unique"));
    return out;
}

} // namespace erabu::compare
