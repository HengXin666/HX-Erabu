// systemd watchdog keepalive: when systemd sets WATCHDOG_USEC and NOTIFY_SOCKET (WatchdogSec= in the unit),
// a timer on the main thread sends WATCHDOG=1 at a third of the interval. A hung event loop stops the pings,
// systemd kills the service, and the unit's OnFailure= routes the file chooser back to KDE
#pragma once

#include <QObject>

namespace erabu {

// starts pinging if the service runs under a systemd watchdog; returns the interval in ms, 0 when not
int startWatchdog(QObject *parent);

} // namespace erabu
