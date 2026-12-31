// hx-erabu compress: files and folders into a zip / 7z / tar.zst / tar.gz from the command line (CompressCli.cpp)
#pragma once

#include <QStringList>

namespace erabu {

// args without the leading "compress"; returns the exit code (archive::Status, 1 = usage)
int runCompressCli(const QStringList &args);

} // namespace erabu
