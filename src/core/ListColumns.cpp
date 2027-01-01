#include "ListColumns.h"

#include <QCoreApplication>
#include <QJsonArray>

namespace erabu {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("ListColumns", s);
}

} // namespace

const QList<ListColumns::Def> &ListColumns::defs()
{
    // prefs.rs:143-287 COLUMNS, in Col's order, with the widths of crates/ui/src/theme.rs:629-644 (col_modified 140,
    // col_type 130, col_size 84, col_extension 72, col_permissions 90 on Unix, col_link_target 240, col_packed 112,
    // col_ratio 64; Name between col_name 240 and col_name_max 480 until sized). Dimensions, Length and Bitrate are
    // read from the files in the background (explorer/reads.rs), which Erabu does not do yet: not offered
    static const QList<Def> all = {
        {"name", "名称", 240, false, "name", "name", false, true},
        {"modified", "修改日期", 140, false, "modified", "modifiedText", true, true},
        {"created", "创建日期", 140, false, "created", "createdText", true, false},
        {"type", "类型", 130, false, "type", "typeText", true, true},
        {"size", "大小", 84, true, "size", "sizeText", true, true},
        {"extension", "扩展名", 72, false, "extension", "extensionText", true, false},
        // on Unix the Attributes column shows the permissions (prefs.rs:204-218)
        {"attributes", "权限", 90, false, "attributes", "permissionsText", true, false},
        // its values are read in the background, so nothing to sort by (prefs.rs:220-229)
        {"link_target", "链接目标", 240, false, "", "linkTarget", true, false},
        {"packed", "压缩后大小", 112, true, "", "packedText", false, false},
        {"ratio", "比率", 64, true, "", "ratioText", false, false},
        // while the two sides' folders are compared (explorer/compare.rs): each row's mark, after the others
        {"mark", "比较", 72, false, "", "markText", false, false},
    };
    return all;
}

const ListColumns::Def *ListColumns::def(const QString &key)
{
    for (const Def &d : defs())
        if (key == QLatin1String(d.key))
            return &d;
    return nullptr;
}

QStringList ListColumns::defaultOrder()
{
    QStringList out;
    for (const Def &d : defs())
        if (d.switchable && qstrcmp(d.key, "size") != 0)
            out << QLatin1String(d.key);
    out << QStringLiteral("size"); // "Size comes last, where it has always been" (prefs.rs:350-353)
    return out;
}

int ListColumns::clampWidth(const QString &key, int width)
{
    if (key == QLatin1String("name"))
        return qBound(160, width, 1600);
    return qBound(56, width, 480);
}

ListColumns::ListColumns(QObject *parent) : QObject(parent)
{
    fromJson({});
}

void ListColumns::setComparing(bool on)
{
    if (on == m_comparing)
        return;
    m_comparing = on;
    emit changed();
}

void ListColumns::setArchive(bool on)
{
    if (on == m_archive)
        return;
    m_archive = on;
    emit changed();
}

bool ListColumns::isShown(const QString &key) const
{
    const Def *d = def(key);
    if (!d)
        return false;
    if (!d->switchable)
        return key == QLatin1String("name") || (key == QLatin1String("mark") ? m_comparing : m_archive);
    return m_shown.contains(key);
}

int ListColumns::width(const QString &key) const
{
    const int w = m_widths.value(key);
    if (w > 0)
        return w;
    if (key == QLatin1String("name"))
        return 0;
    const Def *d = def(key);
    return d ? d->width : 100;
}

QVariantList ListColumns::columns() const
{
    QVariantList out;
    QStringList keys;
    for (const QString &k : m_order)
        if (m_shown.contains(k))
            keys << k;
    if (m_archive)
        keys << QStringLiteral("packed") << QStringLiteral("ratio");
    if (m_comparing)
        keys << QStringLiteral("mark");
    for (const QString &k : std::as_const(keys)) {
        const Def *d = def(k);
        out << QVariantMap{{QStringLiteral("key"), k},
                           {QStringLiteral("title"), tr(d->title)},
                           {QStringLiteral("width"), width(k)},
                           {QStringLiteral("right"), d->right},
                           {QStringLiteral("sortKey"), QLatin1String(d->sortKey)},
                           {QStringLiteral("role"), QLatin1String(d->role)},
                           {QStringLiteral("subtleRole"), k == QLatin1String("size") ? QStringLiteral("sizeSubtle") : QString()},
                           {QStringLiteral("mono"), k == QLatin1String("attributes")},
                           {QStringLiteral("movable"), d->switchable}};
    }
    return out;
}

QVariantList ListColumns::switchable() const
{
    // build.rs:1207-1212: every switchable column in Col's order, checked when shown
    QVariantList out;
    for (const Def &d : defs())
        if (d.switchable)
            out << QVariantMap{{QStringLiteral("key"), QLatin1String(d.key)},
                               {QStringLiteral("title"), tr(d.title)},
                               {QStringLiteral("shown"), m_shown.contains(QLatin1String(d.key))}};
    return out;
}

void ListColumns::toggle(const QString &key)
{
    const Def *d = def(key);
    if (!d || !d->switchable)
        return;
    if (!m_shown.removeOne(key))
        m_shown << key;
    emit changed();
    emit edited();
}

void ListColumns::resetOrder()
{
    if (m_order == defaultOrder())
        return;
    m_order = defaultOrder();
    emit changed();
    emit edited();
}

int ListColumns::dropSide(const QString &moved, const QString &target) const
{
    if (moved == target)
        return 0;
    if (target == QLatin1String("name"))
        return 1;
    const qsizetype a = m_order.indexOf(moved), b = m_order.indexOf(target);
    if (a < 0 || b < 0)
        return 0; // not beside a column that isn't in the order: a zip's own stay last
    return a < b ? 1 : -1;
}

void ListColumns::move(const QString &moved, const QString &target)
{
    const qsizetype from = m_order.indexOf(moved);
    if (from < 0 || moved == target)
        return;
    qsizetype to = 0;
    if (target != QLatin1String("name")) {
        to = m_order.indexOf(target);
        if (to < 0)
            return;
    }
    QStringList list = m_order;
    list.removeAt(from);
    list.insert(qMin(to, list.size()), moved);
    if (list == m_order)
        return;
    m_order = list;
    emit changed();
    emit edited();
}

void ListColumns::setWidth(const QString &key, int w)
{
    if (!def(key))
        return;
    const int value = w < 0 ? 0 : clampWidth(key, w);
    if (m_widths.value(key) == value)
        return;
    if (value == 0)
        m_widths.remove(key);
    else
        m_widths.insert(key, value);
    emit changed();
    emit edited();
}

void ListColumns::setWidths(const QVariantMap &widths)
{
    bool any = false;
    for (auto it = widths.cbegin(); it != widths.cend(); ++it) {
        if (!def(it.key()))
            continue;
        const int w = it.value().toInt();
        const int value = w < 0 ? 0 : clampWidth(it.key(), w);
        if (m_widths.value(it.key()) == value)
            continue;
        any = true;
        if (value == 0)
            m_widths.remove(it.key());
        else
            m_widths.insert(it.key(), value);
    }
    if (!any)
        return;
    emit changed();
    emit edited();
}

QJsonObject ListColumns::toJson() const
{
    QJsonObject widths;
    for (auto it = m_widths.cbegin(); it != m_widths.cend(); ++it)
        widths.insert(it.key(), it.value());
    return {{QStringLiteral("shown"), QJsonArray::fromStringList(m_shown)},
            {QStringLiteral("order"), QJsonArray::fromStringList(m_order)},
            {QStringLiteral("widths"), widths}};
}

void ListColumns::fromJson(const QJsonObject &o)
{
    const auto keys = [](const QJsonValue &v) {
        QStringList out;
        for (const QJsonValue &k : v.toArray()) {
            const Def *d = def(k.toString());
            if (d && d->switchable && !out.contains(k.toString()))
                out << k.toString();
        }
        return out;
    };
    QStringList shown;
    if (o.contains(QStringLiteral("shown"))) {
        shown = keys(o.value(QStringLiteral("shown")));
    } else {
        for (const Def &d : defs())
            if (d.switchable && d.shownByDefault)
                shown << QLatin1String(d.key);
    }
    // FolderColumns::from_keys: no order, the default one; columns missing from an older order keep their place
    QStringList order = keys(o.value(QStringLiteral("order")));
    if (order.isEmpty())
        order = defaultOrder();
    const QStringList def0 = defaultOrder();
    for (const QString &k : def0)
        if (!order.contains(k))
            order.insert(qMin(def0.indexOf(k), order.size()), k);
    QHash<QString, int> widths;
    const QJsonObject w = o.value(QStringLiteral("widths")).toObject();
    for (auto it = w.begin(); it != w.end(); ++it)
        if (def(it.key()) && it.value().toInt() > 0)
            widths.insert(it.key(), clampWidth(it.key(), it.value().toInt()));
    if (shown == m_shown && order == m_order && widths == m_widths)
        return;
    m_shown = shown;
    m_order = order;
    m_widths = widths;
    emit changed();
}

} // namespace erabu
