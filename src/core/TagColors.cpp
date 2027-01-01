#include "TagColors.h"

#include <QFile>

#include <algorithm>

#include <sys/types.h>
#include <sys/xattr.h>

namespace erabu {

const QStringList &TagColors::set()
{
    static const QStringList colors = {QStringLiteral("red"),  QStringLiteral("orange"), QStringLiteral("yellow"),
                                       QStringLiteral("green"), QStringLiteral("teal"),  QStringLiteral("blue"),
                                       QStringLiteral("purple"), QStringLiteral("gray")};
    return colors;
}

TagColors::TagColors(QObject *parent) : QObject(parent) {}

QString TagColors::cleanName(const QString &name)
{
    QString words;
    words.reserve(name.size());
    for (const QChar c : name)
        words += (c == u',' || c == u'"' || c.category() == QChar::Other_Control) ? QChar(u' ') : c;
    return words.simplified().left(64); // NAME_MAX (tags.rs)
}

QStringList TagColors::parseNames(const QByteArray &attribute)
{
    // tags.rs:224-245 read_mark_names and cleaned: names separated by commas, each once
    QStringList out;
    for (const QByteArray &part : attribute.split(',')) {
        const QString n = cleanName(QString::fromUtf8(part));
        if (n.isEmpty())
            continue;
        bool seen = false;
        for (const QString &o : out)
            seen = seen || o.compare(n, Qt::CaseInsensitive) == 0;
        if (!seen)
            out << n;
    }
    return out;
}

QStringList TagColors::readNames(const QString &path)
{
    // platform/linux/tag_mark.rs: the `user.xdg.tags` attribute of the item itself, not of a link's target
    const QByteArray p = QFile::encodeName(path);
    char buf[1024];
    const ssize_t n = lgetxattr(p.constData(), "user.xdg.tags", buf, sizeof buf);
    if (n <= 0)
        return {};
    return parseNames(QByteArray(buf, int(n)));
}

QString TagColors::colorOf(const QString &name)
{
    const QString key = name.toLower();
    if (const auto it = m_colors.constFind(key); it != m_colors.cend())
        return *it;
    // tags.rs:173-180 next_color: the color of the set the fewest tags have, the earliest of those
    QString best = set().first();
    qsizetype fewest = -1;
    for (const QString &c : set()) {
        const qsizetype n = std::count(m_colors.cbegin(), m_colors.cend(), c);
        if (fewest < 0 || n < fewest) {
            fewest = n;
            best = c;
        }
    }
    m_colors.insert(key, best);
    m_names.insert(key, name);
    emit changed();
    return best;
}

void TagColors::setColor(const QString &name, const QString &color)
{
    const QString key = name.toLower();
    if (m_colors.value(key) == color)
        return;
    m_colors.insert(key, color);
    if (!m_names.contains(key))
        m_names.insert(key, name);
    emit changed();
}

QJsonObject TagColors::toJson() const
{
    QJsonObject o;
    for (auto it = m_colors.cbegin(); it != m_colors.cend(); ++it)
        o.insert(m_names.value(it.key(), it.key()), it.value());
    return o;
}

void TagColors::fromJson(const QJsonObject &o)
{
    m_colors.clear();
    m_names.clear();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QString c = it.value().toString();
        if (!set().contains(c) && !(c.startsWith(u'#') && c.size() == 7))
            continue;
        m_colors.insert(it.key().toLower(), c);
        m_names.insert(it.key().toLower(), it.key());
    }
}

} // namespace erabu
