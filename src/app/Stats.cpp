#include "Stats.h"

#include "Picker.h"

#include <QDBusConnection>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QTimer>

namespace erabu {

Stats::Stats(Picker *picker, bool testHooks, QObject *parent) : QObject(parent), m_picker(picker), m_hooks(testHooks)
{
    connect(m_picker, &Picker::shown, this, &Stats::Shown);
}

double Stats::LastOpenMs() const
{
    return m_picker->lastOpenMs();
}

QString Stats::TestAccept(const QStringList &paths, const QString &name)
{
    if (!m_hooks) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("start with --test-hooks"));
        return {};
    }
    if (!name.isEmpty())
        m_picker->setCurrentName(name);
    return m_picker->accept(paths);
}

void Stats::TestHang()
{
    if (!m_hooks) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("start with --test-hooks"));
        return;
    }
    qWarning("hx-erabu: TestHang, the event loop stops now");
    QTimer::singleShot(0, [] {
        for (;;)
            QThread::sleep(3600);
    });
}

QString Stats::TestState() const
{
    const QJsonObject o{{QStringLiteral("active"), m_picker->active()},
                        {QStringLiteral("focused"), m_picker->windowFocused()},
                        {QStringLiteral("platform"), QGuiApplication::platformName()},
                        {QStringLiteral("mode"), m_picker->mode()},
                        {QStringLiteral("folder"), m_picker->folder()},
                        {QStringLiteral("count"), m_picker->files()->rowCount()},
                        {QStringLiteral("filters"), QJsonValue::fromVariant(m_picker->filters())},
                        {QStringLiteral("currentFilter"), m_picker->currentFilter()},
                        {QStringLiteral("name"), m_picker->currentName()},
                        {QStringLiteral("lastOpenMs"), m_picker->lastOpenMs()}};
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

} // namespace erabu
