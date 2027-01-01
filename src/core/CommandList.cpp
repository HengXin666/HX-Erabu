#include "CommandList.h"

#include <QJsonArray>

namespace erabu::CommandList {

namespace {

// gpui's key names (Keystroke::parse) and Qt's, where they differ
const QList<QPair<QString, QString>> &names()
{
    static const QList<QPair<QString, QString>> n{
        {QStringLiteral("ctrl"), QStringLiteral("Ctrl")},         {QStringLiteral("shift"), QStringLiteral("Shift")},
        {QStringLiteral("alt"), QStringLiteral("Alt")},           {QStringLiteral("cmd"), QStringLiteral("Meta")},
        {QStringLiteral("super"), QStringLiteral("Meta")},        {QStringLiteral("pagedown"), QStringLiteral("PgDown")},
        {QStringLiteral("pageup"), QStringLiteral("PgUp")},       {QStringLiteral("delete"), QStringLiteral("Del")},
        {QStringLiteral("insert"), QStringLiteral("Ins")},        {QStringLiteral("enter"), QStringLiteral("Return")},
        {QStringLiteral("escape"), QStringLiteral("Esc")},        {QStringLiteral("backspace"), QStringLiteral("Backspace")},
        {QStringLiteral("space"), QStringLiteral("Space")},       {QStringLiteral("tab"), QStringLiteral("Tab")},
        {QStringLiteral("up"), QStringLiteral("Up")},             {QStringLiteral("down"), QStringLiteral("Down")},
        {QStringLiteral("left"), QStringLiteral("Left")},         {QStringLiteral("right"), QStringLiteral("Right")},
        {QStringLiteral("home"), QStringLiteral("Home")},         {QStringLiteral("end"), QStringLiteral("End")},
        {QStringLiteral("back"), QStringLiteral("Back")},         {QStringLiteral("forward"), QStringLiteral("Forward")},
    };
    return n;
}

} // namespace

const ArkeCommand *find(const QString &id)
{
    for (const ArkeCommand &c : all())
        if (c.id == id)
            return &c;
    return nullptr;
}

QStringList keysFor(const QString &id, const QJsonObject &overrides)
{
    if (overrides.contains(id)) {
        QStringList keys;
        for (const QJsonValue &v : overrides.value(id).toArray())
            keys.append(v.toString());
        return keys;
    }
    const ArkeCommand *c = find(id);
    return c ? c->keys : QStringList();
}

QString toQt(const QString &arkeKey)
{
    if (arkeKey.isEmpty())
        return {};
    // the last part may itself be "-" or "+" ("ctrl-+"): split on the dashes before it
    QStringList parts;
    QString rest = arkeKey;
    while (true) {
        const int dash = rest.indexOf(u'-', 1);
        if (dash < 0) {
            parts.append(rest);
            break;
        }
        parts.append(rest.left(dash));
        rest = rest.mid(dash + 1);
    }
    QStringList out;
    for (const QString &p : parts) {
        QString q;
        for (const auto &[a, b] : names())
            if (p == a)
                q = b;
        if (q.isEmpty())
            q = p.size() == 1 ? p.toUpper() : (p.startsWith(u'f') && p.size() <= 3 ? p.toUpper() : p.left(1).toUpper() + p.mid(1));
        out.append(q);
    }
    return out.join(u'+');
}

QString fromQt(const QString &qtKey)
{
    if (qtKey.isEmpty())
        return {};
    QStringList parts;
    QString rest = qtKey;
    while (true) {
        const int plus = rest.indexOf(u'+', 1);
        if (plus < 0) {
            parts.append(rest);
            break;
        }
        parts.append(rest.left(plus));
        rest = rest.mid(plus + 1);
    }
    QStringList out;
    for (const QString &p : parts) {
        QString a;
        for (const auto &[arke, qt] : names())
            if (p.compare(qt, Qt::CaseInsensitive) == 0) {
                a = arke;
                break;
            }
        out.append(a.isEmpty() ? p.toLower() : a);
    }
    return out.join(u'-');
}

QStringList commandsWithKey(const QString &arkeKey, const QJsonObject &overrides)
{
    QStringList out;
    for (const ArkeCommand &c : all())
        if (keysFor(c.id, overrides).contains(arkeKey))
            out.append(c.id);
    return out;
}

QJsonObject withKeys(const QString &id, const QStringList &keys, const QJsonObject &overrides)
{
    QJsonObject out = overrides;
    for (const ArkeCommand &c : all()) {
        if (c.id == id)
            continue;
        QStringList theirs = keysFor(c.id, out);
        bool taken = false;
        for (const QString &k : keys)
            taken |= theirs.removeAll(k) > 0;
        if (taken)
            out.insert(c.id, QJsonArray::fromStringList(theirs));
    }
    const ArkeCommand *c = find(id);
    if (c && keys == c->keys)
        out.remove(id);
    else
        out.insert(id, QJsonArray::fromStringList(keys));
    // a command whose keys are back to its defaults is not an override
    for (const QString &k : out.keys()) {
        const ArkeCommand *d = find(k);
        if (d && keysFor(k, out) == d->keys)
            out.remove(k);
    }
    return out;
}

} // namespace erabu::CommandList
