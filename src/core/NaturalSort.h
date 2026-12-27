// Name order as Dolphin shows it: case-insensitive, digit runs compared by value ("2" before "10")
#pragma once

#include <QString>

namespace erabu {

int naturalCompare(const QString &a, const QString &b);

} // namespace erabu
