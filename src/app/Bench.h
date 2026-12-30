// hx-erabu bench: a D-Bus client of the running service. --soak N opens and closes the dialog N times and
// prints one CSV line per round (client ms to Shown, in-process first-frame ms, service RSS and Pss);
// --idle S samples the service's CPU time over S seconds. --via-portal goes through xdg-desktop-portal.
// --list DIR [--runs N] needs no service: it times the folder model on DIR in this process (see Bench.cpp)
#pragma once

#include <QStringList>

namespace erabu {

int runBench(const QStringList &args);

} // namespace erabu
