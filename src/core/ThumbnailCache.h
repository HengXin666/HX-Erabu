// The freedesktop thumbnail cache Dolphin fills (~/.cache/thumbnails/<size>/<md5 of the file URI>.png)
#pragma once

#include <QString>

namespace erabu {

// the cached thumbnail of a file in the first size directory at least `edge` pixels, else the largest; "" if none
QString thumbnailFile(const QString &path, int edge = 128);

} // namespace erabu
