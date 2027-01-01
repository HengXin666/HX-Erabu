// ListOps: the marquee's selection and the rows a box reaches, flat and grouped
#include "ListOps.h"

#include <QTest>

using namespace erabu;

namespace {

QVariantList v(std::initializer_list<int> rows)
{
    QVariantList out;
    for (int r : rows)
        out << r;
    return out;
}

} // namespace

class TstListOps : public QObject
{
    Q_OBJECT
private slots:
    void marquee()
    {
        // plain: the box's rows; with Ctrl kept: the old ones too, each once, sorted
        QCOMPARE(ListOps::marqueeSelection({}, v({3, 1, 2}), false), v({1, 2, 3}));
        QCOMPARE(ListOps::marqueeSelection(v({5, 2}), v({2, 3}), false), v({2, 3, 5}));
        // Ctrl toggles: rows in the box flip, a row it leaves goes back to how it was
        QCOMPARE(ListOps::marqueeSelection(v({1, 2}), v({2, 3}), true), v({1, 3}));
        QCOMPARE(ListOps::marqueeSelection(v({1, 2}), {}, true), v({1, 2}));
    }

    void lines()
    {
        QCOMPARE(ListOps::linesBetween(0, 0, 32, 10), v({0}));
        QCOMPARE(ListOps::linesBetween(40, 100, 32, 10), v({1, 2, 3}));
        QCOMPARE(ListOps::linesBetween(40, 10000, 32, 5), v({1, 2, 3, 4}));
        QCOMPARE(ListOps::linesBetween(-50, -1, 32, 5), QVariantList());
        QCOMPARE(ListOps::linesBetween(0, 100, 32, 0), QVariantList());
    }

    void grouped()
    {
        const QVariantList groups{QStringLiteral("a"), QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("b"), QStringLiteral("b")};
        // a heading (10) before each group: a at 10, 42; b's heading at 74, rows at 84, 116, 148
        const QVariantList tops = ListOps::rowTops(groups, 32, 10);
        QCOMPARE(tops, (QVariantList{10.0, 42.0, 84.0, 116.0, 148.0}));
        QCOMPARE(ListOps::rowsBetween(tops, 32, 0, 5), QVariantList()); // only the heading
        QCOMPARE(ListOps::rowsBetween(tops, 32, 50, 90), v({1, 2}));
        // a folded group has no lines; the next heading moves up
        const QVariantList folded = ListOps::rowTops(groups, 32, 10, {QStringLiteral("a")});
        QCOMPARE(folded, (QVariantList{-1.0, -1.0, 20.0, 52.0, 84.0}));
        QCOMPARE(ListOps::rowsBetween(folded, 32, 0, 30), v({2}));
        QCOMPARE(ListOps::groupRows(groups, 3), v({2, 3, 4}));
        QCOMPARE(ListOps::groupRows(groups, 0), v({0, 1}));
        QCOMPARE(ListOps::groupRows(groups, 9), QVariantList());
    }
};

QTEST_GUILESS_MAIN(TstListOps)
#include "tst_listops.moc"
