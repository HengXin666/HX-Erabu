// One browse window (Arke's "Single window", on by default, features.md:137-142; session.rs, app_windows.rs):
// `hx-erabu [PATH]` started while a browse window is open hands PATH to it over D-Bus (org.hx.Erabu.Browse) and
// exits, and that window opens it in a tab (one tab per folder: the tab already on it comes forward) and comes to
// the front. The window's own 新窗口 (Ctrl+N) starts one with ERABU_NEW_WINDOW=1, which opens a window of its own.
#pragma once

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QObject>
#include <functional>

namespace erabu {

inline constexpr char kBrowseService[] = "org.hx.Erabu.Browse";
inline constexpr char kBrowsePath[] = "/org/hx/Erabu/Browse";

class BrowseService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hx.Erabu.Browse")

public:
    explicit BrowseService(std::function<void(const QString &)> open, QObject *parent = nullptr)
        : QObject(parent), m_open(std::move(open))
    {
    }

    // the running window takes PATH; false when there is none to take it (this start opens its own)
    static bool handOver(const QString &path)
    {
        if (qEnvironmentVariableIsSet("ERABU_NEW_WINDOW"))
            return false;
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || !bus.interface() || !bus.interface()->isServiceRegistered(QLatin1String(kBrowseService)))
            return false;
        QDBusMessage m = QDBusMessage::createMethodCall(QLatin1String(kBrowseService), QLatin1String(kBrowsePath),
                                                        QLatin1String(kBrowseService), QStringLiteral("Open"));
        m << path;
        return bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage;
    }
    // this window takes the paths later starts hand over
    bool serve()
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        return bus.isConnected() && bus.registerObject(QLatin1String(kBrowsePath), this, QDBusConnection::ExportAllSlots)
            && bus.registerService(QLatin1String(kBrowseService));
    }

public slots:
    void Open(const QString &path) { m_open(path); }

private:
    std::function<void(const QString &)> m_open;
};

} // namespace erabu
