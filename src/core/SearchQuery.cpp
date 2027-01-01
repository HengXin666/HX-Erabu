#include "SearchQuery.h"

#include "Pinyin.h"

#include <QDate>
#include <QDateTime>
#include <QTimeZone>

#include <algorithm>
#include <cmath>
#include <limits>

namespace erabu {

namespace {

constexpr qint64 Day = 86400;
constexpr quint64 KB = 1024;

// index_query.rs:538 `tokens`: split on white space outside quotes
QStringList tokens(const QString &input)
{
    QStringList out;
    QString cur;
    bool quoted = false, in = false;
    for (const QChar c : input) {
        if (c == QLatin1Char('"'))
            quoted = !quoted;
        if (c.isSpace() && !quoted) {
            if (in)
                out.append(cur);
            cur.clear();
            in = false;
        } else {
            cur += c;
            in = true;
        }
    }
    if (in)
        out.append(cur);
    return out;
}

bool hasWildcard(const QString &t)
{
    return t.contains(QLatin1Char('*')) || t.contains(QLatin1Char('?'));
}

// core/src/filetype.rs:113 `kind_for_extension`, the groups of index_query.rs:116 `TypeFilter::has`
SearchQuery::Type typeOfExtension(const QString &ext, bool *known)
{
    using T = SearchQuery::Type;
    static const QHash<QString, T> map = [] {
        QHash<QString, T> m;
        auto add = [&m](T t, std::initializer_list<const char *> exts) {
            for (const char *e : exts)
                m.insert(QString::fromLatin1(e), t);
        };
        add(T::Image, {"png", "jpg", "jpeg", "jfif", "gif", "bmp", "webp", "tif", "tiff", "ico", "cur", "svg", "heic", "heif",
                       "avif", "jxl", "psd", "cr2", "cr3", "nef", "arw", "dng", "orf", "rw2", "raf"});
        add(T::Video, {"mp4", "mkv", "mov", "avi", "wmv", "webm", "flv", "m4v", "mpg", "mpeg"});
        add(T::Audio, {"mp3", "wav", "flac", "aac", "ogg", "m4a", "wma", "opus", "aiff"});
        add(T::Archive, {"zip", "7z", "rar", "tar", "gz", "tgz", "bz2", "xz", "zst", "cab", "iso", "img", "vhd", "vhdx", "dmg"});
        add(T::Code, {"rs", "c", "h", "cpp", "hpp", "cc", "cs", "java", "kt", "go", "py", "rb", "js", "mjs", "cjs", "ts", "tsx",
                      "jsx", "vue", "svelte", "html", "htm", "css", "scss", "less", "json", "jsonc", "toml", "yaml", "yml", "xml",
                      "sql", "sh", "bash", "ps1", "psm1", "bat", "cmd", "lua", "php", "swift", "dart", "zig", "proto", "graphql",
                      "ini", "cfg", "conf", "lock", "ipynb", "pyw", "pyi", "kts", "cxx", "hxx", "hh", "m", "mm", "asm", "s", "vb",
                      "vbs", "fs", "pl", "pm", "r", "jl", "awk", "scala", "groovy", "gradle", "clj", "ex", "exs", "erl", "hs",
                      "ml", "elm", "nim", "cts", "astro", "sass", "styl", "qml", "cmake"});
        add(T::Document, {"txt", "log", "md", "markdown", "rst", "csv", "tsv", "rtf", "nfo", "pdf", "doc", "docx", "odt",
                          "pages", "xls", "xlsx", "xlsm", "ods", "numbers", "ppt", "pptx", "odp", "key"});
        add(T::App, {"exe", "msi", "dll", "sys", "com", "appx", "msix", "appimage", "deb", "rpm", "flatpakref"});
        return m;
    }();
    const auto it = map.constFind(ext);
    *known = it != map.constEnd();
    return *known ? *it : T::Folder;
}

std::optional<SearchQuery::Type> parseType(const QString &word)
{
    using T = SearchQuery::Type;
    static const QHash<QString, T> words = {
        {QStringLiteral("folder"), T::Folder},    {QStringLiteral("folders"), T::Folder},   {QStringLiteral("dir"), T::Folder},
        {QStringLiteral("document"), T::Document}, {QStringLiteral("documents"), T::Document}, {QStringLiteral("doc"), T::Document},
        {QStringLiteral("docs"), T::Document},    {QStringLiteral("image"), T::Image},       {QStringLiteral("images"), T::Image},
        {QStringLiteral("picture"), T::Image},    {QStringLiteral("pictures"), T::Image},    {QStringLiteral("pic"), T::Image},
        {QStringLiteral("photo"), T::Image},      {QStringLiteral("audio"), T::Audio},       {QStringLiteral("music"), T::Audio},
        {QStringLiteral("sound"), T::Audio},      {QStringLiteral("video"), T::Video},       {QStringLiteral("videos"), T::Video},
        {QStringLiteral("movie"), T::Video},      {QStringLiteral("archive"), T::Archive},   {QStringLiteral("archives"), T::Archive},
        {QStringLiteral("zip"), T::Archive},      {QStringLiteral("compressed"), T::Archive}, {QStringLiteral("code"), T::Code},
        {QStringLiteral("source"), T::Code},      {QStringLiteral("app"), T::App},           {QStringLiteral("apps"), T::App},
        {QStringLiteral("exe"), T::App},          {QStringLiteral("program"), T::App},       {QStringLiteral("executable"), T::App}};
    const auto it = words.constFind(word);
    if (it == words.constEnd())
        return std::nullopt;
    return *it;
}

std::optional<quint64> sizeValue(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    qsizetype end = 0;
    while (end < s.size() && (s.at(end).isDigit() || s.at(end) == QLatin1Char('.')))
        ++end;
    bool ok = false;
    const double num = s.left(end).toDouble(&ok);
    if (!ok)
        return std::nullopt;
    const QString unit = s.mid(end);
    quint64 mult = 0;
    if (unit.isEmpty() || unit == QLatin1String("b"))
        mult = 1;
    else if (unit == QLatin1String("k") || unit == QLatin1String("kb"))
        mult = KB;
    else if (unit == QLatin1String("m") || unit == QLatin1String("mb"))
        mult = KB * KB;
    else if (unit == QLatin1String("g") || unit == QLatin1String("gb"))
        mult = KB * KB * KB;
    else if (unit == QLatin1String("t") || unit == QLatin1String("tb"))
        mult = KB * KB * KB * KB;
    else
        return std::nullopt;
    return quint64(num * double(mult));
}

qint64 daysFromCivil(int y, int m, int d)
{
    return QDate(1970, 1, 1).daysTo(QDate(y, m, d));
}

// the date words in English and Chinese (core/locales/core.yml:1627-1716 `query.dm.*`)
QString dateWord(const QString &s)
{
    static const QList<std::pair<const char *, QStringList>> words = {
        {"today", {QStringLiteral("今天")}},
        {"yesterday", {QStringLiteral("昨天")}},
        {"thisweek", {QStringLiteral("本周"), QStringLiteral("这周")}},
        {"thismonth", {QStringLiteral("本月"), QStringLiteral("这个月")}},
        {"thisyear", {QStringLiteral("今年")}}};
    for (const auto &[word, local] : words)
        if (local.contains(s))
            return QString::fromLatin1(word);
    return s;
}

std::optional<std::pair<qint64, qint64>> dateSpan(const QString &raw, const SearchClock &clock)
{
    const qint64 localDay = qint64(std::floor(double(clock.now + clock.utcOffset) / double(Day)));
    auto start = [&](qint64 day) { return day * Day - clock.utcOffset; };
    const QDate today = QDate(1970, 1, 1).addDays(localDay);
    const int y = today.year(), m = today.month();
    const QString word = dateWord(raw.toLower());
    if (word == QLatin1String("today"))
        return std::make_pair(start(localDay), start(localDay + 1));
    if (word == QLatin1String("yesterday"))
        return std::make_pair(start(localDay - 1), start(localDay));
    if (word == QLatin1String("thisweek")) {
        const qint64 monday = localDay - (((localDay + 3) % 7) + 7) % 7;
        return std::make_pair(start(monday), start(monday + 7));
    }
    if (word == QLatin1String("thismonth")) {
        const int ny = m == 12 ? y + 1 : y, nm = m == 12 ? 1 : m + 1;
        return std::make_pair(start(daysFromCivil(y, m, 1)), start(daysFromCivil(ny, nm, 1)));
    }
    if (word == QLatin1String("thisyear"))
        return std::make_pair(start(daysFromCivil(y, 1, 1)), start(daysFromCivil(y + 1, 1, 1)));
    if (word.isEmpty())
        return std::nullopt;
    const QChar last = word.back();
    qint64 unit = 0;
    if (last == QLatin1Char('d'))
        unit = Day;
    else if (last == QLatin1Char('h'))
        unit = 3600;
    else if (last == QLatin1Char('w'))
        unit = 7 * Day;
    if (unit) {
        bool ok = false;
        const qint64 n = word.chopped(1).toLongLong(&ok);
        if (!ok)
            return std::nullopt;
        return std::make_pair(clock.now - n * unit, std::numeric_limits<qint64>::max());
    }
    // 2026, 2026-11, 2026-11-08 (also / and .)
    const QStringList parts = word.split(QRegularExpression(QStringLiteral("[-/.]")));
    QList<int> nums;
    for (const QString &p : parts) {
        bool ok = false;
        nums.append(p.toInt(&ok));
        if (!ok)
            return std::nullopt;
    }
    if (nums.size() == 1 && nums[0] >= 1970)
        return std::make_pair(start(daysFromCivil(nums[0], 1, 1)), start(daysFromCivil(nums[0] + 1, 1, 1)));
    if (nums.size() == 2 && nums[1] >= 1 && nums[1] <= 12) {
        const int ny = nums[1] == 12 ? nums[0] + 1 : nums[0], nm = nums[1] == 12 ? 1 : nums[1] + 1;
        return std::make_pair(start(daysFromCivil(nums[0], nums[1], 1)), start(daysFromCivil(ny, nm, 1)));
    }
    if (nums.size() == 3 && nums[1] >= 1 && nums[1] <= 12 && nums[2] >= 1 && nums[2] <= 31) {
        const QDate d(nums[0], nums[1], nums[2]);
        if (!d.isValid())
            return std::nullopt;
        const qint64 day = daysFromCivil(nums[0], nums[1], nums[2]);
        return std::make_pair(start(day), start(day + 1));
    }
    return std::nullopt;
}

QRegularExpression wildcard(const QString &glob)
{
    return QRegularExpression(QRegularExpression::wildcardToRegularExpression(glob, QRegularExpression::NonPathWildcardConversion),
                              QRegularExpression::CaseInsensitiveOption);
}

} // namespace

SearchClock SearchClock::system()
{
    const QDateTime now = QDateTime::currentDateTime();
    return {now.toSecsSinceEpoch(), now.offsetFromUtc()};
}

std::optional<std::pair<quint64, quint64>> SearchQuery::parseSize(const QString &value)
{
    const QString v = value.toLower();
    if (v == QLatin1String("empty"))
        return std::make_pair(quint64(0), quint64(0));
    if (v == QLatin1String("tiny"))
        return std::make_pair(quint64(1), 10 * KB);
    if (v == QLatin1String("small"))
        return std::make_pair(10 * KB + 1, 100 * KB);
    if (v == QLatin1String("medium"))
        return std::make_pair(100 * KB + 1, KB * KB);
    if (v == QLatin1String("large"))
        return std::make_pair(KB * KB + 1, 16 * KB * KB);
    if (v == QLatin1String("huge"))
        return std::make_pair(16 * KB * KB + 1, 128 * KB * KB);
    if (v == QLatin1String("gigantic"))
        return std::make_pair(128 * KB * KB + 1, std::numeric_limits<quint64>::max());
    constexpr quint64 Max = std::numeric_limits<quint64>::max();
    if (const qsizetype dots = value.indexOf(QLatin1String("..")); dots >= 0) {
        const auto a = sizeValue(value.left(dots)), b = sizeValue(value.mid(dots + 2));
        if (!a || !b)
            return std::nullopt;
        return std::make_pair(*a, *b);
    }
    if (value.startsWith(QLatin1String(">="))) {
        const auto a = sizeValue(value.mid(2));
        return a ? std::optional(std::make_pair(*a, Max)) : std::nullopt;
    }
    if (value.startsWith(QLatin1String("<="))) {
        const auto a = sizeValue(value.mid(2));
        return a ? std::optional(std::make_pair(quint64(0), *a)) : std::nullopt;
    }
    if (value.startsWith(QLatin1Char('>'))) {
        const auto a = sizeValue(value.mid(1));
        return a ? std::optional(std::make_pair(*a == Max ? Max : *a + 1, Max)) : std::nullopt;
    }
    if (value.startsWith(QLatin1Char('<'))) {
        const auto a = sizeValue(value.mid(1));
        if (!a || *a == 0)
            return std::nullopt;
        return std::make_pair(quint64(0), *a - 1);
    }
    const auto a = sizeValue(value.startsWith(QLatin1Char('=')) ? value.mid(1) : value);
    return a ? std::optional(std::make_pair(*a, *a)) : std::nullopt;
}

std::optional<std::pair<qint64, qint64>> SearchQuery::parseDate(const QString &value, const SearchClock &clock)
{
    constexpr qint64 Min = std::numeric_limits<qint64>::min(), Max = std::numeric_limits<qint64>::max();
    if (const qsizetype dots = value.indexOf(QLatin1String("..")); dots >= 0) {
        const auto a = dateSpan(value.left(dots), clock), b = dateSpan(value.mid(dots + 2), clock);
        if (!a || !b)
            return std::nullopt;
        return std::make_pair(a->first, b->second);
    }
    if (value.startsWith(QLatin1String(">="))) {
        const auto a = dateSpan(value.mid(2), clock);
        return a ? std::optional(std::make_pair(a->first, Max)) : std::nullopt;
    }
    if (value.startsWith(QLatin1String("<="))) {
        const auto a = dateSpan(value.mid(2), clock);
        return a ? std::optional(std::make_pair(Min, a->second)) : std::nullopt;
    }
    if (value.startsWith(QLatin1Char('>'))) {
        const auto a = dateSpan(value.mid(1), clock);
        return a ? std::optional(std::make_pair(a->second, Max)) : std::nullopt;
    }
    if (value.startsWith(QLatin1Char('<'))) {
        const auto a = dateSpan(value.mid(1), clock);
        return a ? std::optional(std::make_pair(Min, a->first)) : std::nullopt;
    }
    return dateSpan(value.startsWith(QLatin1Char('=')) ? value.mid(1) : value, clock);
}

SearchQuery SearchQuery::parse(const QString &input, const SearchClock &clock)
{
    SearchQuery q;
    for (const QString &token : tokens(input))
        if (!q.applyFilter(token, clock))
            q.m_terms.append(QString(token).remove(QLatin1Char('"')));
    q.m_terms.removeAll(QString());
    // a size only makes sense for files (index_query.rs:306)
    if (q.m_size && q.m_kind == Kind::Any)
        q.m_kind = Kind::File;
    return q;
}

bool SearchQuery::applyFilter(const QString &token, const SearchClock &clock)
{
    if (token.startsWith(QLatin1String("*.")) && token.size() > 2) {
        const QString ext = token.mid(2);
        if (!ext.contains(QRegularExpression(QStringLiteral("[*?./\\\\]")))) {
            m_ext.append(ext.toLower());
            return true;
        }
    }
    if (hasWildcard(token) && !token.contains(QRegularExpression(QStringLiteral("[:\\\\/\"]")))) {
        m_globs.append(wildcard(token));
        return true;
    }
    const qsizetype colon = token.indexOf(QLatin1Char(':'));
    if (colon < 0)
        return false;
    const QString key = token.left(colon).toLower(), value = token.mid(colon + 1);
    if (key == QLatin1String("ext") && !value.isEmpty()) {
        for (QString e : value.split(QRegularExpression(QStringLiteral("[;,]")), Qt::SkipEmptyParts)) {
            while (e.startsWith(QLatin1Char('.')))
                e.remove(0, 1);
            if (!e.isEmpty())
                m_ext.append(e.toLower());
        }
        return true;
    }
    if (key == QLatin1String("size")) {
        m_size = parseSize(value);
        return m_size.has_value();
    }
    if (key == QLatin1String("dm") || key == QLatin1String("datemodified")) {
        const auto r = parseDate(value, clock);
        if (!r)
            return false;
        m_modified = r;
        return true;
    }
    if (key == QLatin1String("file") && value.isEmpty()) {
        m_kind = Kind::File;
        return true;
    }
    if (key == QLatin1String("folder") && value.isEmpty()) {
        m_kind = Kind::Folder;
        return true;
    }
    if (key == QLatin1String("type") && !value.isEmpty()) {
        QList<Type> types;
        for (const QString &t : value.split(QRegularExpression(QStringLiteral("[;,]")), Qt::SkipEmptyParts)) {
            const auto ty = parseType(t.toLower());
            if (!ty)
                return false;
            types.append(*ty);
        }
        if (types.isEmpty())
            return false;
        m_types += types;
        return true;
    }
    return false;
}

bool SearchQuery::hasFilters() const
{
    return !m_ext.isEmpty() || m_size || m_modified || m_kind != Kind::Any || !m_types.isEmpty() || !m_globs.isEmpty();
}

bool SearchQuery::nameMatches(const QString &name) const
{
    auto all = [this](const QString &text) {
        for (const QString &t : m_terms)
            if (!text.contains(t, Qt::CaseInsensitive))
                return false;
        return true;
    };
    if (all(name))
        return true;
    // a Chinese name also matches when one of its pinyin spellings has every term (Arke core/src/pinyin.rs:284
    // `name_score`, search.rs:615); other names are spelled no further
    if (m_terms.isEmpty() || !pinyin::hasHan(name))
        return false;
    const QStringList spelled = pinyin::spellings(name);
    return std::any_of(spelled.cbegin(), spelled.cend(), all);
}

namespace {

bool isShortAscii(const QString &term)
{
    if (term.size() > 2)
        return false;
    return std::all_of(term.cbegin(), term.cend(), [](QChar c) { return c.unicode() < 0x80; });
}

// the term's characters in order somewhere in `text`, case ignored (nucleo's fuzzy match, without its score)
bool inOrder(const QString &text, const QString &term)
{
    qsizetype at = 0;
    for (QChar c : term) {
        const QChar folded = c.toCaseFolded();
        while (at < text.size() && text.at(at).toCaseFolded() != folded)
            ++at;
        if (at == text.size())
            return false;
        ++at;
    }
    return true;
}

} // namespace

bool SearchQuery::hasSimilar() const
{
    return std::any_of(m_terms.cbegin(), m_terms.cend(), [](const QString &t) { return !isShortAscii(t); });
}

bool SearchQuery::similarMatches(const QString &name) const
{
    if (!hasSimilar() || nameMatches(name))
        return false;
    auto fuzzy = [this](const QString &text) {
        for (const QString &t : m_terms)
            if (isShortAscii(t) ? !text.contains(t, Qt::CaseInsensitive) : !inOrder(text, t))
                return false;
        return true;
    };
    if (fuzzy(name))
        return true;
    if (!pinyin::hasHan(name))
        return false;
    const QStringList spelled = pinyin::spellings(name);
    return std::any_of(spelled.cbegin(), spelled.cend(), fuzzy);
}

bool SearchQuery::accepts(const QString &name, bool isDir, qint64 size, qint64 modified) const
{
    if ((m_kind == Kind::File && isDir) || (m_kind == Kind::Folder && !isDir))
        return false;
    for (const QRegularExpression &g : m_globs)
        if (!g.match(name).hasMatch())
            return false;
    if (!m_ext.isEmpty()) {
        const qsizetype at = name.lastIndexOf(QLatin1Char('.'));
        if (isDir || at <= 0)
            return false;
        if (!m_ext.contains(name.mid(at + 1).toLower()))
            return false;
    }
    if (m_size && (size < 0 || quint64(size) < m_size->first || quint64(size) > m_size->second))
        return false;
    if (m_modified && (modified == 0 || modified < m_modified->first || modified >= m_modified->second))
        return false;
    if (!m_types.isEmpty()) {
        bool any = false;
        for (Type t : m_types) {
            if (t == Type::Folder || isDir) {
                any = any || (t == Type::Folder && isDir);
                continue;
            }
            const qsizetype at = name.lastIndexOf(QLatin1Char('.'));
            bool known = false;
            const Type of = at > 0 ? typeOfExtension(name.mid(at + 1).toLower(), &known) : Type::Folder;
            any = any || (known && of == t);
        }
        if (!any)
            return false;
    }
    return true;
}

} // namespace erabu
