// hx-erabu extract: unpack any archive from the command line (ExtractCli.cpp)
#pragma once

#include <QStringList>

namespace erabu {

// args without the leading "extract"; returns the exit code
int runExtractCli(const QStringList &args);

} // namespace erabu
