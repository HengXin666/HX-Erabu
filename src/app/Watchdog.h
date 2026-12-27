// systemd watchdog keepalive: when systemd sets WATCHDOG_USEC and NOTIFY_SOCKET (WatchdogSec= in the unit), a
// coarse timer on the main thread sends WATCHDOG=1 at half the interval (the one idle wakeup, see AGENTS.md).
// A hung event loop stops the pings, systemd kills the service, and OnFailure= routes the chooser back to KDE
#pragma once

#include <QObject>

namespace erabu {

// starts pinging if the service runs under a systemd watchdog; returns the interval in ms, 0 when not
int startWatchdog(QObject *parent);

} // namespace erabu
