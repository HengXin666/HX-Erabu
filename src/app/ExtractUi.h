// hx-erabu extract --gui [--to here|subdir | -o DIR] ARCHIVE...: the small extract window (ExtractWindow.qml) Dolphin's
// service menu opens. Without --gui, `hx-erabu extract` is the engine's command line (no window).
#pragma once

namespace erabu {

int runExtractUi(int &argc, char **argv);

} // namespace erabu
