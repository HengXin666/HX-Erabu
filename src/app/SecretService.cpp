// The password vault in the user's keyring through the freedesktop Secret Service (KWallet on Plasma, GNOME
// Keyring): one item, attributes application=hx-erabu kind=password-vault, in the default collection, "plain"
// session (the bus is local to the user). Unavailable (no service, locked and the prompt dismissed) → the vault
// falls back to its 0600 file.
#include "SecretService.h"

#include "ArchiveEngine.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QEventLoop>
#include <QTimer>

namespace erabu {

namespace {

struct Secret {
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};

QDBusArgument &operator<<(QDBusArgument &a, const Secret &s)
{
    a.beginStructure();
    a << s.session << s.parameters << s.value << s.contentType;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, Secret &s)
{
    a.beginStructure();
    a >> s.session >> s.parameters >> s.value >> s.contentType;
    a.endStructure();
    return a;
}

const QString kService = QStringLiteral("org.freedesktop.secrets");
const QString kServiceIface = QStringLiteral("org.freedesktop.Secret.Service");

using Attributes = QMap<QString, QString>;

} // namespace
} // namespace erabu

Q_DECLARE_METATYPE(erabu::Secret)

namespace erabu {

namespace {

class SecretServiceStore final : public archive::SecretStore {
public:
    std::optional<QByteArray> load() override
    {
        if (!open())
            return std::nullopt;
        QDBusObjectPath item = findItem();
        if (item.path().isEmpty() || item.path() == QLatin1String("/"))
            return QByteArray(); // available, nothing stored yet
        if (!unlock({item}))
            return std::nullopt;
        QDBusInterface it(kService, item.path(), QStringLiteral("org.freedesktop.Secret.Item"), bus());
        QDBusReply<Secret> r = it.call(QStringLiteral("GetSecret"), QVariant::fromValue(session_));
        if (!r.isValid())
            return std::nullopt;
        return r.value().value;
    }

    bool save(const QByteArray &blob) override
    {
        if (!open())
            return false;
        QDBusInterface svc(kService, QStringLiteral("/org/freedesktop/secrets"), kServiceIface, bus());
        QDBusReply<QDBusObjectPath> alias = svc.call(QStringLiteral("ReadAlias"), QStringLiteral("default"));
        QString collection = alias.isValid() ? alias.value().path() : QString();
        if (collection.isEmpty() || collection == QLatin1String("/"))
            collection = QStringLiteral("/org/freedesktop/secrets/aliases/default");
        if (!unlock({QDBusObjectPath(collection)}))
            return false;
        QVariantMap props;
        props.insert(QStringLiteral("org.freedesktop.Secret.Item.Label"), QStringLiteral("HX-Erabu 解压密码库"));
        props.insert(QStringLiteral("org.freedesktop.Secret.Item.Attributes"), QVariant::fromValue(attributes()));
        Secret s{session_, {}, blob, QStringLiteral("application/json")};
        QDBusInterface col(kService, collection, QStringLiteral("org.freedesktop.Secret.Collection"), bus());
        QDBusMessage m = col.call(QStringLiteral("CreateItem"), props, QVariant::fromValue(s), true);
        return m.type() == QDBusMessage::ReplyMessage;
    }

    QString name() const override { return QStringLiteral("Secret Service"); }

private:
    static QDBusConnection bus() { return QDBusConnection::sessionBus(); }
    static Attributes attributes()
    {
        return {{QStringLiteral("application"), QStringLiteral("hx-erabu")}, {QStringLiteral("kind"), QStringLiteral("password-vault")}};
    }

    bool open()
    {
        if (!session_.path().isEmpty())
            return true;
        if (!bus().isConnected() || !bus().interface())
            return false;
        // activatable services start on demand; a missing one fails fast here
        QDBusInterface svc(kService, QStringLiteral("/org/freedesktop/secrets"), kServiceIface, bus());
        svc.setTimeout(5000);
        QDBusMessage m = svc.call(QStringLiteral("OpenSession"), QStringLiteral("plain"), QVariant::fromValue(QDBusVariant(QString())));
        if (m.type() != QDBusMessage::ReplyMessage || m.arguments().size() < 2)
            return false;
        session_ = m.arguments().at(1).value<QDBusObjectPath>();
        return !session_.path().isEmpty();
    }

    QDBusObjectPath findItem()
    {
        QDBusInterface svc(kService, QStringLiteral("/org/freedesktop/secrets"), kServiceIface, bus());
        QDBusMessage m = svc.call(QStringLiteral("SearchItems"), QVariant::fromValue(attributes()));
        if (m.type() != QDBusMessage::ReplyMessage || m.arguments().size() < 2)
            return {};
        for (int i = 0; i < 2; ++i) {
            const auto paths = qdbus_cast<QList<QDBusObjectPath>>(m.arguments().at(i));
            if (!paths.isEmpty())
                return paths.constFirst();
        }
        return {};
    }

    // unlocks (with the keyring's own prompt when needed); false when refused or timed out
    bool unlock(const QList<QDBusObjectPath> &objects)
    {
        QDBusInterface svc(kService, QStringLiteral("/org/freedesktop/secrets"), kServiceIface, bus());
        QDBusMessage m = svc.call(QStringLiteral("Unlock"), QVariant::fromValue(objects));
        if (m.type() != QDBusMessage::ReplyMessage || m.arguments().size() < 2)
            return false;
        const QDBusObjectPath prompt = m.arguments().at(1).value<QDBusObjectPath>();
        if (prompt.path().isEmpty() || prompt.path() == QLatin1String("/"))
            return true;
        QEventLoop loop;
        bool ok = false;
        const bool connected = bus().connect(kService, prompt.path(), QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Completed"),
                                             &loop, SLOT(quit()));
        QDBusInterface p(kService, prompt.path(), QStringLiteral("org.freedesktop.Secret.Prompt"), bus());
        p.call(QStringLiteral("Prompt"), QString());
        if (connected) {
            QTimer::singleShot(120000, &loop, &QEventLoop::quit);
            loop.exec();
        }
        // whatever the prompt said, the item tells whether it is unlocked now
        QDBusMessage again = svc.call(QStringLiteral("Unlock"), QVariant::fromValue(objects));
        if (again.type() == QDBusMessage::ReplyMessage && again.arguments().size() >= 2) {
            const QDBusObjectPath p2 = again.arguments().at(1).value<QDBusObjectPath>();
            ok = p2.path().isEmpty() || p2.path() == QLatin1String("/");
        }
        return ok;
    }

    QDBusObjectPath session_;
};

} // namespace

void installSecretServiceVault()
{
    static const bool once = [] {
        qDBusRegisterMetaType<Secret>();
        qDBusRegisterMetaType<Attributes>();
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        if (qEnvironmentVariableIsSet("HX_ERABU_VAULT_FILE"))
            return true; // tests and users who want the plain 0600 file
        archive::PasswordVault::instance().setStore(std::make_unique<SecretServiceStore>());
        return true;
    }();
    Q_UNUSED(once);
}

} // namespace erabu
