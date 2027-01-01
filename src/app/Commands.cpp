#include "Commands.h"

#include "CommandList.h"
#include "Prefs.h"

#include <QJsonArray>
#include <QKeySequence>
#include <QQmlEngine>

namespace erabu {

namespace {
Commands *g_instance = nullptr;
constexpr int kRecentMax = 8; // RECENT_MAX, commands.rs:79-80
}

Commands::Commands(Prefs *prefs, QObject *parent)
    : QAbstractListModel(parent)
    , m_prefs(prefs)
{
    connect(m_prefs, &Prefs::changed, this, [this](const QString &key) {
        if (key != QLatin1String("shortcuts"))
            return;
        ++m_revision;
        emit keysChanged();
        if (rowCount() > 0)
            emit dataChanged(index(0), index(rowCount() - 1));
    });
}

Commands *Commands::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(g_instance, QJSEngine::CppOwnership);
    return g_instance;
}

void Commands::setInstance(Commands *c) { g_instance = c; }

QJsonObject Commands::overrides() const
{
    return QJsonObject::fromVariantMap(m_prefs->get(QStringLiteral("shortcuts")).toMap());
}

void Commands::setOverrides(const QJsonObject &o)
{
    m_prefs->set(QStringLiteral("shortcuts"), o.toVariantMap());
}

int Commands::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(CommandList::all().size());
}

QVariant Commands::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= CommandList::all().size())
        return {};
    const ArkeCommand &c = CommandList::all().at(index.row());
    switch (role) {
    case IdRole: return c.id;
    case NameRole: return c.name;
    case KeysRole: return sequences(c.id);
    case KeyTextRole: return keyText(c.id);
    case DefaultKeysRole: {
        QStringList out;
        for (const QString &k : c.keys)
            out.append(CommandList::toQt(k));
        return out;
    }
    case ChangedRole: return isChanged(c.id);
    case AvailableRole: return m_available.contains(c.id);
    case GlobalRole: return c.global;
    case ArkeLineRole: return c.arkeLine;
    }
    return {};
}

QHash<int, QByteArray> Commands::roleNames() const
{
    return {{IdRole, "id"}, {NameRole, "name"}, {KeysRole, "keys"}, {KeyTextRole, "keyText"}, {DefaultKeysRole, "defaultKeys"},
            {ChangedRole, "changed"}, {AvailableRole, "available"}, {GlobalRole, "global"}, {ArkeLineRole, "arkeLine"}};
}

void Commands::setAvailable(const QStringList &ids)
{
    if (ids == m_available)
        return;
    m_available = ids;
    emit availableChanged();
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {AvailableRole});
}

QStringList Commands::sequences(const QString &id) const
{
    QStringList out;
    for (const QString &k : CommandList::keysFor(id, overrides())) {
        const QString q = CommandList::toQt(k);
        if (!q.isEmpty())
            out.append(q);
    }
    return out;
}

QStringList Commands::bindings(const QString &id) const
{
    static const QString symbols = QStringLiteral(")!@#$%^&*("); // the shifted digits 0-9 on a US layout
    QStringList out = sequences(id);
    for (const QString &q : sequences(id)) {
        if (q.size() < 2 || !q.back().isDigit() || q.at(q.size() - 2) != u'+' || !q.contains(QLatin1String("Shift+")))
            continue;
        QString alias = q;
        alias.chop(1);
        alias.remove(QLatin1String("Shift+"));
        alias.append(symbols.at(q.back().digitValue()));
        if (!out.contains(alias))
            out.append(alias);
    }
    return out;
}

QString Commands::keyText(const QString &id) const
{
    const QStringList s = sequences(id);
    return s.isEmpty() ? QString() : s.first();
}

QString Commands::name(const QString &id) const
{
    const ArkeCommand *c = CommandList::find(id);
    return c ? c->name : QString();
}

QStringList Commands::holders(const QString &qtKey, const QString &exceptId) const
{
    QStringList out = CommandList::commandsWithKey(CommandList::fromQt(qtKey), overrides());
    out.removeAll(exceptId);
    return out;
}

void Commands::setKeys(const QString &id, const QStringList &qtKeys)
{
    QStringList keys;
    for (const QString &k : qtKeys) {
        const QString a = CommandList::fromQt(k);
        if (!a.isEmpty() && !keys.contains(a))
            keys.append(a);
    }
    setOverrides(CommandList::withKeys(id, keys, overrides()));
}

void Commands::addKey(const QString &id, const QString &qtKey)
{
    QStringList keys = sequences(id);
    if (!keys.contains(qtKey))
        keys.append(qtKey);
    setKeys(id, keys);
}

void Commands::removeKey(const QString &id, const QString &qtKey)
{
    QStringList keys = sequences(id);
    keys.removeAll(qtKey);
    setKeys(id, keys);
}

void Commands::resetKeys(const QString &id)
{
    const ArkeCommand *c = CommandList::find(id);
    if (!c)
        return;
    QStringList q;
    for (const QString &k : c->keys)
        q.append(CommandList::toQt(k));
    setKeys(id, q);
}

void Commands::resetAllKeys()
{
    setOverrides({});
}

bool Commands::isChanged(const QString &id) const
{
    return overrides().contains(id);
}

QVariantList Commands::paletteCommands() const
{
    const QStringList recent = m_prefs->get(QStringLiteral("recent_commands")).toStringList();
    QList<const ArkeCommand *> order;
    for (const QString &id : recent)
        if (const ArkeCommand *c = CommandList::find(id); c && m_available.contains(id))
            order.append(c);
    for (const ArkeCommand &c : CommandList::all())
        if (m_available.contains(c.id) && !order.contains(&c))
            order.append(&c);
    QVariantList out;
    for (const ArkeCommand *c : order)
        out.append(QVariantMap{{QStringLiteral("id"), c->id},
                               {QStringLiteral("name"), c->name},
                               {QStringLiteral("en"), c->en},
                               {QStringLiteral("key"), keyText(c->id)}});
    return out;
}

void Commands::run(const QString &id)
{
    if (!CommandList::find(id))
        return;
    // Off in Settings (#977): nothing new is kept (palette_overlay.rs:96-110, commands.rs:964-968)
    if (m_prefs->get(QStringLiteral("remember_commands")).toBool()) {
        QStringList recent = m_prefs->get(QStringLiteral("recent_commands")).toStringList();
        recent.removeAll(id);
        recent.prepend(id);
        while (recent.size() > kRecentMax)
            recent.removeLast();
        m_prefs->set(QStringLiteral("recent_commands"), recent);
    }
    emit triggered(id);
}

} // namespace erabu

namespace erabu {

QString Commands::keyOf(int key, int modifiers)
{
    switch (key) {
    case Qt::Key_Control: case Qt::Key_Shift: case Qt::Key_Alt: case Qt::Key_Meta: case Qt::Key_AltGr:
    case Qt::Key_unknown: case 0:
        return {};
    }
    const auto mods = Qt::KeyboardModifiers(modifiers) & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    // Shift+digit arrives as its symbol on some layouts; the shortcut is the key under it, as Main's bindings spell it
    return QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
}

} // namespace erabu
