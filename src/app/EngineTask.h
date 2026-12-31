// The app's ExtractTask: archive::ExtractJob on the engine's pool, asking through ArchiveTasks. Detection runs on
// the job's worker (Deep when Quick finds nothing), so starting one never blocks the UI thread.
#pragma once

#include "ArchiveTasks.h"

namespace erabu {

std::unique_ptr<ExtractTask> makeEngineTask(const QString &archive, const QString &destination);

} // namespace erabu
