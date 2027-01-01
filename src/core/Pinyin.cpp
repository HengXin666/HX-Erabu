#include "Pinyin.h"

#include <QFile>
#include <QHash>
#include <QList>

#include <algorithm>
#include <mutex>

static void initPinyinResources()
{
    Q_INIT_RESOURCE(pinyin);
}

namespace erabu::pinyin {

namespace {

constexpr char16_t kFirst = 0x4E00;
constexpr char16_t kLast = 0x9FFF;
constexpr int kMaxChoices = 4; // pinyin.rs:41 MAX_CHOICES

struct Table
{
    QStringList syllables;
    QList<quint16> first;                   // per character from kFirst: index into syllables + 1 (0: none)
    QHash<char16_t, QStringList> more;      // characters read more than one way, the most likely first
    QByteArray initials;                    // per character from kFirst: the most likely reading's first letter, uppercase (0: none)

    Table()
    {
        initPinyinResources();
        first.fill(0, kLast - kFirst + 1);
        QFile readings(QStringLiteral(":/erabu/pinyin/pinyin.txt"));
        if (readings.open(QIODevice::ReadOnly)) {
            for (const QString &line : QString::fromUtf8(readings.readAll()).split(QLatin1Char('\n'))) {
                if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                    continue;
                const qsizetype sp = line.indexOf(QLatin1Char(' '));
                if (sp <= 0)
                    continue;
                syllables.append(line.left(sp));
                const quint16 n = quint16(syllables.size());
                for (qsizetype i = sp + 1; i < line.size(); ++i) {
                    const char16_t c = line.at(i).unicode();
                    if (c >= kFirst && c <= kLast)
                        first[c - kFirst] = n;
                }
            }
        }
        QFile moreFile(QStringLiteral(":/erabu/pinyin/pinyin-more.txt"));
        if (moreFile.open(QIODevice::ReadOnly)) {
            for (const QString &line : QString::fromUtf8(moreFile.readAll()).split(QLatin1Char('\n'))) {
                if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                    continue;
                QStringList words = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (words.size() < 2 || words.first().size() != 1)
                    continue;
                const char16_t c = words.takeFirst().at(0).unicode();
                if (c >= kFirst && c <= kLast)
                    more.insert(c, words);
            }
        }
        initials.fill('\0', kLast - kFirst + 1);
        for (char16_t c = kFirst; c <= kLast; ++c) {
            const QStringList r = this->readings(QChar(c));
            if (!r.isEmpty() && !r.first().isEmpty())
                initials[c - kFirst] = char(r.first().at(0).toUpper().toLatin1());
        }
    }

    QStringList readings(QChar ch) const
    {
        const char16_t c = ch.unicode();
        if (c < kFirst || c > kLast)
            return {};
        if (const auto it = more.constFind(c); it != more.cend())
            return *it;
        const quint16 n = first.at(c - kFirst);
        return n ? QStringList{syllables.at(n - 1)} : QStringList{};
    }
};

const Table &table()
{
    static const Table t;
    return t;
}

bool covered(QChar c)
{
    return c.unicode() >= kFirst && c.unicode() <= kLast;
}

// which reading each character takes in each spelling (0: the most likely), pinyin.rs:221 `choices`
QList<QList<int>> choices(const QList<QStringList> &readings)
{
    QList<int> several;
    for (int i = 0; i < readings.size(); ++i)
        if (readings.at(i).size() > 1)
            several.append(i);
    const QList<int> likely(readings.size(), 0);
    auto with = [&](std::initializer_list<std::pair<int, int>> picks) {
        QList<int> c = likely;
        for (const auto &[at, k] : picks)
            c[at] = k;
        return c;
    };
    QList<QList<int>> out{likely};
    if (several.size() == 1) {
        const int one = several.first();
        for (int k = 1; k < readings.at(one).size(); ++k)
            out.append(with({{one, k}}));
    } else if (several.size() == 2) {
        const int a = several.at(0), b = several.at(1);
        out.append(with({{a, 1}, {b, 0}}));
        out.append(with({{a, 0}, {b, 1}}));
        out.append(with({{a, 1}, {b, 1}}));
    } else if (several.size() > 2) {
        for (int i = 0; i < std::min<int>(several.size(), kMaxChoices - 1); ++i)
            out.append(with({{several.at(i), 1}}));
    }
    if (out.size() > kMaxChoices)
        out.resize(kMaxChoices);
    return out;
}

} // namespace

bool hasHan(const QString &name)
{
    return std::any_of(name.cbegin(), name.cend(), covered);
}

QStringList spellings(const QString &name)
{
    if (!hasHan(name))
        return {};
    const Table &t = table();
    QList<QStringList> readings;
    readings.reserve(name.size());
    bool any = false;
    for (QChar c : name) {
        readings.append(t.readings(c));
        any = any || !readings.constLast().isEmpty();
    }
    if (!any)
        return {};
    QStringList out;
    for (const QList<int> &choice : choices(readings)) {
        for (bool initials : {false, true}) {
            QString text;
            text.reserve(name.size() * 3);
            for (int i = 0; i < name.size(); ++i) {
                const QStringList &r = readings.at(i);
                const int k = choice.value(i, 0);
                if (k < r.size())
                    text += initials ? r.at(k).left(1) : r.at(k);
                else
                    text += name.at(i);
            }
            if (!out.contains(text)) {
                out.append(text);
                if (out.size() == maxSpellings)
                    return out;
            }
        }
    }
    return out;
}

QChar initial(QChar c)
{
    if (!covered(c))
        return {};
    const char l = table().initials.at(c.unicode() - kFirst);
    return l ? QChar(QLatin1Char(l)) : QChar();
}

} // namespace erabu::pinyin
