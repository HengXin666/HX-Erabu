// Name order as Arke shows it (crates/core/src/sort.rs natural_cmp): case-insensitive, digit runs compared by value
// ("2" before "10"), ASCII spaces and symbols before digits before letters, equal numbers with fewer leading zeros first
#pragma once

#include <QString>
#include <QStringView>

namespace erabu {

// A collation key whose plain UTF-16 order (QString::compare, case-sensitive) is the natural order of the names:
// every character case-folded, ASCII symbols moved below U+0042, every ASCII digit run written as U+0042, (run length
// without leading zeros + 1), the digits, (run length + 1). Equal keys ("A" and "a") are told apart by the raw names. Computed once per entry, on the worker
// thread, so sorting 100k names compares flat arrays instead of re-scanning digit runs
QString naturalSortKey(QStringView name);

// <0, 0, >0: the keys, then the raw names
int naturalCompare(const QString &a, const QString &b);

} // namespace erabu
