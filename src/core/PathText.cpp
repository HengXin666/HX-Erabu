#include "PathText.h"

#include <QStringList>

#include <algorithm>

namespace erabu {

int textColumns(const QString &text)
{
    int n = 0;
    for (const char32_t c : text.toUcs4())
        n += c >= 0x2E80 ? 2 : 1;
    return n;
}

QString shortenMiddle(const QString &name, int max)
{
    const QList<uint> chars = name.toUcs4();
    if (chars.size() <= max || max < 3)
        return name;
    const int tail = (max - 1) / 3;
    const int head = max - 1 - tail;
    QString out = QString::fromUcs4(reinterpret_cast<const char32_t *>(chars.constData()), head);
    out += QChar(0x2026);
    out += QString::fromUcs4(reinterpret_cast<const char32_t *>(chars.constData() + chars.size() - tail), tail);
    return out;
}

QString elidePath(const QString &text, int max)
{
    if (textColumns(text) <= max)
        return {};
    const QChar sep = text.contains(QLatin1Char('\\')) ? QLatin1Char('\\') : QLatin1Char('/');
    QString trimmed = text;
    while (trimmed.endsWith(sep))
        trimmed.chop(1);
    const QStringList parts = trimmed.split(sep);
    // a root (C:, \\server, /home): the empty parts before the first name and that name
    const qsizetype first = std::find_if(parts.cbegin(), parts.cend(), [](const QString &p) { return !p.isEmpty(); })
                            - parts.cbegin() + 1;
    if (parts.size() < first + 2)
        return shortenMiddle(text, max);
    QString head = parts.mid(0, first).join(sep);
    const int room = std::max(max - (textColumns(head) + 3), 8);
    const QString &lastPart = parts.constLast();
    const QString last = textColumns(lastPart) <= room ? lastPart : shortenMiddle(lastPart, room);
    int used = textColumns(last);
    qsizetype start = parts.size() - 1;
    // folders go back in from the end while they fit, never all of them
    while (start - 1 > first && used + textColumns(parts.at(start - 1)) < room) {
        --start;
        used += textColumns(parts.at(start)) + 1;
    }
    head += sep;
    head += QChar(0x2026);
    head += sep;
    for (qsizetype i = start; i < parts.size() - 1; ++i) {
        head += parts.at(i);
        head += sep;
    }
    head += last;
    return head;
}

} // namespace erabu
