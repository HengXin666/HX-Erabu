#include "DesktopFiles.h"

#include <QFile>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>

namespace erabu {

namespace {

QString localPath(const QString &href)
{
    const QUrl url(href);
    return url.isLocalFile() ? url.toLocalFile() : QString();
}

} // namespace

QList<Place> readPlaces(const QString &xbelPath)
{
    QList<Place> out;
    QFile f(xbelPath);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    QXmlStreamReader x(&f);
    Place cur;
    bool inBookmark = false;
    bool hidden = false;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            const auto n = x.name();
            if (n == QLatin1String("bookmark")) {
                inBookmark = true;
                hidden = false;
                cur = Place{};
                cur.path = localPath(x.attributes().value(QLatin1String("href")).toString());
            } else if (!inBookmark) {
                continue;
            } else if (n == QLatin1String("title")) {
                cur.label = x.readElementText();
            } else if (n == QLatin1String("icon")) {
                cur.icon = x.attributes().value(QLatin1String("name")).toString();
            } else if (n == QLatin1String("IsHidden")) {
                hidden = x.readElementText() == QLatin1String("true");
            } else if (n == QLatin1String("isSystemItem")) {
                cur.system = x.readElementText() == QLatin1String("true");
            }
        } else if (x.isEndElement() && x.name() == QLatin1String("bookmark")) {
            inBookmark = false;
            if (!hidden && !cur.path.isEmpty())
                out.append(cur);
        }
    }
    return out;
}

QStringList parseGtkBookmarks(const QString &text)
{
    QStringList out;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        // the URI ends at the first space: a label may follow, a path's own spaces are %20
        const QString uri = line.trimmed().section(QLatin1Char(' '), 0, 0);
        const qsizetype colon = uri.indexOf(QLatin1Char(':'));
        if (colon < 0 || uri.left(colon).compare(QLatin1String("file"), Qt::CaseInsensitive) != 0)
            continue;
        QString rest = uri.mid(colon + 1);
        if (!rest.startsWith(QLatin1String("//")))
            continue;
        rest = rest.mid(2);
        if (!rest.startsWith(QLatin1Char('/'))) {
            // file://host/path: only this machine's own name counts
            const qsizetype slash = rest.indexOf(QLatin1Char('/'));
            if (slash < 0 || rest.left(slash).compare(QLatin1String("localhost"), Qt::CaseInsensitive) != 0)
                continue;
            rest = rest.mid(slash);
        }
        rest = rest.section(QLatin1Char('?'), 0, 0).section(QLatin1Char('#'), 0, 0);
        const QString path = QString::fromUtf8(QByteArray::fromPercentEncoding(rest.toUtf8()));
        if (!out.contains(path))
            out.append(path);
    }
    return out;
}

QStringList readGtkBookmarks(const QString &configDir, const QString &home)
{
    for (const QString &file : {configDir + QStringLiteral("/gtk-3.0/bookmarks"), home + QStringLiteral("/.gtk-bookmarks")}) {
        QFile f(file);
        if (f.open(QIODevice::ReadOnly))
            return parseGtkBookmarks(QString::fromUtf8(f.readAll()));
    }
    return {};
}

QList<RecentFile> readRecent(const QString &xbelPath, int limit)
{
    QList<RecentFile> out;
    QFile f(xbelPath);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    QXmlStreamReader x(&f);
    while (!x.atEnd()) {
        x.readNext();
        if (!x.isStartElement() || x.name() != QLatin1String("bookmark"))
            continue;
        const auto a = x.attributes();
        const QString path = localPath(a.value(QLatin1String("href")).toString());
        if (path.isEmpty())
            continue;
        QDateTime when = QDateTime::fromString(a.value(QLatin1String("modified")).toString(), Qt::ISODateWithMs);
        if (!when.isValid())
            when = QDateTime::fromString(a.value(QLatin1String("added")).toString(), Qt::ISODateWithMs);
        out.append({path, when});
    }
    std::stable_sort(out.begin(), out.end(), [](const RecentFile &a, const RecentFile &b) { return a.modified > b.modified; });
    QList<RecentFile> unique;
    for (const RecentFile &r : out) {
        if (unique.size() >= limit)
            break;
        if (std::none_of(unique.cbegin(), unique.cend(), [&](const RecentFile &u) { return u.path == r.path; }))
            unique.append(r);
    }
    return unique;
}

QString readKdeConfig(const QString &path, const QString &group, const QString &key)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QString header = QLatin1Char('[') + group + QLatin1Char(']');
    bool inGroup = false;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inGroup = line == header;
            continue;
        }
        if (!inGroup)
            continue;
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        QString k = line.left(eq).trimmed();
        const qsizetype flag = k.indexOf(QLatin1String("[$"));
        if (flag > 0)
            k = k.left(flag);
        if (k == key)
            return line.mid(eq + 1).trimmed();
    }
    return {};
}

QString placesFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/user-places.xbel");
}

QString recentFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel");
}

QString kdeglobalsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kdeglobals");
}

bool kdeShowHidden()
{
    return readKdeConfig(kdeglobalsFile(), QStringLiteral("KFileDialog Settings"), QStringLiteral("Show hidden files"))
           == QLatin1String("true");
}

QString kdeIconTheme()
{
    const QString t = readKdeConfig(kdeglobalsFile(), QStringLiteral("Icons"), QStringLiteral("Theme"));
    return t.isEmpty() ? QStringLiteral("breeze") : t;
}

} // namespace erabu
