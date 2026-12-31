#include "MimeApps.h"

#include "DesktopFiles.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <sys/stat.h>

namespace erabu {

namespace {

QStringList envDirs(const char *var, const QString &fallback)
{
    QStringList out;
    for (const QString &d : qEnvironmentVariable(var, fallback).split(QLatin1Char(':'), Qt::SkipEmptyParts))
        out.append(d);
    return out;
}

// [group] → key → value for an ini-style file (values unescaped later by the caller)
QHash<QString, QHash<QString, QString>> readIni(const QString &path)
{
    QHash<QString, QHash<QString, QString>> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return out;
    QString group;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            group = line.mid(1, line.size() - 2);
            continue;
        }
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).trimmed();
        if (!out[group].contains(key))
            out[group].insert(key, line.mid(eq + 1).trimmed());
    }
    return out;
}

// changes whenever the file is written or replaced, also twice within one millisecond
QByteArray fileStamp(const QString &path)
{
    struct stat st{};
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return {};
    return QByteArray::number(qulonglong(st.st_ino)) + ':' + QByteArray::number(qlonglong(st.st_size)) + ':'
           + QByteArray::number(qlonglong(st.st_mtim.tv_sec)) + '.' + QByteArray::number(qlonglong(st.st_mtim.tv_nsec));
}

QStringList idList(const QString &value)
{
    QStringList out;
    for (const QString &s : value.split(QLatin1Char(';'), Qt::SkipEmptyParts))
        out.append(s.trimmed());
    return out;
}

QString localized(const QHash<QString, QString> &group, const QString &key)
{
    const QLocale loc;
    const QString full = loc.name(); // zh_CN
    for (const QString &k : {key + QLatin1Char('[') + full + QLatin1Char(']'),
                             key + QLatin1Char('[') + full.section(QLatin1Char('_'), 0, 0) + QLatin1Char(']'), key}) {
        if (group.contains(k))
            return group.value(k);
    }
    return {};
}

QString unescape(const QString &v)
{
    QString out;
    for (qsizetype i = 0; i < v.size(); ++i) {
        if (v[i] == QLatin1Char('\\') && i + 1 < v.size()) {
            const QChar c = v[++i];
            out += c == QLatin1Char('s') ? QChar(' ') : c == QLatin1Char('n') ? QChar('\n')
                 : c == QLatin1Char('t') ? QChar('\t') : c == QLatin1Char('r') ? QChar('\r') : c;
        } else {
            out += v[i];
        }
    }
    return out;
}

} // namespace

MimeApps::MimeApps(QStringList configDirs, QStringList dataDirs, QStringList desktops)
    : m_configDirs(std::move(configDirs)), m_dataDirs(std::move(dataDirs)), m_desktops(std::move(desktops))
{
    load();
}

MimeApps MimeApps::fromEnvironment()
{
    QStringList config{QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)};
    config += envDirs("XDG_CONFIG_DIRS", QStringLiteral("/etc/xdg"));
    QStringList data{QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)};
    data += envDirs("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share"));
    QStringList desktops;
    for (const QString &d : qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':'), Qt::SkipEmptyParts))
        desktops.append(d.toLower());
    return MimeApps(config, data, desktops);
}

void MimeApps::load()
{
    m_lists.clear();
    m_cache.clear();
    m_idPaths.clear();
    m_apps.clear();
    m_stamps.clear();
    auto stamp = [this](const QString &p) { m_stamps.insert(p, fileStamp(p)); };

    QStringList listPaths;
    auto addLists = [&](const QString &dir) {
        for (const QString &d : std::as_const(m_desktops))
            listPaths.append(dir + QLatin1Char('/') + d + QStringLiteral("-mimeapps.list"));
        listPaths.append(dir + QStringLiteral("/mimeapps.list"));
    };
    for (const QString &d : std::as_const(m_configDirs))
        addLists(d);
    for (const QString &d : std::as_const(m_dataDirs))
        addLists(d + QStringLiteral("/applications"));
    for (const QString &p : std::as_const(listPaths)) {
        stamp(p);
        if (!QFileInfo::exists(p))
            continue;
        ListFile lf;
        lf.path = p;
        const auto ini = readIni(p);
        for (auto [group, target] : {std::pair{QStringLiteral("Default Applications"), &lf.defaults},
                                     std::pair{QStringLiteral("Added Associations"), &lf.added},
                                     std::pair{QStringLiteral("Removed Associations"), &lf.removed}}) {
            const auto g = ini.value(group);
            for (auto it = g.begin(); it != g.end(); ++it)
                target->insert(it.key(), idList(it.value()));
        }
        m_lists.append(std::move(lf));
    }

    for (const QString &data : std::as_const(m_dataDirs)) {
        const QString apps = data + QStringLiteral("/applications");
        stamp(apps);
        if (!QFileInfo(apps).isDir())
            continue;
        QDirIterator it(apps, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        QStringList fresh;
        while (it.hasNext()) {
            const QString path = it.next();
            QString id = QDir(apps).relativeFilePath(path);
            id.replace(QLatin1Char('/'), QLatin1Char('-'));
            if (!m_idPaths.contains(id)) {
                m_idPaths.insert(id, path);
                fresh.append(id);
            }
        }
        const QString cache = apps + QStringLiteral("/mimeinfo.cache");
        stamp(cache);
        if (QFileInfo::exists(cache)) {
            const auto g = readIni(cache).value(QStringLiteral("MIME Cache"));
            for (auto c = g.begin(); c != g.end(); ++c) {
                for (const QString &id : idList(c.value()))
                    m_cache[c.key()].append(id);
            }
        } else {
            // no cache in this dir: read MimeType= of its own desktop files
            for (const QString &id : std::as_const(fresh)) {
                if (auto a = app(id)) {
                    for (const QString &m : std::as_const(a->mimeTypes))
                        m_cache[m].append(id);
                }
            }
        }
    }
}

void MimeApps::refresh()
{
    for (auto it = m_stamps.begin(); it != m_stamps.end(); ++it) {
        if (fileStamp(it.key()) != it.value()) {
            load();
            return;
        }
    }
}

QString MimeApps::desktopFilePath(const QString &id) const
{
    return m_idPaths.value(id);
}

std::optional<DesktopApp> MimeApps::parseDesktopFile(const QString &path, const QString &id, const QStringList &desktops)
{
    const auto ini = readIni(path);
    const auto g = ini.value(QStringLiteral("Desktop Entry"));
    if (g.isEmpty() || g.value(QStringLiteral("Type"), QStringLiteral("Application")) != QLatin1String("Application")
        || g.value(QStringLiteral("Hidden")) == QLatin1String("true") || g.value(QStringLiteral("Exec")).isEmpty())
        return std::nullopt;
    const QString tryExec = g.value(QStringLiteral("TryExec"));
    if (!tryExec.isEmpty() && QStandardPaths::findExecutable(tryExec).isEmpty() && !QFileInfo(tryExec).isExecutable())
        return std::nullopt;
    DesktopApp a;
    a.id = id;
    a.path = path;
    a.name = unescape(localized(g, QStringLiteral("Name")));
    a.icon = g.value(QStringLiteral("Icon"));
    a.exec = g.value(QStringLiteral("Exec"));
    a.workingDir = g.value(QStringLiteral("Path"));
    a.terminal = g.value(QStringLiteral("Terminal")) == QLatin1String("true");
    a.mimeTypes = idList(g.value(QStringLiteral("MimeType")));
    // GLib's rule (Arke apps.rs shown_in): OnlyShowIn names one of the desktops and NotShowIn none of them
    const auto named = [&desktops](const QStringList &list) {
        return std::any_of(desktops.begin(), desktops.end(), [&list](const QString &d) { return list.contains(d, Qt::CaseInsensitive); });
    };
    const QStringList only = idList(g.value(QStringLiteral("OnlyShowIn"))), notIn = idList(g.value(QStringLiteral("NotShowIn")));
    a.shown = g.value(QStringLiteral("NoDisplay")) != QLatin1String("true")
              && (desktops.isEmpty() || ((only.isEmpty() || named(only)) && !named(notIn)));
    return a;
}

std::optional<DesktopApp> MimeApps::app(const QString &id) const
{
    auto it = m_apps.constFind(id);
    if (it != m_apps.constEnd())
        return *it;
    const QString path = desktopFilePath(id);
    std::optional<DesktopApp> a = path.isEmpty() ? std::nullopt : parseDesktopFile(path, id, m_desktops);
    m_apps.insert(id, a);
    return a;
}

// Arke mime.rs lineage: the type (by its canonical name), then what it is a kind of, nearest first; every text type
// is plain text; application/octet-stream left out (Arke apps.rs: "nothing includes the apps for any file at all")
QStringList MimeApps::lineage(const QString &mime) const
{
    static const QMimeDatabase db;
    static const QString plain = QStringLiteral("text/plain"), stream = QStringLiteral("application/octet-stream");
    const QMimeType t = db.mimeTypeForName(mime);
    QStringList out{t.isValid() ? t.name() : mime};
    for (qsizetype i = 0; i < out.size(); ++i) {
        const QString current = out.at(i);
        QStringList next = db.mimeTypeForName(current).parentMimeTypes();
        if (current.startsWith(QLatin1String("text/")) && current != plain)
            next.append(plain);
        for (const QString &p : std::as_const(next)) {
            const QMimeType pt = db.mimeTypeForName(p);
            const QString name = pt.isValid() ? pt.name() : p;
            if (!out.contains(name))
                out.append(name);
        }
    }
    out.removeAll(stream);
    return out;
}

// Arke apps.rs Lists::candidates: every list's [Default Applications], then every list's [Added Associations], then
// mimeinfo.cache; never one a list removed
QStringList MimeApps::candidates(const QString &mime) const
{
    QStringList removed, out;
    for (const ListFile &lf : m_lists)
        removed += lf.removed.value(mime);
    const auto take = [&](const QStringList &ids) {
        for (const QString &id : ids) {
            if (!removed.contains(id) && !out.contains(id))
                out.append(id);
        }
    };
    for (const ListFile &lf : m_lists)
        take(lf.defaults.value(mime));
    for (const ListFile &lf : m_lists)
        take(lf.added.value(mime));
    take(m_cache.value(mime));
    return out;
}

// Arke apps.rs Lists::chosen: the ids [Default Applications] names, without the removed ones
QStringList MimeApps::chosen(const QString &mime) const
{
    QStringList removed, out;
    for (const ListFile &lf : m_lists)
        removed += lf.removed.value(mime);
    for (const ListFile &lf : m_lists) {
        for (const QString &id : lf.defaults.value(mime)) {
            if (!removed.contains(id) && !out.contains(id))
                out.append(id);
        }
    }
    return out;
}

std::optional<DesktopApp> MimeApps::defaultFor(const QString &mime) const
{
    for (const QString &m : lineage(mime)) {
        for (const QString &id : candidates(m)) {
            if (auto a = app(id))
                return a;
        }
    }
    return std::nullopt;
}

QList<DesktopApp> MimeApps::appsFor(const QString &mime) const
{
    const QStringList types = lineage(mime);
    QString named; // the default a mimeapps.list names: listed even when the desktop hides it
    for (const QString &m : types) {
        for (const QString &id : chosen(m)) {
            if (app(id)) {
                named = id;
                break;
            }
        }
        if (!named.isEmpty())
            break;
    }
    QList<DesktopApp> out;
    QStringList seen;
    for (const QString &m : types) {
        for (const QString &id : candidates(m)) {
            if (seen.contains(id))
                continue;
            seen.append(id);
            if (auto a = app(id); a && (a->shown || id == named))
                out.append(*a);
        }
    }
    return out;
}

QString MimeApps::themeIconName(const QString &icon)
{
    for (const char *ext : {".png", ".svg", ".xpm"}) {
        if (icon.endsWith(QLatin1String(ext)))
            return icon.chopped(4);
    }
    return icon;
}

QString MimeApps::looseIconFile(const QString &icon) const
{
    const QString name = themeIconName(icon);
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')) || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')))
        return {};
    QStringList bases{QDir::homePath() + QStringLiteral("/.icons")};
    for (const QString &d : m_dataDirs)
        bases.append(d + QStringLiteral("/icons"));
    bases.append(QStringLiteral("/usr/share/pixmaps"));
    for (const QString &b : std::as_const(bases)) {
        for (const char *ext : {".png", ".svg"}) {
            const QString f = b + QLatin1Char('/') + name + QLatin1String(ext);
            if (QFileInfo(f).isFile())
                return f;
        }
    }
    return {};
}

bool MimeApps::setDefault(const QString &mime, const QString &id) const
{
    const QString path = m_configDirs.value(0) + QStringLiteral("/mimeapps.list");
    QStringList lines;
    {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
    }
    while (!lines.isEmpty() && lines.constLast().isEmpty())
        lines.removeLast();
    const QString header = QStringLiteral("[Default Applications]");
    qsizetype start = lines.indexOf(header);
    if (start < 0) {
        if (!lines.isEmpty())
            lines.append(QString());
        lines.append(header);
        start = lines.size() - 1;
    }
    qsizetype end = start + 1;
    bool replaced = false;
    for (; end < lines.size() && !lines.at(end).startsWith(QLatin1Char('[')); ++end) {
        if (lines.at(end).section(QLatin1Char('='), 0, 0).trimmed() == mime) {
            lines[end] = mime + QLatin1Char('=') + id + QLatin1Char(';');
            replaced = true;
        }
    }
    if (!replaced)
        lines.insert(end, mime + QLatin1Char('=') + id + QLatin1Char(';'));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    out.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
    return out.commit();
}

QStringList MimeApps::splitExec(const QString &exec)
{
    QStringList args;
    QString cur;
    bool quoted = false, any = false;
    for (qsizetype i = 0; i < exec.size(); ++i) {
        const QChar c = exec[i];
        if (quoted) {
            if (c == QLatin1Char('\\') && i + 1 < exec.size()) {
                cur += exec[++i];
            } else if (c == QLatin1Char('"')) {
                quoted = false;
            } else {
                cur += c;
            }
        } else if (c == QLatin1Char('"')) {
            quoted = true;
            any = true;
        } else if (c.isSpace()) {
            if (any || !cur.isEmpty())
                args.append(cur);
            cur.clear();
            any = false;
        } else {
            cur += c;
        }
    }
    if (any || !cur.isEmpty())
        args.append(cur);
    return args;
}

QList<QStringList> MimeApps::commandLines(const DesktopApp &app, const QStringList &files)
{
    QStringList tmpl = splitExec(app.exec);
    bool hasCode = false;
    for (const QString &a : std::as_const(tmpl)) {
        for (const char *code : {"%f", "%F", "%u", "%U"})
            hasCode = hasCode || a.contains(QLatin1String(code));
    }
    if (!hasCode && !files.isEmpty())
        tmpl.append(QStringLiteral("%F"));
    const bool list = std::any_of(tmpl.begin(), tmpl.end(), [](const QString &a) {
        return a == QLatin1String("%F") || a == QLatin1String("%U");
    });

    auto expand = [&](const QStringList &these) {
        QStringList out;
        for (const QString &a : std::as_const(tmpl)) {
            if (a == QLatin1String("%F")) {
                out += these;
            } else if (a == QLatin1String("%U")) {
                for (const QString &f : these)
                    out.append(QString::fromUtf8(QUrl::fromLocalFile(f).toEncoded()));
            } else if (a == QLatin1String("%i")) {
                if (!app.icon.isEmpty())
                    out << QStringLiteral("--icon") << app.icon;
            } else {
                QString s;
                bool drop = false;
                for (qsizetype i = 0; i < a.size(); ++i) {
                    if (a[i] != QLatin1Char('%') || i + 1 >= a.size()) {
                        s += a[i];
                        continue;
                    }
                    const QChar code = a[++i];
                    switch (code.toLatin1()) {
                    case '%': s += QLatin1Char('%'); break;
                    case 'f': s += these.value(0); drop = these.isEmpty() && a == QLatin1String("%f"); break;
                    case 'u': s += these.isEmpty() ? QString() : QString::fromUtf8(QUrl::fromLocalFile(these.constFirst()).toEncoded());
                              drop = these.isEmpty() && a == QLatin1String("%u"); break;
                    case 'c': s += app.name; break;
                    case 'k': s += app.path; break;
                    default: break; // deprecated and unknown codes are removed
                    }
                }
                if (!drop && !(s.isEmpty() && a.startsWith(QLatin1Char('%'))))
                    out.append(s);
            }
        }
        return out;
    };

    QList<QStringList> out;
    if (list || files.size() <= 1)
        out.append(expand(files));
    else
        for (const QString &f : files)
            out.append(expand({f}));
    return out;
}

QStringList terminalCommand(const QString &kdeglobalsPath)
{
    const QString service = readKdeConfig(kdeglobalsPath, QStringLiteral("General"), QStringLiteral("TerminalService"));
    if (!service.isEmpty()) {
        for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
            if (auto a = MimeApps::parseDesktopFile(dir + QLatin1Char('/') + service, service)) {
                const QStringList argv = MimeApps::splitExec(a->exec).filter(QRegularExpression(QStringLiteral("^[^%]")));
                if (!argv.isEmpty() && !QStandardPaths::findExecutable(argv.constFirst()).isEmpty())
                    return argv;
            }
        }
    }
    const QString app = readKdeConfig(kdeglobalsPath, QStringLiteral("General"), QStringLiteral("TerminalApplication"));
    if (!app.isEmpty()) {
        const QStringList argv = MimeApps::splitExec(app);
        if (!argv.isEmpty() && !QStandardPaths::findExecutable(argv.constFirst()).isEmpty())
            return argv;
    }
    for (const char *t : {"konsole", "xdg-terminal-exec", "x-terminal-emulator", "gnome-terminal", "kitty", "alacritty", "foot", "xterm"}) {
        if (!QStandardPaths::findExecutable(QString::fromLatin1(t)).isEmpty())
            return {QString::fromLatin1(t)};
    }
    return {};
}

} // namespace erabu
