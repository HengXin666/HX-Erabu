// hx-pick's kdialog filter parsing and the typed results the portal answers with
#include "DBusPlain.h"
#include "PickCli.h"
#include "PortalService.h"

#include <QDBusMetaType>
#include <QTest>

using namespace erabu;

class TstApp : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { registerDBusTypes(); }

    void kdialogFilters()
    {
        const QList<FileFilter> f = parseKdialogFilter(QStringLiteral("*.png *.jpg|Images\n*|All files"));
        QCOMPARE(f.size(), 2);
        QCOMPARE(f[0].name, QStringLiteral("Images"));
        QCOMPARE(f[0].patterns.size(), 2);
        QCOMPARE(f[1].patterns[0].value, QStringLiteral("*"));
        const QList<FileFilter> q = parseKdialogFilter(QStringLiteral("C++ (*.cpp *.h)"));
        QCOMPARE(q[0].name, QStringLiteral("C++"));
        QCOMPARE(q[0].patterns.size(), 2);
        const QList<FileFilter> m = parseKdialogFilter(QStringLiteral("image/png text/plain"));
        QCOMPARE(m[0].patterns[0].kind, FilterPattern::Mime);
        QCOMPARE(m[0].patterns[1].value, QStringLiteral("text/plain"));
        QVERIFY(parseKdialogFilter(QString()).isEmpty());
    }

    void resultsCarryTypedValues()
    {
        PickRequest req;
        req.mode = PickMode::Save;
        FileFilter png;
        png.name = QStringLiteral("PNG");
        png.patterns.append({FilterPattern::Glob, QStringLiteral("*.png")});
        req.filters.append(png);
        PickResult res;
        res.uris = {QStringLiteral("file:///tmp/a.png")};
        res.filter = 0;
        res.choices = {{QStringLiteral("meta"), QStringLiteral("true")}};
        const QVariantMap m = resultsToPortal(req, res);
        QCOMPARE(m.value(QStringLiteral("uris")).toStringList(), res.uris);
        QCOMPARE(m.value(QStringLiteral("current_filter")).value<DBusFilter>().name, QStringLiteral("PNG"));
        QCOMPARE(m.value(QStringLiteral("choices")).value<QList<DBusChoice>>().size(), 1);
        QVERIFY(m.value(QStringLiteral("writable")).toBool());
        QCOMPARE(QDBusMetaType::typeToSignature(m.value(QStringLiteral("current_filter")).metaType()), "(sa(us))");
        QCOMPARE(QDBusMetaType::typeToSignature(m.value(QStringLiteral("choices")).metaType()), "a(ss)");
    }
};

QTEST_GUILESS_MAIN(TstApp)
#include "tst_app.moc"
