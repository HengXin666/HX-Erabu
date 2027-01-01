// A path made short enough for a menu row, as Arke's path bar shortens its recent locations
// (crates/app/src/explorer/path_bar.rs:158 RECENT_COLUMNS, :161 `columns`, :171 `elide_path`;
// crates/app/src/explorer/elevate.rs:167 `shorten`)
#pragma once

#include <QString>

namespace erabu {

// columns a text takes: a wide character (U+2E80 and up, as in Chinese) counts as two
int textColumns(const QString &text);
// `name` cut in its middle to `max` characters with "…"; as it is when it fits or max < 3
QString shortenMiddle(const QString &name, int max);
// `text`, a path, with its middle left out when it is longer than `max` columns: the root (or the first folder),
// "…" and the last folders that fit; the last folder is always there, cut in its own middle when too long.
// Empty when it fits as it is
QString elidePath(const QString &text, int max);

inline constexpr int recentColumns = 36;

} // namespace erabu
