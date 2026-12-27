#include "PortalService.h"

#include "DBusPlain.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QTimer>

#include <climits>

Q_LOGGING_CATEGORY(lcPortal, "hx.erabu.portal")

namespace erabu {

namespace {

const char *methodName(PickMode m)
{
    switch (m) {
    case PickMode::Open: return "OpenFile";
    case PickMode::Save: return "SaveFile";
    case PickMode::SaveFiles: return "SaveFiles";
    }
    return "OpenFile";
}

} // namespace

QVariantMap resultsToPortal(const PickRequest &request, const PickResult &result)
{
    QVariantMap out;
    out.insert(QStringLiteral("uris"), result.uris);
    if (result.filter >= 0 && result.filter < request.filters.size())
        out.insert(QStringLiteral("current_filter"), QVariant::fromValue(DBusFilter::from(request.filters.at(result.filter))));
    if (!result.choices.isEmpty()) {
        QList<DBusChoice> choices;
        for (const auto &[id, value] : result.choices)
            choices.append({id, value});
        out.insert(QStringLiteral("choices"), QVariant::fromValue(choices));
    }
    if (request.mode != PickMode::Open)
        out.insert(QStringLiteral("writable"), true);
    return out;
}

PortalService::PortalService(QDBusConnection bus, PickerHost *picker, QObject *parent)
    : QObject(parent), m_bus(std::move(bus)), m_picker(picker)
{
    connect(m_picker, &PickerHost::finished, this, &PortalService::finish);
}

uint PortalService::OpenFile(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                             const QString &title, const QVariantMap &options, QVariantMap &)
{
    return start(PickMode::Open, handle, app_id, parent_window, title, options);
}

uint PortalService::SaveFile(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                             const QString &title, const QVariantMap &options, QVariantMap &)
{
    return start(PickMode::Save, handle, app_id, parent_window, title, options);
}

uint PortalService::SaveFiles(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                              const QString &title, const QVariantMap &options, QVariantMap &)
{
    return start(PickMode::SaveFiles, handle, app_id, parent_window, title, options);
}

uint PortalService::start(PickMode mode, const QDBusObjectPath &handle, const QString &appId, const QString &parent,
                          const QString &title, const QVariantMap &options)
{
    setDelayedReply(true);
    const quint64 id = m_next++;
    Call call;
    call.message = message();
    call.handle = handle.path();
    call.request = PickRequest::fromOptions(mode, appId, parent, title, toPlain(options));
    m_calls.insert(id, call);
    emit callStarted(id, QString::fromLatin1(methodName(mode)));

    auto *req = new PortalRequest(this, call.handle);
    if (!m_bus.registerObject(call.handle, req, QDBusConnection::ExportAllSlots))
        qCWarning(lcPortal) << "could not export Request at" << call.handle;

    if (!m_picker->available() || m_picker->busy()) {
        qCInfo(lcPortal) << methodName(mode) << "forwarded to KDE:" << (m_picker->available() ? "busy" : "no UI");
        forward(id);
        return 0;
    }
    qCInfo(lcPortal) << methodName(mode) << "from" << appId << "parent" << parent;
    m_picker->begin(id, m_calls[id].request);
    return 0;
}

void PortalService::forward(quint64 id)
{
    Call &call = m_calls[id];
    call.forwarded = true;
    QDBusMessage fwd = QDBusMessage::createMethodCall(QLatin1String(kKdeBusName), QLatin1String(kObjectPath),
                                                      call.message.interface(), call.message.member());
    fwd.setArguments(call.message.arguments());
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(fwd, INT_MAX), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, id](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && r.arguments().size() >= 2) {
            reply(id, r.arguments()); // as KDE sent it, so typed results keep their signatures
            return;
        }
        qCWarning(lcPortal) << "KDE backend failed:" << r.errorMessage();
        reply(id, {static_cast<uint>(Response::Other), QVariantMap{}});
    });
}

void PortalService::close(const QString &handle)
{
    for (auto it = m_calls.begin(); it != m_calls.end(); ++it) {
        if (it->handle != handle)
            continue;
        const quint64 id = it.key();
        if (it->forwarded) {
            m_bus.asyncCall(QDBusMessage::createMethodCall(QLatin1String(kKdeBusName), handle,
                                                           QStringLiteral("org.freedesktop.impl.portal.Request"),
                                                           QStringLiteral("Close")));
        } else {
            m_picker->cancel(id);
            reply(id, {static_cast<uint>(Response::Other), QVariantMap{}});
        }
        return;
    }
}

void PortalService::finish(quint64 id, Response response, const PickResult &result)
{
    const auto it = m_calls.constFind(id);
    if (it == m_calls.constEnd())
        return;
    const QVariantMap results = response == Response::Success ? resultsToPortal(it->request, result) : QVariantMap{};
    reply(id, {static_cast<uint>(response), results});
}

void PortalService::reply(quint64 id, const QVariantList &arguments)
{
    const auto it = m_calls.constFind(id);
    if (it == m_calls.constEnd())
        return;
    m_bus.send(it->message.createReply(arguments));
    if (QObject *req = m_bus.objectRegisteredAt(it->handle))
        req->deleteLater();
    m_bus.unregisterObject(it->handle);
    m_calls.erase(it);
}

} // namespace erabu
