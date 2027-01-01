#include "MenuRegistry.h"

#include <QFileInfo>
#include <QMimeDatabase>

#include <algorithm>

namespace erabu {

MenuTarget MenuContext::targetFor(const QList<MenuItemInfo> &items)
{
    if (items.isEmpty())
        return MenuTarget::Empty;
    if (items.size() > 1)
        return MenuTarget::Multi;
    return items.constFirst().isDir ? MenuTarget::Folder : MenuTarget::File;
}

QStringList MenuContext::paths() const
{
    QStringList out;
    out.reserve(items.size());
    for (const MenuItemInfo &i : items)
        out.append(i.path);
    return out;
}

bool MenuContext::allWritable() const
{
    if (inArchive)
        return archiveChangeable;
    return std::all_of(items.begin(), items.end(), [](const MenuItemInfo &i) {
        return QFileInfo(QFileInfo(i.path).absolutePath()).isWritable();
    });
}

QVariantMap MenuEntry::toVariant() const
{
    QVariantMap m;
    if (separator) {
        m.insert(QStringLiteral("separator"), true);
        return m;
    }
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("text"), text);
    m.insert(QStringLiteral("icon"), icon);
    if (!themeIcon.isEmpty())
        m.insert(QStringLiteral("themeIcon"), themeIcon);
    m.insert(QStringLiteral("shortcut"), shortcut);
    m.insert(QStringLiteral("enabled"), enabled);
    m.insert(QStringLiteral("danger"), danger);
    m.insert(QStringLiteral("checkable"), checkable);
    m.insert(QStringLiteral("checked"), checked);
    if (!children.isEmpty())
        m.insert(QStringLiteral("children"), toVariantList(children));
    return m;
}

QVariantList toVariantList(const QList<MenuEntry> &entries)
{
    QVariantList out;
    out.reserve(entries.size());
    for (const MenuEntry &e : entries)
        out.append(e.toVariant());
    return out;
}

void MenuRegistry::add(MenuAction action)
{
    Q_ASSERT(!action.id.contains(QLatin1Char('/')));
    auto it = std::find_if(m_actions.begin(), m_actions.end(), [&](const MenuAction &a) { return a.id == action.id; });
    if (it != m_actions.end())
        *it = std::move(action);
    else
        m_actions.append(std::move(action));
}

bool MenuRegistry::remove(const QString &id)
{
    return m_actions.removeIf([&](const MenuAction &a) { return a.id == id; }) > 0;
}

bool MenuRegistry::contains(const QString &id) const
{
    return std::any_of(m_actions.begin(), m_actions.end(), [&](const MenuAction &a) { return a.id == id; });
}

bool MenuRegistry::mimeMatches(const QString &mime, const QStringList &patterns)
{
    static const QMimeDatabase db;
    const QMimeType type = db.mimeTypeForName(mime);
    for (const QString &p : patterns) {
        if (p.endsWith(QLatin1String("/*"))) {
            if (mime.startsWith(p.chopped(1)))
                return true;
        } else if (p == mime || (type.isValid() && type.inherits(p))) {
            return true;
        }
    }
    return false;
}

bool MenuRegistry::applies(const MenuAction &a, const MenuContext &c) const
{
    if (!(a.targets & quint8(c.target)))
        return false;
    const quint8 here = !c.inArchive ? MenuWhere::OnDisk
                        : c.archiveChangeable ? quint8(MenuWhere::InArchive | MenuWhere::InZip)
                                              : MenuWhere::InArchive;
    if (!(a.where & here))
        return false;
    if (!a.mimeTypes.isEmpty()) {
        if (c.items.isEmpty())
            return false;
        for (const MenuItemInfo &i : c.items) {
            if (!mimeMatches(i.mime, a.mimeTypes))
                return false;
        }
    }
    return !a.visible || a.visible(c);
}

QList<MenuEntry> MenuRegistry::build(const MenuContext &context) const
{
    QList<const MenuAction *> shown;
    for (const MenuAction &a : m_actions) {
        if (applies(a, context))
            shown.append(&a);
    }
    std::stable_sort(shown.begin(), shown.end(), [](const MenuAction *x, const MenuAction *y) {
        return x->group != y->group ? x->group < y->group : x->order < y->order;
    });

    QList<MenuEntry> out;
    bool first = true;
    MenuGroup group{};
    for (const MenuAction *a : std::as_const(shown)) {
        MenuEntry e;
        e.id = a->id;
        e.text = a->label ? a->label(context) : a->text;
        e.icon = a->icon;
        e.shortcut = a->shortcut;
        e.danger = a->danger;
        e.enabled = !a->enabled || a->enabled(context);
        if (a->checked) {
            e.checkable = true;
            e.checked = a->checked(context);
        }
        if (a->children) {
            e.children = a->children(context);
            if (e.children.isEmpty())
                continue;
            for (MenuEntry &child : e.children) {
                if (!child.separator)
                    child.id = a->id + QLatin1Char('/') + child.id;
            }
        }
        if (!first && a->group != group) {
            MenuEntry sep;
            sep.separator = true;
            out.append(sep);
        }
        first = false;
        group = a->group;
        out.append(std::move(e));
    }
    return out;
}

bool MenuRegistry::trigger(const QString &id, const MenuContext &context) const
{
    const qsizetype slash = id.indexOf(QLatin1Char('/'));
    const QString head = slash < 0 ? id : id.left(slash);
    const QString child = slash < 0 ? QString() : id.mid(slash + 1);
    for (const MenuAction &a : m_actions) {
        if (a.id != head)
            continue;
        if (!a.run || !applies(a, context) || (a.enabled && !a.enabled(context)) || child.isEmpty() != !a.children)
            return false;
        // a submenu entry runs only when this click lists it (a command for files is no use on a folder)
        if (a.children) {
            const QList<MenuEntry> listed = a.children(context);
            const bool found = std::any_of(listed.cbegin(), listed.cend(), [&](const MenuEntry &e) {
                return !e.separator && (e.id == child || child.startsWith(e.id + QLatin1Char('/')));
            });
            if (!found)
                return false;
        }
        a.run(context, child);
        return true;
    }
    return false;
}

} // namespace erabu
