#include "ListOps.h"

#include <QSet>

#include <algorithm>
#include <cmath>

namespace erabu {

namespace {

QVariantList sorted(QList<int> rows)
{
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    QVariantList out;
    out.reserve(rows.size());
    for (int r : rows)
        out << r;
    return out;
}

} // namespace

QVariantList ListOps::marqueeSelection(const QVariantList &base, const QVariantList &hits, bool toggle)
{
    QList<int> out;
    if (!toggle) {
        for (const QVariant &v : base)
            out << v.toInt();
        for (const QVariant &v : hits)
            out << v.toInt();
        return sorted(out);
    }
    QSet<int> inBox, before;
    for (const QVariant &v : hits)
        inBox.insert(v.toInt());
    for (const QVariant &v : base)
        before.insert(v.toInt());
    for (int r : std::as_const(before))
        if (!inBox.contains(r))
            out << r;
    for (int r : std::as_const(inBox))
        if (!before.contains(r))
            out << r;
    return sorted(out);
}

QVariantList ListOps::linesBetween(double top, double bottom, double height, int count)
{
    QVariantList out;
    if (bottom < 0 || height <= 0 || count <= 0)
        return out;
    const int first = std::max(0, int(std::floor(top / height)));
    const int last = std::min(count - 1, int(std::floor(bottom / height)));
    for (int i = first; i <= last; ++i)
        out << i;
    return out;
}

QVariantList ListOps::rowsBetween(const QVariantList &tops, double height, double top, double bottom)
{
    QVariantList out;
    if (bottom < 0)
        return out;
    for (int i = 0; i < tops.size(); ++i) {
        const double t = tops[i].toDouble();
        if (t < 0)
            continue; // a row of a folded group has no line
        if (t > bottom)
            break;
        if (t + height > top)
            out << i;
    }
    return out;
}

QVariantList ListOps::rowTops(const QVariantList &groups, double height, double headingHeight, const QStringList &collapsed)
{
    QVariantList out;
    out.reserve(groups.size());
    double y = 0;
    QString prev;
    for (int i = 0; i < groups.size(); ++i) {
        const QString g = groups[i].toString();
        if (i == 0 || g != prev)
            y += headingHeight;
        prev = g;
        if (collapsed.contains(g)) {
            out << -1.0;
            continue;
        }
        out << y;
        y += height;
    }
    return out;
}

QVariantList ListOps::groupRows(const QVariantList &groups, int row)
{
    QVariantList out;
    if (row < 0 || row >= groups.size())
        return out;
    const QVariant g = groups[row];
    int first = row, last = row;
    while (first > 0 && groups[first - 1] == g)
        --first;
    while (last + 1 < groups.size() && groups[last + 1] == g)
        ++last;
    for (int i = first; i <= last; ++i)
        out << i;
    return out;
}

} // namespace erabu
