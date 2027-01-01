// ListColumns: the Details view's columns as Arke keeps them (shown, order, widths, a zip's own, per folder JSON)
#include "ListColumns.h"

#include <QSignalSpy>
#include <QTest>

using namespace erabu;

namespace {

QStringList keys(const ListColumns &c)
{
    QStringList out;
    for (const QVariant &v : c.columns())
        out << v.toMap().value(QStringLiteral("key")).toString();
    return out;
}

} // namespace

class TstListColumns : public QObject
{
    Q_OBJECT
private slots:
    void defaults()
    {
        ListColumns c;
        QCOMPARE(keys(c), (QStringList{QStringLiteral("modified"), QStringLiteral("type"), QStringLiteral("size")}));
        QCOMPARE(ListColumns::defaultOrder().last(), QStringLiteral("size"));
        QVERIFY(c.orderIsDefault());
        QCOMPARE(c.nameWidth(), 0);
        QCOMPARE(c.width(QStringLiteral("size")), 84);
        // every switchable column in the header's menu, Name and a zip's own not among them
        QStringList menu;
        for (const QVariant &v : c.switchable())
            menu << v.toMap().value(QStringLiteral("key")).toString();
        QVERIFY(!menu.contains(QStringLiteral("name")));
        QVERIFY(!menu.contains(QStringLiteral("packed")));
        QVERIFY(menu.contains(QStringLiteral("extension")));
    }

    void toggleMoveReset()
    {
        ListColumns c;
        QSignalSpy edited(&c, &ListColumns::edited);
        c.toggle(QStringLiteral("extension"));
        QVERIFY(keys(c).contains(QStringLiteral("extension")));
        c.toggle(QStringLiteral("type"));
        QVERIFY(!keys(c).contains(QStringLiteral("type")));
        c.toggle(QStringLiteral("name")); // not switchable
        QCOMPARE(edited.count(), 2);

        c.move(QStringLiteral("size"), QStringLiteral("modified"));
        QCOMPARE(keys(c).first(), QStringLiteral("size"));
        QVERIFY(!c.orderIsDefault());
        QCOMPARE(c.dropSide(QStringLiteral("size"), QStringLiteral("size")), 0);
        QCOMPARE(c.dropSide(QStringLiteral("size"), QStringLiteral("name")), 1);
        QCOMPARE(c.dropSide(QStringLiteral("modified"), QStringLiteral("size")), -1);
        c.resetOrder();
        QVERIFY(c.orderIsDefault());
        QCOMPARE(keys(c).last(), QStringLiteral("size"));
    }

    void widthsClamp()
    {
        ListColumns c;
        c.setWidth(QStringLiteral("size"), 10);
        QCOMPARE(c.width(QStringLiteral("size")), 56);
        c.setWidth(QStringLiteral("size"), 5000);
        QCOMPARE(c.width(QStringLiteral("size")), 480);
        c.setWidth(QStringLiteral("size"), -1);
        QCOMPARE(c.width(QStringLiteral("size")), 84);
        QSignalSpy edited(&c, &ListColumns::edited);
        c.setWidths({{QStringLiteral("name"), 300}, {QStringLiteral("type"), 100}});
        QCOMPARE(edited.count(), 1);
        QCOMPARE(c.nameWidth(), 300);
        QCOMPARE(c.width(QStringLiteral("type")), 100);
    }

    void archiveAndJson()
    {
        ListColumns c;
        c.setArchive(true);
        QCOMPARE(keys(c).mid(keys(c).size() - 2), (QStringList{QStringLiteral("packed"), QStringLiteral("ratio")}));
        c.setArchive(false);
        c.toggle(QStringLiteral("created"));
        c.setWidth(QStringLiteral("created"), 200);
        c.move(QStringLiteral("size"), QStringLiteral("modified"));
        ListColumns d;
        d.fromJson(c.toJson());
        QCOMPARE(keys(d), keys(c));
        QCOMPARE(d.width(QStringLiteral("created")), 200);
        d.fromJson({});
        QCOMPARE(keys(d), keys(ListColumns()));
    }
};

QTEST_GUILESS_MAIN(TstListColumns)
#include "tst_listcolumns.moc"
