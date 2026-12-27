#include "FileFilter.h"

#include <QMimeDatabase>
#include <QRegularExpression>

#include <algorithm>

namespace erabu {

namespace {

QRegularExpression compileGlob(const QString &glob)
{
    return QRegularExpression(
        QRegularExpression::wildcardToRegularExpression(glob, QRegularExpression::NonPathWildcardConversion),
        QRegularExpression::CaseInsensitiveOption);
}

bool mimeMatches(const QString &pattern, const QString &mimeType)
{
    if (mimeType.isEmpty())
        return false;
    if (pattern == QLatin1String("*/*") || pattern == QLatin1String("application/octet-stream"))
        return true;
    if (pattern.endsWith(QLatin1String("/*")))
        return mimeType.startsWith(pattern.left(pattern.size() - 1));
    if (pattern == mimeType)
        return true;
    static const QMimeDatabase db;
    return db.mimeTypeForName(mimeType).inherits(pattern);
}

} // namespace

FilterMatcher::FilterMatcher(const FileFilter &filter) : m_all(filter.matchesAll())
{
    if (m_all)
        return;
    for (const FilterPattern &p : filter.patterns) {
        if (p.kind == FilterPattern::Glob)
            m_globs.append(compileGlob(p.value));
        else
            m_mimes.append(p.value);
    }
}

bool FilterMatcher::matches(const QString &fileName, const QString &mimeType) const
{
    if (m_all)
        return true;
    for (const QRegularExpression &re : m_globs) {
        if (re.match(fileName).hasMatch())
            return true;
    }
    return std::any_of(m_mimes.cbegin(), m_mimes.cend(), [&](const QString &m) { return mimeMatches(m, mimeType); });
}

bool FileFilter::matches(const QString &fileName, const QString &mimeType) const
{
    return FilterMatcher(*this).matches(fileName, mimeType);
}

bool FileFilter::matchesAll() const
{
    for (const FilterPattern &p : patterns) {
        if (p.value == QLatin1String("*") || p.value == QLatin1String("*.*") || p.value == QLatin1String("*/*"))
            return true;
    }
    return patterns.isEmpty();
}

QString FileFilter::firstExtension() const
{
    static const QRegularExpression plainExt(QStringLiteral("^\\*\\.([A-Za-z0-9_+-]+(\\.[A-Za-z0-9_+-]+)?)$"));
    for (const FilterPattern &p : patterns) {
        if (p.kind == FilterPattern::Glob) {
            const auto m = plainExt.match(p.value);
            if (m.hasMatch())
                return m.captured(1).toLower();
        } else if (p.kind == FilterPattern::Mime && !p.value.endsWith(QLatin1String("/*"))) {
            static const QMimeDatabase db;
            const QString suffix = db.mimeTypeForName(p.value).preferredSuffix();
            if (!suffix.isEmpty())
                return suffix;
        }
    }
    return {};
}

FileFilter FileFilter::fromPlain(const QVariant &plain)
{
    FileFilter f;
    const QVariantList parts = plain.toList();
    if (parts.size() < 2)
        return f;
    f.name = parts.at(0).toString();
    for (const QVariant &pv : parts.at(1).toList()) {
        const QVariantList pair = pv.toList();
        if (pair.size() < 2)
            continue;
        const uint kind = pair.at(0).toUInt();
        if (kind > FilterPattern::Mime)
            continue;
        f.patterns.append({static_cast<FilterPattern::Kind>(kind), pair.at(1).toString()});
    }
    return f;
}

QVariant FileFilter::toPlain() const
{
    QVariantList pats;
    for (const FilterPattern &p : patterns)
        pats.append(QVariant(QVariantList{static_cast<uint>(p.kind), p.value}));
    return QVariantList{name, QVariant(pats)};
}

bool FileFilter::operator==(const FileFilter &o) const
{
    if (name != o.name || patterns.size() != o.patterns.size())
        return false;
    for (qsizetype i = 0; i < patterns.size(); ++i) {
        if (patterns[i].kind != o.patterns[i].kind || patterns[i].value != o.patterns[i].value)
            return false;
    }
    return true;
}

} // namespace erabu
