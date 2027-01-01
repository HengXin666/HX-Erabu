#include "ServiceMenus.h"

#include "MimeApps.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace erabu {

namespace {

using Fields = QList<std::pair<QString, QString>>;
using Groups = QList<std::pair<QString, Fields>>;

// file_actions.rs groups: each [name] and its key=value lines, comments skipped
Groups groupsOf(const QString &text)
{
    Groups out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            out.append({line.mid(1, line.size() - 2), {}});
        } else if (!line.startsWith(QLatin1Char('#')) && !out.isEmpty()) {
            const qsizetype eq = line.indexOf(QLatin1Char('='));
            if (eq > 0)
                out.last().second.append({line.left(eq).trimmed(), line.mid(eq + 1).trimmed()});
        }
    }
    return out;
}

// the desktop entry spec's escapes in a value: \s \n \t \r \\ (apps::unescape)
QString unescape(const QString &v)
{
    QString out;
    out.reserve(v.size());
    for (qsizetype i = 0; i < v.size(); ++i) {
        if (v[i] != QLatin1Char('\\') || i + 1 >= v.size()) {
            out += v[i];
            continue;
        }
        const QChar c = v[++i];
        switch (c.toLatin1()) {
        case 's': out += QLatin1Char(' '); break;
        case 'n': out += QLatin1Char('\n'); break;
        case 't': out += QLatin1Char('\t'); break;
        case 'r': out += QLatin1Char('\r'); break;
        case '\\': out += QLatin1Char('\\'); break;
        default: out += QLatin1Char('\\'); out += c; break;
        }
    }
    return out;
}

struct Group
{
    const Fields *fields = nullptr;
    QStringList locales;
    bool has(const QString &key) const
    {
        return std::any_of(fields->cbegin(), fields->cend(), [&](const auto &f) { return f.first == key; });
    }
    QString get(const QString &key) const
    {
        for (const auto &f : *fields) {
            if (f.first == key)
                return unescape(f.second);
        }
        return {};
    }
    QString localized(const QString &key) const
    {
        for (const QString &l : locales) {
            const QString k = key + QLatin1Char('[') + l + QLatin1Char(']');
            if (has(k))
                return get(k);
        }
        return get(key);
    }
    bool yes(const QString &key) const { return get(key).compare(QLatin1String("true"), Qt::CaseInsensitive) == 0; }
    QStringList list(const QString &key) const
    {
        QStringList out;
        for (const QString &part : get(key).split(QLatin1Char(';'))) {
            const QString t = part.trimmed();
            if (!t.isEmpty())
                out.append(t);
        }
        return out;
    }
    int number(const QString &key) const
    {
        QString v = get(key).trimmed();
        while (v.endsWith(QLatin1Char(';')))
            v.chop(1);
        bool ok = false;
        const int n = v.toInt(&ok);
        return ok && n >= 0 ? n : -1;
    }
};

bool findGroup(const Groups &all, const QString &name, const QStringList &locales, Group *g)
{
    for (const auto &[n, fields] : all) {
        if (n == name) {
            g->fields = &fields;
            g->locales = locales;
            return true;
        }
    }
    return false;
}

bool executable(const QString &path)
{
    const QFileInfo fi(path);
    return fi.isFile() && fi.isExecutable();
}

} // namespace

QStringList ServiceMenus::localeKeys(const QString &posix)
{
    QString base = posix;
    QString modifier;
    const qsizetype at = posix.indexOf(QLatin1Char('@'));
    if (at >= 0) {
        base = posix.left(at);
        modifier = posix.mid(at + 1);
    }
    base = base.section(QLatin1Char('.'), 0, 0);
    if (base.isEmpty() || base == QLatin1String("C") || base == QLatin1String("POSIX"))
        return {};
    const QString lang = base.section(QLatin1Char('_'), 0, 0);
    QStringList keys;
    if (at >= 0)
        keys << base + QLatin1Char('@') + modifier;
    keys << base;
    if (at >= 0 && lang != base)
        keys << lang + QLatin1Char('@') + modifier;
    if (lang != base)
        keys << lang;
    return keys;
}

bool ServiceMenus::add(const QString &text, const QString &path, const QStringList &locales, const Installed &installed)
{
    const Groups all = groupsOf(text);
    Group main;
    if (!findGroup(all, QStringLiteral("Desktop Entry"), locales, &main))
        return false;
    if (main.yes(QStringLiteral("Hidden")) || (main.has(QStringLiteral("Type")) && main.get(QStringLiteral("Type")) != QLatin1String("Service")))
        return false;
    const QString tryExec = main.get(QStringLiteral("TryExec"));
    if (!tryExec.isEmpty() && installed && !installed(tryExec))
        return false;
    Menu m;
    m.file = path;
    bool any = false;
    for (const QString &id : main.list(QStringLiteral("Actions"))) {
        if (id == QLatin1String("_SEPARATOR_")) {
            m.actions.append(Action{.separator = true});
            continue;
        }
        Group a;
        if (!findGroup(all, QStringLiteral("Desktop Action ") + id, locales, &a))
            continue;
        const QString te = a.get(QStringLiteral("TryExec"));
        if (a.yes(QStringLiteral("NoDisplay")) || (!te.isEmpty() && installed && !installed(te)))
            continue;
        Action act;
        act.name = a.localized(QStringLiteral("Name"));
        act.exec = a.get(QStringLiteral("Exec"));
        if (!a.has(QStringLiteral("Name")) || !a.has(QStringLiteral("Exec")))
            continue;
        act.icon = a.get(QStringLiteral("Icon"));
        act.terminal = a.yes(QStringLiteral("Terminal"));
        m.actions.append(act);
        any = true;
    }
    if (!any)
        return false;
    for (const char *key : {"X-KDE-Protocols", "X-KDE-Protocol"}) {
        const QString v = main.get(QLatin1String(key));
        for (const QString &p : v.split(QRegularExpression(QStringLiteral("[,;]")))) {
            if (!p.trimmed().isEmpty())
                m.protocols.append(p.trimmed());
        }
    }
    m.mimeTypes = main.list(QStringLiteral("MimeType"));
    m.excluded = main.list(QStringLiteral("X-KDE-ExcludeMimeTypes"));
    m.submenu = main.localized(QStringLiteral("X-KDE-Submenu"));
    m.min = main.number(QStringLiteral("X-KDE-MinNumberOfUrls"));
    m.max = main.number(QStringLiteral("X-KDE-MaxNumberOfUrls"));
    for (const QString &n : main.list(QStringLiteral("X-KDE-RequiredNumberOfUrls"))) {
        bool ok = false;
        const int v = n.toInt(&ok);
        if (ok)
            m.required.append(v);
    }
    m.showIfRunning = main.get(QStringLiteral("X-KDE-ShowIfRunning"));
    m.showIfCall = main.get(QStringLiteral("X-KDE-ShowIfDBusCall"));
    m_menus.append(m);
    return true;
}

ServiceMenus ServiceMenus::read(const QStringList &dataDirs, const QString &dataHome, const QStringList &locales,
                                const Installed &installed)
{
    // files_in: *.desktop by file name; of two with one name, the earlier folder's (the user's before the system's)
    QList<std::pair<QString, QString>> found; // name, path
    for (const QString &d : dataDirs) {
        for (const QString &sub : {QStringLiteral("kio/servicemenus"), QStringLiteral("kservices5/ServiceMenus")}) {
            const QDir dir(d + QLatin1Char('/') + sub);
            for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Hidden)) {
                if (std::none_of(found.cbegin(), found.cend(), [&](const auto &f) { return f.first == fi.fileName(); }))
                    found.append({fi.fileName(), fi.absoluteFilePath()});
            }
        }
    }
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    ServiceMenus out;
    for (const auto &[name, path] : found) {
        // Plasma runs the user's own only when they are marked executable, as a script is
        if (!dataHome.isEmpty() && path.startsWith(dataHome + QLatin1Char('/')) && !executable(path))
            continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        out.add(QString::fromUtf8(f.readAll()), path, locales, installed);
    }
    return out;
}

ServiceMenus ServiceMenus::fromEnvironment()
{
    const QString home = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QStringList data{home};
    QString dirs = qEnvironmentVariable("XDG_DATA_DIRS");
    if (dirs.isEmpty())
        dirs = QStringLiteral("/usr/local/share:/usr/share");
    for (const QString &d : dirs.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
        if (!data.contains(d))
            data.append(d);
    }
    QString locale;
    for (const char *var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        locale = qEnvironmentVariable(var);
        if (!locale.isEmpty())
            break;
    }
    return read(data, home, localeKeys(locale),
                [](const QString &p) { return !QStandardPaths::findExecutable(p).isEmpty() || executable(p); });
}

bool ServiceMenus::typeMatches(const QString &pattern, const Item &item, const QStringList &lineage)
{
    if (pattern == QLatin1String("all/all"))
        return true;
    if (pattern == QLatin1String("all/allfiles"))
        return !item.isDir;
    if (pattern.endsWith(QLatin1String("/*"))) {
        const QString major = pattern.chopped(2);
        return std::any_of(lineage.cbegin(), lineage.cend(), [&](const QString &m) {
            return m.contains(QLatin1Char('/')) && m.section(QLatin1Char('/'), 0, 0) == major;
        });
    }
    return lineage.contains(pattern);
}

bool ServiceMenus::Menu::applies(const QList<Item> &items, const Types &types, const Probes &probes) const
{
    const int n = int(items.size());
    if ((min >= 0 && n < min) || (max >= 0 && n > max) || (!required.isEmpty() && !required.contains(n)))
        return false;
    if (!protocols.isEmpty() && !protocols.contains(QLatin1String("file")))
        return false;
    for (const Item &item : items) {
        const QStringList lineage = types ? types(item) : QStringList{};
        const bool in = std::any_of(mimeTypes.cbegin(), mimeTypes.cend(), [&](const QString &p) { return typeMatches(p, item, lineage); });
        const bool out = std::any_of(excluded.cbegin(), excluded.cend(), [&](const QString &p) { return typeMatches(p, item, lineage); });
        if (!in || out)
            return false;
    }
    if (!showIfRunning.isEmpty() && probes.hasOwner && !probes.hasOwner(showIfRunning))
        return false;
    if (!showIfCall.isEmpty() && probes.callSaysYes) {
        QStringList uris;
        for (const Item &i : items)
            uris.append(QString::fromUtf8(QUrl::fromLocalFile(i.path).toEncoded()));
        return probes.callSaysYes(showIfCall, uris);
    }
    return true;
}

QList<ServiceMenus::Row> ServiceMenus::Menu::rows(const QList<Item> &items, const QString &folder) const
{
    QStringList files;
    for (const Item &i : items)
        files.append(i.path);
    QList<Row> out;
    for (const Action &a : actions) {
        if (a.separator) {
            out.append(Row{.kind = Row::Separator});
            continue;
        }
        DesktopApp app;
        app.path = file;
        app.name = a.name;
        app.exec = a.exec;
        app.icon = a.icon;
        app.terminal = a.terminal;
        Row r;
        r.label = a.name;
        r.icon = a.icon;
        for (const QStringList &line : MimeApps::commandLines(app, files))
            r.launches.append(Launch{.argv = line, .dir = folder, .terminal = a.terminal});
        out.append(r);
    }
    return out;
}

QList<ServiceMenus::Row> ServiceMenus::tidy(const QList<Row> &rows)
{
    QList<Row> out;
    for (const Row &r : rows) {
        if (r.kind == Row::Separator && (out.isEmpty() || out.last().kind == Row::Separator))
            continue;
        out.append(r);
    }
    if (!out.isEmpty() && out.last().kind == Row::Separator)
        out.removeLast();
    return out;
}

QList<ServiceMenus::Row> ServiceMenus::rows(const QList<Item> &selected, const QString &folder, const Types &types,
                                            const Probes &probes) const
{
    // a folder's empty space has the menus for the folder, as Dolphin's has
    const QList<Item> items = selected.isEmpty() ? QList<Item>{Item{folder, true}} : selected;
    QList<Row> out;
    for (const Menu &m : m_menus) {
        if (!m.applies(items, types, probes))
            continue;
        const QList<Row> rows = m.rows(items, folder);
        if (m.submenu.isEmpty()) {
            out.append(Row{.kind = Row::Separator});
            out.append(rows);
            continue;
        }
        auto it = std::find_if(out.begin(), out.end(), [&](const Row &r) { return r.kind == Row::Submenu && r.label == m.submenu; });
        if (it != out.end()) {
            it->children.append(Row{.kind = Row::Separator});
            it->children.append(rows);
        } else {
            out.append(Row{.kind = Row::Submenu, .label = m.submenu, .children = rows});
        }
    }
    for (Row &r : out) {
        if (r.kind == Row::Submenu)
            r.children = tidy(r.children);
    }
    return tidy(out);
}

} // namespace erabu
