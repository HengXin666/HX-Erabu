// Name order as Dolphin shows it: case-insensitive, digit runs compared by value ("2" before "10")
#pragma once

#include <QString>
#include <QStringView>

namespace erabu {

// A collation key whose plain UTF-16 order (QString::compare, case-sensitive) is the natural order of the names:
// every character case-folded, every digit run written as U+0030, (run length without leading zeros + 1), the
// digits. Equal keys ("a01" and "a1") are told apart by the raw names. Computed once per entry, on the worker
// thread, so sorting 100k names compares flat arrays instead of re-scanning digit runs
QString naturalSortKey(QStringView name);

// <0, 0, >0: the keys, then the raw names
int naturalCompare(const QString &a, const QString &b);

} // namespace erabu
