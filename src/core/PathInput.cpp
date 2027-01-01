#include "PathInput.h"

#include <QDir>
#include <QUrl>
#include <QRegularExpression>

namespace erabu {

QList<Crumb> breadcrumbs(const QString &path)
{
    QList<Crumb> out;
    if (!path.startsWith(QLatin1Char('/')))
        return out;
    out.append({QStringLiteral("/"), QStringLiteral("/")});
    QString acc;
    for (const QString &part : QDir::cleanPath(path).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        acc += QLatin1Char('/') + part;
        out.append({part, acc});
    }
    return out;
}

std::optional<std::pair<int, int>> collapseCrumbs(const QList<double> &widths, double avail, double more)
{
    double total = 0;
    for (double w : widths)
        total += w;
    const int n = int(widths.size());
    if (total <= avail || n < 2)
        return std::nullopt;
    if (n == 2)
        return std::make_pair(0, 1);
    auto shown = [&](int a, int b) {
        double hidden = 0;
        for (int i = a; i < b; ++i)
            hidden += widths.at(i);
        return total - hidden + more;
    };
    const int mid = std::max((n - 1) / 2, 1);
    int start = mid, end = mid + 1;
    bool leftTurn = true;
    while (shown(start, end) > avail) {
        const bool canLeft = start > 1, canRight = end < n - 1;
        if (!canLeft && !canRight)
            break;
        const bool left = canLeft && canRight ? leftTurn : canLeft;
        if (left)
            --start;
        else
            ++end;
        leftTurn = !left;
    }
    if (shown(start, end) > avail)
        start = 0;
    return std::make_pair(start, end);
}

CrumbFit fitCrumbs(const QList<double> &widths, double avail, double more, double spare, double nameMin)
{
    const auto hide = collapseCrumbs(widths, avail, more);
    const double before = hide ? more : 0;
    double shown = before;
    for (int i = 0; i < widths.size(); ++i)
        if (!hide || i < hide->first || i >= hide->second)
            shown += widths.at(i);
    if (shown <= avail || avail - before >= nameMin)
        return {hide, false};
    return {collapseCrumbs(widths, avail + spare, more), true};
}

QString expandTyped(const QString &input, const QString &home, const std::function<std::optional<QString>(const QString &)> &var)
{
    const QString in = input.trimmed();
    QString out;
    QString rest = in;
    if (in.startsWith(QLatin1Char('~'))) {
        const QString after = in.mid(1);
        if (after.isEmpty() || after.startsWith(QLatin1Char('/'))) {
            QString h = home;
            while (h.endsWith(QLatin1Char('/')))
                h.chop(1);
            out += h;
            if (after.isEmpty() && h.isEmpty())
                out += QLatin1Char('/');
            rest = after;
        }
    }
    for (qsizetype at = 0; at < rest.size(); ++at) {
        const QChar c = rest.at(at);
        if (c != QLatin1Char('$')) {
            out += c;
            continue;
        }
        const QString tail = rest.mid(at + 1);
        QString name;
        qsizetype typed = 0;
        if (tail.startsWith(QLatin1Char('{'))) {
            const qsizetype end = tail.indexOf(QLatin1Char('}'));
            if (end > 0) {
                name = tail.mid(1, end - 1);
                typed = end + 1;
            }
        } else {
            qsizetype end = 0;
            while (end < tail.size() && ((tail.at(end).unicode() < 128 && tail.at(end).isLetterOrNumber()) || tail.at(end) == QLatin1Char('_')))
                ++end;
            name = tail.left(end);
            typed = end;
        }
        const std::optional<QString> value = name.isEmpty() ? std::nullopt : var(name);
        if (value) {
            out += *value;
            at += typed;
        } else {
            out += QLatin1Char('$');
        }
    }
    return out;
}

QString expandTyped(const QString &input)
{
    return expandTyped(input, QDir::homePath(), [](const QString &name) -> std::optional<QString> {
        const QByteArray key = name.toLocal8Bit();
        if (!qEnvironmentVariableIsSet(key.constData()))
            return std::nullopt;
        return qEnvironmentVariable(key.constData());
    });
}

namespace {

QString unquote(const QString &text)
{
    QString t = text.trimmed();
    while (t.startsWith(QLatin1Char('"')))
        t.remove(0, 1);
    while (t.endsWith(QLatin1Char('"')))
        t.chop(1);
    return t.trimmed();
}

} // namespace

QString resolveInput(const QString &base, const QString &text)
{
    const QString t = unquote(text);
    if (t.isEmpty())
        return {};
    if (t.startsWith(QLatin1String("file://")))
        return QDir::cleanPath(QUrl(t).toLocalFile());
    const QString joined = t.startsWith(QLatin1Char('/')) ? t : base + QLatin1Char('/') + t;
    return QDir::cleanPath(joined);
}

std::optional<std::pair<QString, QString>> splitInput(const QString &base, const QString &text)
{
    const QString t = unquote(text);
    if (t.isEmpty())
        return std::nullopt;
    const qsizetype slash = t.lastIndexOf(QLatin1Char('/'));
    if (slash < 0)
        return std::make_pair(base, t);
    const QString dir = resolveInput(base, t.left(slash + 1));
    return std::make_pair(dir, t.mid(slash + 1));
}

QStringList matchFolders(const QList<NamedFolder> &folders, const QString &prefix)
{
    const QString lower = prefix.toLower();
    const bool reveal = lower.startsWith(QLatin1Char('$')) || lower.startsWith(QLatin1Char('.'));
    QStringList starts, contains;
    for (const NamedFolder &f : folders) {
        const QString n = f.name.toLower();
        if (n == lower)
            continue;
        if (f.hidden) {
            if (reveal && n.startsWith(lower))
                starts.append(f.name);
            continue;
        }
        if (n.startsWith(lower))
            starts.append(f.name);
        else if (!lower.isEmpty() && n.contains(lower))
            contains.append(f.name);
    }
    return (starts + contains).mid(0, maxSuggestions);
}

QStringList recentToShow(const QStringList &recent)
{
    QStringList shown;
    for (const QString &p : recent) {
        if (shown.size() == recentShown)
            break;
        const QString clean = QDir::cleanPath(p);
        bool seen = false;
        for (const QString &s : shown)
            seen = seen || QDir::cleanPath(s) == clean;
        if (!seen)
            shown.append(p);
    }
    return shown;
}

QString commandInPathBar(const QString &text, const std::function<bool(const QString &)> &folderHere)
{
    const QString t = unquote(text);
    const QStringList words = t.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return {};
    const QString first = words.constFirst();
    static const QRegularExpression pathChars(QStringLiteral("[\\\\/:%~]"));
    const bool pathy = !first.startsWith(QLatin1Char('"')) && (first.contains(pathChars) || first.startsWith(QLatin1Char('.')));
    if (pathy)
        return {};
    if (folderHere && folderHere(t))
        return {};
    return t;
}

} // namespace erabu
