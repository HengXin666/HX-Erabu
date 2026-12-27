// A named set of glob or MIME patterns, as the portal's filters option carries them
#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVariant>

namespace erabu {

struct FilterPattern
{
    enum Kind : uint { Glob = 0, Mime = 1 };
    Kind kind = Glob;
    QString value;
};

struct FileFilter
{
    QString name;
    QList<FilterPattern> patterns;

    // file names match globs case-insensitively; MIME patterns match the type or any type it inherits,
    // "image/*" matches every image type
    bool matches(const QString &fileName, const QString &mimeType) const;
    bool matchesAll() const;
    QString firstExtension() const;

    // (sa(us)) as a QVariantList [name, [[kind, pattern], ...]]
    static FileFilter fromPlain(const QVariant &plain);
    QVariant toPlain() const;
    bool operator==(const FileFilter &o) const;
};

// a FileFilter with its globs compiled once, for matching every entry of a folder
class FilterMatcher
{
public:
    FilterMatcher() = default;
    explicit FilterMatcher(const FileFilter &filter);
    bool matches(const QString &fileName, const QString &mimeType) const;
    bool acceptsAll() const { return m_all; }

private:
    QList<QRegularExpression> m_globs;
    QStringList m_mimes;
    bool m_all = true;
};

} // namespace erabu
