#include "DBusPlain.h"

#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusSignature>
#include <QDBusVariant>

namespace erabu {

namespace {

QVariant readArgument(const QDBusArgument &a)
{
    switch (a.currentType()) {
    case QDBusArgument::BasicType:
    case QDBusArgument::VariantType: {
        const QVariant v = a.asVariant();
        if (v.canConvert<QDBusVariant>())
            return toPlain(v.value<QDBusVariant>().variant());
        return toPlain(v);
    }
    case QDBusArgument::ArrayType: {
        if (a.currentSignature() == QLatin1String("ay")) {
            QByteArray b;
            a >> b;
            return b;
        }
        QVariantList out;
        a.beginArray();
        while (!a.atEnd())
            out.append(readArgument(a));
        a.endArray();
        return out;
    }
    case QDBusArgument::StructureType: {
        QVariantList out;
        a.beginStructure();
        while (!a.atEnd())
            out.append(readArgument(a));
        a.endStructure();
        return out;
    }
    case QDBusArgument::MapType: {
        QVariantMap out;
        a.beginMap();
        while (!a.atEnd()) {
            a.beginMapEntry();
            const QVariant k = readArgument(a);
            out.insert(k.toString(), readArgument(a));
            a.endMapEntry();
        }
        a.endMap();
        return out;
    }
    default:
        return {};
    }
}

} // namespace

QVariant toPlain(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>() && v.metaType() == QMetaType::fromType<QDBusArgument>())
        return readArgument(v.value<QDBusArgument>());
    if (v.metaType() == QMetaType::fromType<QDBusVariant>())
        return toPlain(v.value<QDBusVariant>().variant());
    if (v.metaType() == QMetaType::fromType<QDBusObjectPath>())
        return v.value<QDBusObjectPath>().path();
    return v;
}

QVariantMap toPlain(const QVariantMap &m)
{
    QVariantMap out;
    for (auto it = m.constBegin(); it != m.constEnd(); ++it)
        out.insert(it.key(), toPlain(it.value()));
    return out;
}

DBusFilter DBusFilter::from(const FileFilter &f)
{
    DBusFilter d;
    d.name = f.name;
    for (const FilterPattern &p : f.patterns)
        d.patterns.append({static_cast<uint>(p.kind), p.value});
    return d;
}

void registerDBusTypes()
{
    qDBusRegisterMetaType<DBusPattern>();
    qDBusRegisterMetaType<QList<DBusPattern>>();
    qDBusRegisterMetaType<DBusFilter>();
    qDBusRegisterMetaType<QList<DBusFilter>>();
    qDBusRegisterMetaType<DBusChoice>();
    qDBusRegisterMetaType<QList<DBusChoice>>();
}

} // namespace erabu

QDBusArgument &operator<<(QDBusArgument &a, const erabu::DBusPattern &p)
{
    a.beginStructure();
    a << p.kind << p.value;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, erabu::DBusPattern &p)
{
    a.beginStructure();
    a >> p.kind >> p.value;
    a.endStructure();
    return a;
}

QDBusArgument &operator<<(QDBusArgument &a, const erabu::DBusFilter &f)
{
    a.beginStructure();
    a << f.name << f.patterns;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, erabu::DBusFilter &f)
{
    a.beginStructure();
    a >> f.name >> f.patterns;
    a.endStructure();
    return a;
}

QDBusArgument &operator<<(QDBusArgument &a, const erabu::DBusChoice &c)
{
    a.beginStructure();
    a << c.id << c.value;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, erabu::DBusChoice &c)
{
    a.beginStructure();
    a >> c.id >> c.value;
    a.endStructure();
    return a;
}
