#include "Favorites.h"

#include <QCoreApplication>
#include <QJsonArray>

#include <algorithm>

namespace erabu {

void Favorites::setFavorites(const QStringList &all, const QStringList &defaults)
{
    m_all = all;
    m_defaults = defaults;
    // what left the favorites leaves the tiles and the groups with it
    m_tiles.removeIf([&](const QString &p) { return !m_all.contains(p); });
    for (Group &g : m_groups)
        g.items.removeIf([&](const QString &p) { return !m_all.contains(p); });
}

QStringList Favorites::tiles() const
{
    if (m_asList)
        return {};
    QStringList out;
    if (m_explicit) {
        for (const QString &p : m_tiles)
            if (m_all.contains(p) && groupOf(p).isEmpty())
                out.append(p);
    } else {
        for (const QString &p : m_defaults)
            if (m_all.contains(p) && groupOf(p).isEmpty() && out.size() < max)
                out.append(p);
    }
    return out.mid(0, max);
}

QStringList Favorites::list() const
{
    const QStringList t = tiles();
    QStringList out;
    for (const QString &p : m_all)
        if (!t.contains(p) && groupOf(p).isEmpty())
            out.append(p);
    return out;
}

QList<Favorites::Group> Favorites::groups() const
{
    QList<Group> out;
    for (const Group &g : m_groups) {
        Group shown = g;
        shown.items.clear();
        for (const QString &p : m_all)
            if (g.items.contains(p))
                shown.items.append(p);
        out.append(shown);
    }
    return out;
}

QString Favorites::groupOf(const QString &path) const
{
    for (const Group &g : m_groups)
        if (g.items.contains(path))
            return g.name;
    return {};
}

bool Favorites::hasRowForTiles() const
{
    return !list().isEmpty();
}

void Favorites::materialize()
{
    if (m_explicit)
        return;
    m_tiles = tiles();
    m_explicit = true;
}

Favorites::Placed Favorites::pin(const QString &path)
{
    if (m_all.contains(path))
        return Already;
    m_all.append(path);
    if (m_asList)
        return AsList;
    materialize();
    if (m_tiles.size() < max) {
        m_tiles.append(path);
        return Tiles;
    }
    return List;
}

void Favorites::remove(const QString &path)
{
    materialize();
    m_tiles.removeAll(path);
    m_all.removeAll(path);
    for (Group &g : m_groups)
        g.items.removeAll(path);
}

void Favorites::moveToList(const QString &path)
{
    materialize();
    m_tiles.removeAll(path);
}

bool Favorites::moveToTiles(const QString &path)
{
    if (m_asList)
        return false;
    materialize();
    if (m_tiles.contains(path) || m_tiles.size() >= max)
        return false;
    for (Group &g : m_groups)
        g.items.removeAll(path);
    m_tiles.append(path);
    return true;
}

void Favorites::moveTile(const QString &path, int to)
{
    materialize();
    const qsizetype from = m_tiles.indexOf(path);
    if (from < 0)
        return;
    m_tiles.removeAt(from);
    m_tiles.insert(std::clamp<qsizetype>(to, 0, m_tiles.size()), path);
}

void Favorites::setAsList(bool on)
{
    if (on == m_asList)
        return;
    if (on) {
        m_tiles = tiles();
        m_explicit = true;
        m_asList = true;
        return;
    }
    // the first of the list go back to the tiles, as many as they hold (favorites.rs:360)
    m_asList = false;
    m_explicit = true;
    m_tiles.clear();
    for (const QString &p : m_all)
        if (groupOf(p).isEmpty() && m_tiles.size() < max)
            m_tiles.append(p);
}

QString Favorites::newGroup(const QString &path)
{
    const QString base = QCoreApplication::translate("erabu::Places", "新分组");
    QString name = base;
    for (int n = 2;; ++n) {
        const bool taken = std::any_of(m_groups.cbegin(), m_groups.cend(),
                                       [&](const Group &g) { return g.name.compare(name, Qt::CaseInsensitive) == 0; });
        if (!taken)
            break;
        name = base + QLatin1Char(' ') + QString::number(n);
    }
    Group g;
    g.name = name;
    m_groups.append(g);
    moveToGroup(path, name);
    return name;
}

void Favorites::moveToGroup(const QString &path, const QString &group)
{
    materialize();
    m_tiles.removeAll(path);
    for (Group &g : m_groups)
        g.items.removeAll(path);
    for (Group &g : m_groups)
        if (g.name == group)
            g.items.append(path);
}

bool Favorites::renameGroup(const QString &name, const QString &to)
{
    const QString clean = to.trimmed();
    if (clean.isEmpty())
        return false; // typing nothing keeps the name (favorites.rs:701)
    for (const Group &g : std::as_const(m_groups))
        if (g.name != name && g.name.compare(clean, Qt::CaseInsensitive) == 0)
            return false;
    for (Group &g : m_groups)
        if (g.name == name) {
            g.name = clean;
            return true;
        }
    return false;
}

void Favorites::deleteGroup(const QString &name)
{
    m_groups.removeIf([&](const Group &g) { return g.name == name; });
}

void Favorites::toggleGroup(const QString &name)
{
    for (Group &g : m_groups)
        if (g.name == name)
            g.folded = !g.folded;
}

void Favorites::moveGroup(const QString &name, int to)
{
    for (qsizetype i = 0; i < m_groups.size(); ++i)
        if (m_groups[i].name == name) {
            const Group g = m_groups.takeAt(i);
            m_groups.insert(std::clamp<qsizetype>(to, 0, m_groups.size()), g);
            return;
        }
}

QJsonObject Favorites::toJson() const
{
    QJsonObject o;
    if (m_explicit)
        o.insert(QStringLiteral("tiles"), QJsonArray::fromStringList(m_tiles));
    if (m_asList)
        o.insert(QStringLiteral("asList"), true);
    QJsonArray groups;
    for (const Group &g : m_groups)
        groups.append(QJsonObject{{QStringLiteral("name"), g.name},
                                  {QStringLiteral("items"), QJsonArray::fromStringList(g.items)},
                                  {QStringLiteral("folded"), g.folded}});
    if (!groups.isEmpty())
        o.insert(QStringLiteral("groups"), groups);
    return o;
}

void Favorites::fromJson(const QJsonObject &o)
{
    m_explicit = o.contains(QStringLiteral("tiles"));
    m_tiles.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("tiles")).toArray())
        m_tiles.append(v.toString());
    m_asList = o.value(QStringLiteral("asList")).toBool();
    m_groups.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("groups")).toArray()) {
        const QJsonObject g = v.toObject();
        Group group;
        group.name = g.value(QStringLiteral("name")).toString();
        group.folded = g.value(QStringLiteral("folded")).toBool();
        for (const QJsonValue &p : g.value(QStringLiteral("items")).toArray())
            group.items.append(p.toString());
        if (!group.name.isEmpty())
            m_groups.append(group);
    }
}

} // namespace erabu
