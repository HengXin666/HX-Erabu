// org.freedesktop.impl.portal.FileChooser for xdg-desktop-portal: OpenFile, SaveFile, SaveFiles with delayed
// replies and a Request object per call for Close. Calls the picker cannot take (UI missing, a dialog already
// open) are forwarded to KDE's backend with their original arguments
#pragma once

#include "Session.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>

namespace erabu {

inline constexpr char kBusName[] = "org.freedesktop.impl.portal.desktop.hxerabu";
inline constexpr char kObjectPath[] = "/org/freedesktop/portal/desktop";
inline constexpr char kKdeBusName[] = "org.freedesktop.impl.portal.desktop.kde";

class PortalService : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
    Q_PROPERTY(uint version READ version CONSTANT)

public:
    PortalService(QDBusConnection bus, PickerHost *picker, QObject *parent = nullptr);
    uint version() const { return 4; }
    // called by the Request object at the call's handle
    void close(const QString &handle);
    int pending() const { return static_cast<int>(m_calls.size()); }

public slots:
    uint OpenFile(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                  const QString &title, const QVariantMap &options, QVariantMap &results);
    uint SaveFile(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                  const QString &title, const QVariantMap &options, QVariantMap &results);
    uint SaveFiles(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                   const QString &title, const QVariantMap &options, QVariantMap &results);

signals:
    void callStarted(quint64 id, const QString &method);

private:
    struct Call
    {
        QDBusMessage message;
        QString handle;
        PickRequest request;
        bool forwarded = false;
    };
    uint start(PickMode mode, const QDBusObjectPath &handle, const QString &appId, const QString &parent,
               const QString &title, const QVariantMap &options);
    void forward(quint64 id);
    void finish(quint64 id, Response response, const PickResult &result);
    void reply(quint64 id, const QVariantList &arguments);

    QDBusConnection m_bus;
    PickerHost *m_picker;
    QHash<quint64, Call> m_calls;
    quint64 m_next = 1;
};

// org.freedesktop.impl.portal.Request at a call's handle path
class PortalRequest : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
public:
    PortalRequest(PortalService *service, QString handle) : QObject(service), m_service(service), m_handle(std::move(handle)) {}
public slots:
    void Close() { m_service->close(m_handle); }

private:
    PortalService *m_service;
    QString m_handle;
};

QVariantMap resultsToPortal(const PickRequest &request, const PickResult &result);

} // namespace erabu
