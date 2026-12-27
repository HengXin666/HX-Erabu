#include "Bench.h"

#include "PortalService.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QTextStream>
#include <QThread>
#include <QTimer>

#include <climits>
#include <unistd.h>

namespace erabu {

namespace {

class ShownWaiter : public QObject
{
    Q_OBJECT
public:
    double ms = -1;
    bool got = false;
public slots:
    void onShown(double v)
    {
        ms = v;
        got = true;
        emit arrived();
    }
signals:
    void arrived();
};

qint64 statusKb(uint pid, const char *key)
{
    QFile f(QStringLiteral("/proc/%1/%2").arg(pid).arg(qstrcmp(key, "Pss:") == 0 ? QStringLiteral("smaps_rollup") : QStringLiteral("status")));
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.startsWith(key))
            return line.mid(qstrlen(key)).trimmed().split(' ').value(0).toLongLong();
    }
    return -1;
}

double cpuSeconds(uint pid)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    const QByteArray s = f.readAll();
    const QList<QByteArray> fields = s.mid(s.lastIndexOf(')') + 2).split(' ');
    return (fields.value(11).toLongLong() + fields.value(12).toLongLong()) / double(sysconf(_SC_CLK_TCK));
}

bool waitFor(ShownWaiter &w, int timeoutMs)
{
    if (w.got)
        return true;
    QEventLoop loop;
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    QObject::connect(&w, &ShownWaiter::arrived, &loop, &QEventLoop::quit);
    loop.exec();
    return w.got;
}

} // namespace

int runBench(const QStringList &args)
{
    QTextStream out(stdout);
    QTextStream err(stderr);
    int soak = 0;
    int idle = 0;
    bool viaPortal = false;
    int holdMs = 150;
    for (qsizetype i = 0; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--soak") && i + 1 < args.size())
            soak = args[++i].toInt();
        else if (args[i] == QLatin1String("--idle") && i + 1 < args.size())
            idle = args[++i].toInt();
        else if (args[i] == QLatin1String("--hold") && i + 1 < args.size())
            holdMs = args[++i].toInt();
        else if (args[i] == QLatin1String("--via-portal"))
            viaPortal = true;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString name = qEnvironmentVariable("HX_ERABU_BUS", QString::fromLatin1(kBusName));
    if (!bus.interface()->isServiceRegistered(name)) {
        bus.interface()->startService(name);
        QThread::msleep(300);
    }
    const uint pid = bus.interface()->servicePid(name);
    if (!pid) {
        err << "bench: " << name << " is not running\n";
        return 2;
    }
    ShownWaiter waiter;
    bus.connect(name, QStringLiteral("/org/hx/Erabu"), QStringLiteral("org.hx.Erabu1"), QStringLiteral("Shown"), &waiter, SLOT(onShown(double)));

    if (soak > 0)
        out << "round,client_ms,frame_ms,rss_kb,pss_kb\n";
    for (int i = 1; i <= soak; ++i) {
        waiter.got = false;
        QElapsedTimer clock;
        clock.start();
        QString request;
        if (viaPortal) {
            QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
                                                               QStringLiteral("/org/freedesktop/portal/desktop"),
                                                               QStringLiteral("org.freedesktop.portal.FileChooser"),
                                                               QStringLiteral("OpenFile"));
            const QString token = QStringLiteral("erabu_bench_%1").arg(i);
            call << QString() << QStringLiteral("HX-Erabu bench") << QVariantMap{{QStringLiteral("handle_token"), token}};
            const QDBusMessage r = bus.call(call);
            if (r.type() != QDBusMessage::ReplyMessage) {
                err << "bench: portal OpenFile failed: " << r.errorMessage() << "\n";
                return 3;
            }
            request = r.arguments().value(0).value<QDBusObjectPath>().path();
        } else {
            request = QStringLiteral("/org/hx/erabu/bench/r%1").arg(i);
            QDBusMessage call = QDBusMessage::createMethodCall(name, QLatin1String(kObjectPath),
                                                               QStringLiteral("org.freedesktop.impl.portal.FileChooser"),
                                                               QStringLiteral("OpenFile"));
            call << QVariant::fromValue(QDBusObjectPath(request)) << QStringLiteral("hx-erabu-bench") << QString()
                 << QStringLiteral("HX-Erabu bench") << QVariantMap{};
            bus.asyncCall(call, INT_MAX);
        }
        if (!waitFor(waiter, 5000)) {
            err << "bench: round " << i << " never showed\n";
            return 4;
        }
        const double clientMs = clock.nsecsElapsed() / 1e6;
        QEventLoop hold;
        QTimer::singleShot(holdMs, &hold, &QEventLoop::quit);
        hold.exec();
        const QString service = viaPortal ? QStringLiteral("org.freedesktop.portal.Desktop") : name;
        const QString iface = viaPortal ? QStringLiteral("org.freedesktop.portal.Request") : QStringLiteral("org.freedesktop.impl.portal.Request");
        bus.call(QDBusMessage::createMethodCall(service, request, iface, QStringLiteral("Close")));
        QEventLoop settle;
        QTimer::singleShot(100, &settle, &QEventLoop::quit);
        settle.exec();
        out << i << ',' << QString::number(clientMs, 'f', 1) << ',' << QString::number(waiter.ms, 'f', 1) << ','
            << statusKb(pid, "VmRSS:") << ',' << statusKb(pid, "Pss:") << '\n';
        out.flush();
    }
    if (idle > 0) {
        const double before = cpuSeconds(pid);
        QThread::sleep(idle);
        const double after = cpuSeconds(pid);
        out << "idle_seconds," << idle << ",cpu_seconds," << QString::number(after - before, 'f', 3) << ",rss_kb,"
            << statusKb(pid, "VmRSS:") << ",pss_kb," << statusKb(pid, "Pss:") << '\n';
    }
    return 0;
}

} // namespace erabu

#include "Bench.moc"
