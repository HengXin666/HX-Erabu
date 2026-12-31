#include "NaturalSort.h"

namespace erabu {

namespace {

// Arke's natural_cmp (crates/core/src/sort.rs:1023-1076) ranks ASCII spaces and symbols before digits before
// letters and the rest ("_notes" before "01 notes"). The key keeps that in plain UTF-16 order: the ASCII
// symbols are moved below the digit-run marker in their own order, letters and non-ASCII stay above it
constexpr char16_t kDigitRun = 0x42;

char16_t symbolRank(char16_t c)
{
    if (c < 0x30)
        return c; // controls, space, ! " # ... /
    if (c <= 0x40)
        return c - 0x3A + 0x30; // : ; < = > ? @
    if (c <= 0x60)
        return c - 0x5B + 0x37; // [ \ ] ^ _ `
    return c - 0x7B + 0x3D; // { | } ~ DEL
}

bool isAsciiDigit(QChar c) { return c.unicode() >= u'0' && c.unicode() <= u'9'; }

} // namespace

QString naturalSortKey(QStringView s)
{
    QString out;
    out.reserve(s.size() + 4);
    const qsizetype n = s.size();
    qsizetype i = 0;
    while (i < n) {
        if (!isAsciiDigit(s[i])) {
            const char16_t c = s[i].toCaseFolded().unicode();
            const bool symbol = c < 0x80 && !((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z'));
            out.append(QChar(symbol ? symbolRank(c) : c));
            ++i;
            continue;
        }
        const qsizetype start = i;
        qsizetype si = i;
        while (si < n && s[si] == QLatin1Char('0'))
            ++si;
        qsizetype ei = si;
        while (ei < n && isAsciiDigit(s[ei]))
            ++ei;
        // the marker, the length without leading zeros (shorter numbers first), the digits, then the run's whole
        // length: equal values with fewer leading zeros come first, decided here as Arke does, not at the end
        out.append(QChar(kDigitRun));
        out.append(QChar(char16_t(ei - si + 1)));
        out.append(s.mid(si, ei - si));
        out.append(QChar(char16_t(ei - start + 1)));
        i = ei;
    }
    return out;
}

int naturalCompare(const QString &a, const QString &b)
{
    if (const int c = naturalSortKey(a).compare(naturalSortKey(b)); c != 0)
        return c < 0 ? -1 : 1;
    const int c = a.compare(b);
    return c < 0 ? -1 : c > 0 ? 1 : 0;
}

} // namespace erabu
