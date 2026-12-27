// D-Bus boundary: received a{sv} values become plain QVariants (struct -> QVariantList, ay -> QByteArray),
// and the portal's typed answers (filters, choices) are marshalled with their exact signatures
#pragma once

#include "FileFilter.h"

#include <QDBusArgument>
#include <QVariant>

namespace erabu {

QVariant toPlain(const QVariant &v);
QVariantMap toPlain(const QVariantMap &m);

struct DBusPattern
{
    uint kind = 0;
    QString value;
};
struct DBusFilter
{
    QString name;
    QList<DBusPattern> patterns;
    static DBusFilter from(const FileFilter &f);
};
struct DBusChoice
{
    QString id;
    QString value;
};

void registerDBusTypes();

} // namespace erabu

Q_DECLARE_METATYPE(erabu::DBusPattern)
Q_DECLARE_METATYPE(erabu::DBusFilter)
Q_DECLARE_METATYPE(erabu::DBusChoice)

QDBusArgument &operator<<(QDBusArgument &a, const erabu::DBusPattern &p);
const QDBusArgument &operator>>(const QDBusArgument &a, erabu::DBusPattern &p);
QDBusArgument &operator<<(QDBusArgument &a, const erabu::DBusFilter &f);
const QDBusArgument &operator>>(const QDBusArgument &a, erabu::DBusFilter &f);
QDBusArgument &operator<<(QDBusArgument &a, const erabu::DBusChoice &c);
const QDBusArgument &operator>>(const QDBusArgument &a, erabu::DBusChoice &c);
