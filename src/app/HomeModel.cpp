#include "HomeModel.h"

#include "DesktopFiles.h"
#include "Prefs.h"

#include <QDir>
#include <QQmlEngine>
#include <QFileInfo>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QRectF>
#include <QRegularExpression>
#include <cmath>
#include <QSaveFile>
#include <QThreadPool>
#include <QUrl>

namespace erabu {

namespace {
HomeModel *g_HomeModel = nullptr;
}

HomeModel *HomeModel::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(g_HomeModel, QJSEngine::CppOwnership);
    return g_HomeModel;
}

void HomeModel::setInstance(HomeModel *m) { g_HomeModel = m; }

namespace {

struct Part { const char *key; const char *title; };
// HomePart::ALL in the order Home draws them (settings.rs:128-136); titles: sidebar.favorites, home.drives,
// home.network, home.recent
constexpr Part kParts[] = {{"favorites", "收藏夹"}, {"drives", "驱动器"}, {"network", "网络位置"}, {"recent", "最近使用的文件"}};

} // namespace

HomeModel::HomeModel(Prefs *prefs, QString recentList, QObject *parent)
    : QObject(parent)
    , m_prefs(prefs)
    , m_list(std::move(recentList))
{
    connect(m_prefs, &Prefs::changed, this, [this](const QString &key) {
        if (key == QLatin1String("home_hidden") || key == QLatin1String("home_folded")
            || key == QLatin1String("home_recent_files"))
            emit partsChanged();
        if (key == QLatin1String("home_recent_files") && m_prefs->get(key).toBool())
            reload();
    });
}

QVariantList HomeModel::parts() const
{
    QVariantList out;
    for (const Part &p : kParts) {
        const QString key = QString::fromLatin1(p.key);
        out.append(QVariantMap{{QStringLiteral("key"), key},
                               {QStringLiteral("title"), QString::fromUtf8(p.title)},
                               {QStringLiteral("hidden"), isHidden(key)},
                               {QStringLiteral("folded"), isFolded(key)}});
    }
    return out;
}

bool HomeModel::isHidden(const QString &part) const
{
    // the recent files are never in home_hidden: their switch is home_recent_files (HomePart::key, settings.rs:139-141)
    if (part == QLatin1String("recent"))
        return !m_prefs->get(QStringLiteral("home_recent_files")).toBool();
    return m_prefs->inList(QStringLiteral("home_hidden"), part);
}

bool HomeModel::isFolded(const QString &part) const
{
    return m_prefs->inList(QStringLiteral("home_folded"), part);
}

bool HomeModel::nothingShown() const
{
    for (const Part &p : kParts)
        if (!isHidden(QString::fromLatin1(p.key)))
            return false;
    return true;
}

void HomeModel::fold(const QString &part, bool folded)
{
    m_prefs->setInList(QStringLiteral("home_folded"), part, folded);
}

void HomeModel::setHidden(const QString &part, bool hidden)
{
    if (part == QLatin1String("recent"))
        m_prefs->set(QStringLiteral("home_recent_files"), !hidden);
    else
        m_prefs->setInList(QStringLiteral("home_hidden"), part, hidden);
}

void HomeModel::setPlaces(const QVariantList &p)
{
    if (p == m_places)
        return;
    m_places = p;
    emit placesChanged();
    setRecent({}); // the short folders are named after the places
}

void HomeModel::reload()
{
    if (isHidden(QStringLiteral("recent")))
        return; // a hidden part reads nothing (home.rs:11-13)
    m_loading = true;
    emit recentChanged();
    const int generation = ++m_generation;
    const QString list = m_list;
    QPointer<HomeModel> self(this);
    QThreadPool::globalInstance()->start([self, generation, list] {
        // named files only: the list also holds what was deleted since (recent.rs files)
        QList<QPair<QString, QDateTime>> found;
        for (const RecentFile &r : readRecent(list, 200)) {
            if (found.size() >= recentMax)
                break;
            if (QFileInfo(r.path).isFile())
                found.append({r.path, r.modified});
        }
        QMetaObject::invokeMethod(self, [self, generation, found] {
            if (!self || generation != self->m_generation)
                return;
            self->m_raw = found;
            self->m_loading = false;
            self->setRecent({});
        }, Qt::QueuedConnection);
    });
}

void HomeModel::setRecent(const QVariantList &)
{
    static const QMimeDatabase db;
    const QDateTime now = QDateTime::currentDateTime();
    QVariantList out;
    for (const auto &[path, used] : m_raw) {
        const QFileInfo fi(path);
        out.append(QVariantMap{{QStringLiteral("path"), path},
                               {QStringLiteral("name"), fi.fileName()},
                               {QStringLiteral("folder"), shortFolder(fi.absolutePath(), m_places)},
                               {QStringLiteral("ago"), agoText(now, used)},
                               {QStringLiteral("icon"), QStringLiteral("image://erabu-icon/")
                                                            + db.mimeTypeForFile(fi, QMimeDatabase::MatchExtension).iconName()}});
    }
    m_recent = out;
    emit recentChanged();
}

int HomeModel::stepTo(const QVariantList &spots, int at, const QString &step)
{
    struct Spot
    {
        QString part;
        bool heading = false;
        bool folded = false;
        bool drawn = false;
        QRectF r;
        // Shape::is_stop (home.rs:133-139): a card, or the heading of a folded part
        bool stop() const { return !heading || folded; }
    };
    QList<Spot> v;
    v.reserve(spots.size());
    for (const QVariant &x : spots) {
        const QVariantMap m = x.toMap();
        Spot s;
        s.part = m.value(QStringLiteral("part")).toString();
        s.heading = m.value(QStringLiteral("heading")).toBool();
        s.folded = m.value(QStringLiteral("folded")).toBool();
        s.drawn = m.contains(QStringLiteral("w"));
        s.r = QRectF(m.value(QStringLiteral("x")).toDouble(), m.value(QStringLiteral("y")).toDouble(),
                     m.value(QStringLiteral("w")).toDouble(), m.value(QStringLiteral("h")).toDouble());
        v.append(s);
    }
    if (at < 0 || at >= v.size())
        return -1;
    const Spot spot = v.at(at);
    const auto samePart = [&](int ix) { return ix >= 0 && ix < v.size() && v.at(ix).part == spot.part; };
    const bool column = spot.part == QLatin1String("recent") && !spot.heading;
    bool down = false;
    if (step == QLatin1String("left") && column) {
        for (int i = 0; i < at; ++i)
            if (v.at(i).part == spot.part && v.at(i).heading)
                return i;
        return -1;
    }
    if (step == QLatin1String("right") && column)
        return -1;
    if (step == QLatin1String("left"))
        return samePart(at - 1) ? at - 1 : -1;
    if (step == QLatin1String("right"))
        return samePart(at + 1) ? at + 1 : -1;
    if (step == QLatin1String("down"))
        down = true;
    else if (step != QLatin1String("up"))
        return -1;
    if (!spot.drawn) {
        if (down) {
            for (int i = at + 1; i < v.size(); ++i)
                if (v.at(i).stop())
                    return i;
        } else {
            for (int i = at - 1; i >= 0; --i)
                if (v.at(i).stop())
                    return i;
        }
        return -1;
    }
    const QRectF here = spot.r;
    struct Beyond { int ix; QRectF r; double gap; };
    QList<Beyond> beyond;
    for (int i = 0; i < v.size(); ++i) {
        const Spot &s = v.at(i);
        if (!s.stop() || !s.drawn)
            continue;
        const double gap = down ? s.r.top() - here.bottom() : here.top() - s.r.bottom();
        if (gap > -1.)
            beyond.append({i, s.r, gap});
    }
    if (beyond.isEmpty())
        return -1;
    double nearest = beyond.first().gap;
    for (const Beyond &b : beyond)
        nearest = std::min(nearest, b.gap);
    // a folded part's heading is as wide as the page: from there, the row's first card
    const double from = spot.heading ? here.left() : here.center().x();
    int best = -1;
    double bestOff = 0;
    for (const Beyond &b : beyond) {
        if (b.gap - nearest >= 1.)
            continue;
        const double off = std::abs(b.r.center().x() - from);
        if (best < 0 || off < bestOff) {
            best = b.ix;
            bestOff = off;
        }
    }
    return best;
}

QString HomeModel::agoText(const QDateTime &now, const QDateTime &then)
{
    const qint64 secs = then.secsTo(now);
    if (secs < 0 || secs >= 7 * 86400) // a week or more, or in the future: the date
        return QLocale::system().toString(then, QLocale::ShortFormat);
    if (secs < 60)
        return QStringLiteral("刚刚");
    if (secs < 3600)
        return QStringLiteral("%1 分钟前").arg(secs / 60);
    if (secs < 86400)
        return QStringLiteral("%1 小时前").arg(secs / 3600);
    if (secs < 2 * 86400) // 24 to 48 hours, not the calendar day
        return QStringLiteral("昨天");
    return QStringLiteral("%1 天前").arg(secs / 86400);
}

QString HomeModel::shortFolder(const QString &folder, const QVariantList &places)
{
    static const QString sep = QStringLiteral(" › ");
    const auto tail = [](QStringList rest) {
        if (rest.size() > 2)
            return QStringList{QStringLiteral("…"), rest.at(rest.size() - 2), rest.last()};
        return rest;
    };
    const QString f = QDir::cleanPath(folder);
    QString bestPath, bestLabel;
    for (const QVariant &v : places) {
        const QVariantMap m = v.toMap();
        const QString p = QDir::cleanPath(m.value(QStringLiteral("path")).toString());
        if (p.isEmpty())
            continue;
        const bool inside = f == p || f.startsWith(p == QLatin1String("/") ? p : p + u'/');
        // the deepest place that contains the folder: of nested places the longer path
        if (inside && p.size() > bestPath.size()) {
            bestPath = p;
            bestLabel = m.value(QStringLiteral("label")).toString();
        }
    }
    if (!bestPath.isEmpty()) {
        const QString rest = bestPath == QLatin1String("/") ? f : f.mid(bestPath.size());
        QStringList parts{bestLabel};
        parts += tail(rest.split(u'/', Qt::SkipEmptyParts));
        return parts.join(sep);
    }
    QStringList parts{QStringLiteral("/")};
    parts += tail(f.split(u'/', Qt::SkipEmptyParts));
    return parts.join(sep);
}

QString HomeModel::withoutBookmark(const QString &xbel, const QString &path, bool *changed)
{
    // without (recent.rs): the <bookmark ...>...</bookmark> (or <bookmark .../>) whose href is the file goes
    const QString href = QString::fromUtf8(QUrl::fromLocalFile(path).toEncoded());
    QString out = xbel;
    *changed = false;
    int from = 0;
    while (true) {
        const int start = out.indexOf(QLatin1String("<bookmark"), from);
        if (start < 0)
            break;
        const int tagEnd = out.indexOf(u'>', start);
        if (tagEnd < 0)
            break;
        const QString tag = out.mid(start, tagEnd - start + 1);
        static const QRegularExpression hrefRe(QStringLiteral("href=\"([^\"]*)\""));
        const auto m = hrefRe.match(tag);
        if (m.hasMatch() && (m.captured(1) == href || QUrl(m.captured(1)).toLocalFile() == path)) {
            int end = tag.endsWith(QLatin1String("/>")) ? tagEnd + 1 : out.indexOf(QLatin1String("</bookmark>"), tagEnd);
            if (end < 0)
                break;
            if (!tag.endsWith(QLatin1String("/>")))
                end += int(QLatin1String("</bookmark>").size());
            // the line it was on goes with it
            int lineStart = start;
            while (lineStart > 0 && (out.at(lineStart - 1) == u' ' || out.at(lineStart - 1) == u'\t'))
                --lineStart;
            if (end < out.size() && out.at(end) == u'\n')
                ++end;
            out.remove(lineStart, end - lineStart);
            *changed = true;
            from = lineStart;
        } else {
            from = tagEnd + 1;
        }
    }
    return out;
}

bool HomeModel::forget(const QString &path)
{
    QFile in(m_list);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    bool changed = false;
    const QString text = withoutBookmark(QString::fromUtf8(in.readAll()), path, &changed);
    in.close();
    if (changed) {
        QSaveFile out(m_list);
        if (!out.open(QIODevice::WriteOnly))
            return false;
        out.write(text.toUtf8());
        if (!out.commit())
            return false;
    }
    m_raw.removeIf([&](const auto &r) { return r.first == path; });
    setRecent({});
    reload();
    return true;
}

} // namespace erabu
