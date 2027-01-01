#include "MenuLayout.h"

#include "MenuEntries.h"

#include <algorithm>

namespace erabu::menulayout {

namespace {

const QString kLine = QStringLiteral("-");
const QString kIcon = QStringLiteral("icon:");
const QString kPin = QStringLiteral("pin:");
const QString kSubmenu = QStringLiteral("group:");
const QString kSubmenuEnd = QStringLiteral("/group");
const QString kOwn = QStringLiteral("cmd:"); // custom_commands.rs is_key

bool isSubmenuKey(const QString &key)
{
    return key.startsWith(kSubmenu);
}

bool isOwnKey(const QString &key)
{
    return key.startsWith(kOwn) && key.size() > kOwn.size();
}

int placeOf(const QList<Token> &layout, const QString &key)
{
    for (int i = 0; i < layout.size(); ++i) {
        if (layout.at(i).entryKey() == key)
            return i;
    }
    return -1;
}

// the place of the submenu the token at `at` is in; -1 for the menu itself (menu_layout.rs:494-502)
int submenuOf(const QList<Token> &layout, int at)
{
    if (at < layout.size() && layout.at(at).kind == Token::Submenu)
        return -1;
    for (int i = std::min<int>(at, layout.size()) - 1; i >= 0; --i) {
        const Token::Kind k = layout.at(i).kind;
        if (k == Token::Submenu)
            return i;
        if (k == Token::End)
            return -1;
    }
    return -1;
}

// the tokens the row at `at` stands for: a submenu's with all in it, else the one (menu_layout.rs:506-515)
std::pair<int, int> span(const QList<Token> &layout, int at)
{
    if (at < layout.size() && layout.at(at).kind == Token::Submenu) {
        for (int i = at; i < layout.size(); ++i) {
            if (layout.at(i).kind == Token::End)
                return {at, i + 1};
        }
        return {at, int(layout.size())};
    }
    return {at, at + 1};
}

QList<Token> defaultTokens()
{
    QList<Token> out;
    for (const QString &t : defaultLayout()) {
        if (auto tok = Token::parse(t))
            out.append(*tok);
    }
    return out;
}

void addAboveMore(QList<Token> &layout, const QStringList &own, const QStringList &pinned)
{
    QList<Token> missing;
    for (const QString &key : own) {
        if (placeOf(layout, key) < 0)
            missing.append({Token::Entry, key, {}});
    }
    for (const QString &pin : pinned) {
        const bool there = std::any_of(layout.begin(), layout.end(), [&](const Token &t) {
            return (t.kind == Token::Pin && t.key == pin) || (t.kind == Token::Icon && t.key == kPin + pin);
        });
        if (!there)
            missing.append({Token::Pin, pin, {}});
    }
    int more = placeOf(layout, QStringLiteral("more_options"));
    if (more < 0)
        more = int(layout.size());
    for (qsizetype i = 0; i < missing.size(); ++i)
        layout.insert(more + i, missing.at(i));
}

QList<Token> moved(const QList<Token> &layout, int from, int to)
{
    QList<Token> out = layout;
    if (from < 0 || from >= layout.size())
        return out;
    const Token token = layout.at(from);
    const auto [rs, re] = span(layout, from);
    to = std::min<int>(to, layout.size());
    const bool inside = (to < layout.size() && layout.at(to).kind == Token::End) || submenuOf(layout, to) >= 0;
    if ((to >= rs && to <= re) || (inside && !token.goesInside()))
        return out;
    const QList<Token> row = out.mid(rs, re - rs);
    out.remove(rs, re - rs);
    if (to > from)
        to -= int(row.size());
    for (qsizetype i = 0; i < row.size(); ++i)
        out.insert(to + i, row.at(i));
    return out;
}

} // namespace

const QStringList &defaultLayout()
{
    static const QStringList d = {
        QStringLiteral("icon:cut"), QStringLiteral("icon:copy"), QStringLiteral("icon:rename"), QStringLiteral("icon:delete"),
        QStringLiteral("open"), QStringLiteral("open_as_folder"), QStringLiteral("new_tab"), kLine,
        QStringLiteral("new_folder"), QStringLiteral("new"), QStringLiteral("paste"), QStringLiteral("paste_shortcut"),
        QStringLiteral("undo"), QStringLiteral("search_folder"), kLine,
        QStringLiteral("view"), kLine,
        QStringLiteral("pin"), QStringLiteral("move_place"), QStringLiteral("move_group"), QStringLiteral("rename_place"),
        QStringLiteral("hide_place"), QStringLiteral("disconnect"), QStringLiteral("eject"), QStringLiteral("format"),
        QStringLiteral("cleanup"), QStringLiteral("search_network"), QStringLiteral("forget"), QStringLiteral("secure"),
        QStringLiteral("terminal"), kLine,
        QStringLiteral("extract"), kLine,
        QStringLiteral("set_background"), kLine,
        QStringLiteral("import_settings"), kLine,
        QStringLiteral("archive"), QStringLiteral("move_new_folder"), kLine,
        QStringLiteral("panes"), kLine,
        QStringLiteral("new_window"), QStringLiteral("open_split"), QStringLiteral("paste_into"), QStringLiteral("target"),
        QStringLiteral("open_with"), QStringLiteral("tags"), QStringLiteral("shelf"), QStringLiteral("cloud"),
        QStringLiteral("copy_path"), QStringLiteral("relative_path"), QStringLiteral("reveal"), QStringLiteral("properties"), kLine,
        QStringLiteral("more_options"), kLine,
        QStringLiteral("remove_recent"),
    };
    return d;
}

const QStringList &buttons()
{
    static const QStringList b = {QStringLiteral("cut"), QStringLiteral("copy"), QStringLiteral("rename"), QStringLiteral("delete")};
    return b;
}

bool canBeButton(const QString &key)
{
    if (isSubmenuKey(key))
        return false;
    const EntryDef *d = entryDef(key);
    return !(d && d->rowOnly);
}

std::optional<Token> Token::parse(const QString &text)
{
    if (text == kLine)
        return Token{Line, {}, {}};
    if (text == kSubmenuEnd)
        return Token{End, {}, {}};
    if (text.startsWith(kSubmenu)) {
        const QString rest = text.mid(kSubmenu.size());
        const qsizetype colon = rest.indexOf(QLatin1Char(':'));
        if (colon < 0)
            return std::nullopt;
        bool ok = false;
        const uint id = rest.left(colon).toUInt(&ok);
        const QString name = rest.mid(colon + 1).trimmed();
        if (!ok || name.isEmpty())
            return std::nullopt;
        return Token{Submenu, kSubmenu + QString::number(id), name};
    }
    if (text.startsWith(kIcon)) {
        const auto inner = parse(text.mid(kIcon.size()));
        if (!inner)
            return std::nullopt;
        if (inner->kind == Entry && canBeButton(inner->key))
            return Token{Icon, inner->key, {}};
        if (inner->kind == Pin)
            return Token{Icon, kPin + inner->key, {}};
        if (inner->kind == Icon)
            return inner;
        return std::nullopt;
    }
    if (text.startsWith(kPin))
        return text.size() > kPin.size() ? std::optional<Token>(Token{Pin, text.mid(kPin.size()), {}}) : std::nullopt;
    if (isOwnKey(text))
        return Token{Entry, text, {}};
    if (entryDef(text))
        return Token{Entry, text, {}};
    return std::nullopt;
}

QString Token::text() const
{
    switch (kind) {
    case Entry: return key;
    case Icon: return kIcon + key;
    case Line: return kLine;
    case Pin: return kPin + key;
    case Submenu: return key + QLatin1Char(':') + name;
    case End: return kSubmenuEnd;
    }
    return {};
}

QString Token::entryKey() const
{
    if (kind == Icon && key.startsWith(kPin))
        return {};
    if (kind == Entry || kind == Icon || kind == Submenu)
        return key;
    return {};
}

bool Token::goesInside() const
{
    switch (kind) {
    case Entry: return !isCoreEntry(key) && key != QLatin1String("more_options");
    case Pin:
    case Line: return true;
    default: return false;
    }
}

QList<Token> resolve(const QStringList &stored, const QStringList &own, const QStringList &pinned)
{
    QList<Token> given;
    if (stored.isEmpty()) {
        given = defaultTokens();
    } else {
        for (const QString &t : stored) {
            if (auto tok = Token::parse(t))
                given.append(*tok);
        }
    }
    QList<Token> layout;
    bool open = false;
    for (const Token &token : std::as_const(given)) {
        bool taken = false;
        const QString pin = token.kind == Token::Pin ? token.key
                            : (token.kind == Token::Icon && token.key.startsWith(kPin)) ? token.key.mid(kPin.size())
                                                                                          : QString();
        if (!pin.isEmpty()) {
            taken = !pinned.contains(pin) || std::any_of(layout.begin(), layout.end(), [&](const Token &t) {
                        return (t.kind == Token::Pin && t.key == pin) || (t.kind == Token::Icon && t.key == kPin + pin);
                    });
        } else if (const QString key = token.entryKey(); !key.isEmpty()) {
            taken = (isOwnKey(key) && !own.contains(key)) || placeOf(layout, key) >= 0;
        } else {
            taken = token.kind == Token::End && !open;
        }
        if (taken)
            continue;
        if (open && token.kind != Token::End && !token.goesInside()) {
            layout.append({Token::End, {}, {}});
            open = false;
        }
        if (token.kind == Token::Submenu)
            open = true;
        else if (token.kind == Token::End)
            open = false;
        layout.append(token);
    }
    if (open)
        layout.append({Token::End, {}, {}});
    // each entry it doesn't mention: right after the one before it in the default (a row not by a button)
    QString before, rowBefore;
    for (const Token &token : defaultTokens()) {
        const QString key = token.entryKey();
        if (key.isEmpty())
            continue;
        int at = placeOf(layout, key);
        if (at < 0) {
            const bool button = token.kind == Token::Icon;
            const int aboveNew = key == QLatin1String("new_folder") ? placeOf(layout, QStringLiteral("new")) : -1;
            const QString above = button ? before : rowBefore;
            if (aboveNew >= 0) {
                at = aboveNew;
            } else {
                const int b = above.isEmpty() ? -1 : placeOf(layout, above);
                if (b < 0) {
                    at = 0;
                    while (!button && at < layout.size() && layout.at(at).kind == Token::Icon)
                        ++at;
                } else {
                    const int sub = submenuOf(layout, b);
                    at = span(layout, sub >= 0 ? sub : b).second;
                }
            }
            layout.insert(at, token);
        }
        before = key;
        if (layout.at(at).kind != Token::Icon)
            rowBefore = key;
    }
    addAboveMore(layout, own, pinned);
    return layout;
}

Plan Plan::of(const QList<Token> &layout)
{
    Plan p;
    int group = 0, groupInside = 0, inside = -1;
    for (int at = 0; at < layout.size(); ++at) {
        const Token &t = layout.at(at);
        const Place place{at, inside >= 0 ? groupInside : group, inside};
        switch (t.kind) {
        case Token::Line:
            if (inside >= 0)
                ++groupInside;
            else
                ++group;
            break;
        case Token::Entry:
            p.rows.append({t.key, place});
            break;
        case Token::Icon:
            p.icons.append(t.key);
            break;
        case Token::Pin:
            break; // another program's command: no such rows here
        case Token::Submenu:
            p.rows.append({t.key, place});
            inside = int(p.submenus.size());
            groupInside = 0;
            p.submenus.append({t.key, t.name, place});
            break;
        case Token::End:
            inside = -1;
            break;
        }
    }
    return p;
}

std::optional<Place> Plan::place(const QString &key) const
{
    for (const auto &r : rows) {
        if (r.first == key)
            return r.second;
    }
    return std::nullopt;
}

int Plan::iconAt(const QString &key) const
{
    return int(icons.indexOf(key));
}

bool Plan::namesButtons(const QStringList &hidden) const
{
    return std::all_of(icons.begin(), icons.end(), [&](const QString &k) { return buttons().contains(k) || hidden.contains(k); });
}

std::optional<Plan> plan(const QStringList &stored, const QStringList &own, const QStringList &pinned)
{
    if (stored.isEmpty())
        return std::nullopt;
    return Plan::of(resolve(stored, own, pinned));
}

QList<MenuEntry> arrange(QList<MenuEntry> entries, const Plan &plan)
{
    // buttons_as_rows: the icon row holds what the plan puts there, the rest are rows
    const auto iconPlace = [&plan](const MenuEntry &e) { return e.entry.isEmpty() ? -1 : plan.iconAt(e.entry); };
    const bool hasIcons = std::any_of(entries.begin(), entries.end(), [&](const MenuEntry &e) {
        return e.actions || (!e.separator && iconPlace(e) >= 0 && !buttons().contains(e.entry));
    });
    if (hasIcons) {
        QList<MenuEntry> out;
        QList<QPair<int, MenuEntry>> icons;
        const auto taken = [&icons](int at) {
            return std::any_of(icons.begin(), icons.end(), [at](const auto &p) { return p.first == at; });
        };
        for (MenuEntry &e : entries) {
            if (e.actions) {
                for (MenuEntry &b : e.children) {
                    const int at = iconPlace(b);
                    if (at >= 0)
                        icons.append({at, b});
                    else
                        out.append(b); // a button made a row (its key shows as it does elsewhere)
                }
            } else if (!e.separator && e.children.isEmpty() && iconPlace(e) >= 0 && !taken(iconPlace(e))) {
                icons.append({iconPlace(e), e});
            } else {
                out.append(e);
            }
        }
        std::stable_sort(icons.begin(), icons.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        if (!icons.isEmpty()) {
            MenuEntry row;
            row.id = QStringLiteral("actions");
            row.actions = true;
            for (const auto &p : icons)
                row.children.append(p.second);
            out.append(row);
        }
        entries = out;
    }
    // arrange
    struct Placed
    {
        Place place;
        bool parted;
        MenuEntry e;
    };
    QList<Placed> placed;
    QList<MenuEntry> last;
    Place place;
    bool parted = false;
    for (MenuEntry &e : entries) {
        if (e.separator) {
            parted = true;
            continue;
        }
        if (e.actions) {
            last.append(e);
            continue;
        }
        const std::optional<Place> at = e.entry.isEmpty() ? std::nullopt : plan.place(e.entry);
        place = at.value_or(place);
        placed.append({place, parted && !at, e});
        parted = false;
    }
    std::stable_sort(placed.begin(), placed.end(), [](const Placed &a, const Placed &b) { return a.place.at < b.place.at; });
    QList<MenuEntry> out;
    std::optional<int> group;
    const auto line = [] {
        MenuEntry s;
        s.separator = true;
        return s;
    };
    const auto add = [&line](QList<MenuEntry> &level, std::optional<int> &g, int own, bool split, MenuEntry row) {
        if (g && (*g != own || split))
            level.append(line());
        g = own;
        level.append(std::move(row));
    };
    for (qsizetype i = 0; i < placed.size(); ++i) {
        const Placed &p = placed.at(i);
        if (p.place.inside < 0 || p.place.inside >= plan.submenus.size()) {
            add(out, group, p.place.group, p.parted, p.e);
            continue;
        }
        const Plan::Sub &sub = plan.submenus.at(p.place.inside);
        QList<MenuEntry> inside;
        std::optional<int> own;
        add(inside, own, p.place.group, false, p.e);
        while (i + 1 < placed.size() && placed.at(i + 1).place.inside == p.place.inside) {
            ++i;
            add(inside, own, placed.at(i).place.group, placed.at(i).parted, placed.at(i).e);
        }
        MenuEntry row;
        row.id = sub.key;
        row.text = sub.name;
        row.entry = sub.key;
        row.children = inside;
        add(out, group, sub.place.group, false, row);
    }
    if (!last.isEmpty()) {
        if (!out.isEmpty())
            out.append(line());
        out.append(last);
    }
    return out;
}

QList<MenuEntry> hideEntries(QList<MenuEntry> entries, const QStringList &hidden)
{
    // which entry turns a row off: none for what can't be (build.rs:1339-1355); 新建 is always shown
    const auto pref = [](const MenuEntry &e) -> QString {
        if (e.separator || e.actions || e.entry.isEmpty() || isCoreEntry(e.entry) || e.entry == QLatin1String("new"))
            return {};
        return e.entry;
    };
    QList<MenuEntry> out;
    for (MenuEntry &e : entries) {
        if (const QString k = pref(e); !k.isEmpty() && hidden.contains(k))
            continue;
        if (e.actions) {
            e.children.removeIf([&](const MenuEntry &b) {
                const QString k = pref(b);
                return !k.isEmpty() && hidden.contains(k);
            });
            if (e.children.isEmpty())
                continue;
        } else if (!e.children.isEmpty() && isSubmenuKey(e.entry)) {
            e.children = hideEntries(e.children, hidden);
            if (e.children.isEmpty())
                continue;
        }
        if (e.separator && (out.isEmpty() || out.constLast().separator))
            continue;
        out.append(e);
    }
    while (!out.isEmpty() && out.constLast().separator)
        out.removeLast();
    return out;
}

QList<MenuEntry> asSet(QList<MenuEntry> entries, const QStringList &stored, const QStringList &hidden, bool extended,
                       const QStringList &own)
{
    if (const auto p = plan(stored, own))
        entries = arrange(std::move(entries), *p);
    return hideEntries(std::move(entries), extended ? QStringList{} : hidden);
}

QList<Token> dropped(const QList<Token> &layout, int from, std::optional<int> after, std::optional<int> before)
{
    const int to = after ? span(layout, *after).second : before ? *before : int(layout.size());
    return moved(layout, from, to);
}

QList<Token> withLine(const QList<Token> &layout, int above, int *at)
{
    const int where = span(layout, above).second;
    QList<Token> out = layout;
    out.insert(where, {Token::Line, {}, {}});
    if (at)
        *at = where;
    return out;
}

QList<Token> putIn(const QList<Token> &layout, int from, int submenu)
{
    return moved(layout, from, span(layout, submenu).second - 1);
}

QList<Token> withSubmenu(const QList<Token> &layout, const QString &name, const QStringList &hidden, QString *key)
{
    uint top = 0;
    const auto idOf = [](const QString &k) -> uint {
        if (!k.startsWith(kSubmenu))
            return 0;
        return k.mid(kSubmenu.size()).section(QLatin1Char(':'), 0, 0).toUInt();
    };
    for (const Token &t : layout)
        top = std::max(top, idOf(t.entryKey()));
    for (const QString &h : hidden)
        top = std::max(top, idOf(h));
    const Token sub{Token::Submenu, kSubmenu + QString::number(top + 1), name};
    if (key)
        *key = sub.key;
    QList<Token> out = layout;
    int at = placeOf(layout, QStringLiteral("more_options"));
    if (at < 0)
        at = int(layout.size());
    out.insert(at, sub);
    out.insert(at + 1, {Token::End, {}, {}});
    return out;
}

QList<Token> takenApart(const QList<Token> &layout, const QString &key)
{
    QList<Token> out = layout;
    const int at = placeOf(layout, key);
    if (at >= 0 && isSubmenuKey(key)) {
        out.removeAt(span(layout, at).second - 1);
        out.removeAt(at);
    }
    return out;
}

void renameSubmenu(QList<Token> &layout, const QString &key, const QString &name)
{
    for (Token &t : layout) {
        if (t.kind == Token::Submenu && t.key == key)
            t.name = name;
    }
}

QStringList stored(const QList<Token> &layout, const QList<Token> &built)
{
    if (layout == built)
        return {};
    QStringList out;
    for (const Token &t : layout)
        out.append(t.text());
    return out;
}

} // namespace erabu::menulayout
