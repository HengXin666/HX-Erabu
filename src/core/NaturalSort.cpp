#include "NaturalSort.h"

namespace erabu {

QString naturalSortKey(QStringView s)
{
    QString out;
    out.reserve(s.size() + 4);
    const qsizetype n = s.size();
    qsizetype i = 0;
    while (i < n) {
        if (!s[i].isDigit()) {
            out.append(s[i].toCaseFolded());
            ++i;
            continue;
        }
        qsizetype si = i;
        while (si < n && s[si] == QLatin1Char('0'))
            ++si;
        qsizetype ei = si;
        while (ei < n && s[ei].isDigit())
            ++ei;
        // the marker is the digit '0', which never appears as a plain character here, so a digit run still sorts
        // against letters and punctuation the way a digit does; the length unit puts shorter numbers first
        out.append(QLatin1Char('0'));
        out.append(QChar(char16_t(ei - si + 1)));
        out.append(s.mid(si, ei - si));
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
