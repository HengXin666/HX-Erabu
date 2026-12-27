#include "Watchdog.h"

#include <QTimer>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstring>

namespace erabu {

namespace {

// sd_notify without libsystemd: one datagram to $NOTIFY_SOCKET (a path, or @name for the abstract namespace)
void notify(const QByteArray &socketPath, const char *state)
{
    sockaddr_un addr{};
    if (socketPath.isEmpty() || socketPath.size() >= static_cast<qsizetype>(sizeof(addr.sun_path)))
        return;
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, socketPath.constData(), socketPath.size());
    if (addr.sun_path[0] == '@')
        addr.sun_path[0] = '\0';
    const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return;
    const auto len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + socketPath.size());
    ::sendto(fd, state, std::strlen(state), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&addr), len);
    ::close(fd);
}

} // namespace

int startWatchdog(QObject *parent)
{
    const QByteArray socketPath = qgetenv("NOTIFY_SOCKET");
    bool ok = false;
    const qlonglong usec = qEnvironmentVariable("WATCHDOG_USEC").toLongLong(&ok);
    if (socketPath.isEmpty() || !ok || usec <= 0)
        return 0;
    const int interval = static_cast<int>(qMax<qlonglong>(usec / 3000, 100));
    auto *timer = new QTimer(parent);
    timer->setTimerType(Qt::CoarseTimer);
    QObject::connect(timer, &QTimer::timeout, timer, [socketPath] { notify(socketPath, "WATCHDOG=1"); });
    timer->start(interval);
    notify(socketPath, "WATCHDOG=1");
    return interval;
}

} // namespace erabu
