// What is typed in the search box, as Arke reads it (core/src/index_query.rs): name terms, each of which a name has
// to contain (the exact match, index_query.rs:1006 `exact_text`), and the filters (index_query.rs:383 `apply_filter`):
//   ext:pdf,docx  *.pdf  report*  ??.txt   size:>10mb size:1m..5m size:empty|tiny|small|medium|large|huge|gigantic
//   dm:today dm:yesterday dm:thisweek dm:thismonth dm:thisyear dm:7d dm:24h dm:2w dm:2026-11 dm:>2026-01-01 (今天 本周 ...)
//   file:  folder:  type:folder|document|image|audio|video|archive|code|app
// An unknown `xxx:` stays part of the name; quotes keep spaces inside one term (index_query.rs:538 `tokens`).
// Pure computation, no file system access; used by the folder filter and the subfolder search
#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>

namespace erabu {

struct SearchClock
{
    qint64 now = 0;       // Unix seconds
    qint64 utcOffset = 0; // seconds local time is ahead of UTC
    static SearchClock system();
};

class SearchQuery
{
public:
    enum class Kind { Any, File, Folder };
    enum class Type { Folder, Document, Image, Audio, Video, Archive, Code, App };

    static SearchQuery parse(const QString &input, const SearchClock &clock = SearchClock::system());

    QStringList terms() const { return m_terms; }
    QString text() const { return m_terms.join(QLatin1Char(' ')); }
    bool hasFilters() const;
    // nothing to search for: no name, no filter
    bool isEmpty() const { return m_terms.isEmpty() && !hasFilters(); }
    // the filters alone (index_query.rs:348 `accepts`); `modified` Unix seconds, 0 unknown
    bool accepts(const QString &name, bool isDir, qint64 size, qint64 modified) const;
    // every name term is in the name (case-insensitive), or in one pinyin spelling of a Chinese name (Pinyin.h)
    bool nameMatches(const QString &name) const;
    // "相近结果" (Arke explorer/similar.rs, index_query.rs:281 NameMatch::Similar): names that only have each term's
    // letters in order (fuzzy; an ASCII term of one or two letters stays a substring, index_query.rs:1020
    // `fuzzy_text`), as typed or in a pinyin spelling, and are no exact match
    bool similarMatches(const QString &name) const;
    // whether similar results can add anything (index_query.rs:1041 `has_similar`): a term longer than two ASCII letters
    bool hasSimilar() const;
    bool matches(const QString &name, bool isDir, qint64 size, qint64 modified) const
    {
        return nameMatches(name) && accepts(name, isDir, size, modified);
    }

    static std::optional<std::pair<quint64, quint64>> parseSize(const QString &value);
    static std::optional<std::pair<qint64, qint64>> parseDate(const QString &value, const SearchClock &clock);

private:
    bool applyFilter(const QString &token, const SearchClock &clock);

    QStringList m_terms;
    QStringList m_ext;
    QList<QRegularExpression> m_globs;
    std::optional<std::pair<quint64, quint64>> m_size;
    std::optional<std::pair<qint64, qint64>> m_modified;
    Kind m_kind = Kind::Any;
    QList<Type> m_types;
};

} // namespace erabu
