// LookMath against Arke's theme.rs rules, and qml/Look.qml built on it offscreen: inputs in, tokens out
#include "LookMath.h"

#include <HxUi/HxUi.h>

#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTest>

using namespace erabu;

namespace {

// ACCENT_PRESETS (theme.rs:1099-1109) and Arke orange
const QStringList kPresets{QStringLiteral("#0078d4"), QStringLiteral("#5b5fc7"), QStringLiteral("#8e4ec6"),
                           QStringLiteral("#d6338a"), QStringLiteral("#d13438"), QStringLiteral("#c27c0e"),
                           QStringLiteral("#2e8b3a"), QStringLiteral("#0e8a8a"), QStringLiteral("#69797e"),
                           QStringLiteral("#ffeb3b"), QStringLiteral("#111111")};

QColor col(const QVariantMap &m, const char *key) { return m.value(QLatin1String(key)).value<QColor>(); }

} // namespace

class TstLook : public QObject
{
    Q_OBJECT
private slots:
    void defaultsAreArkes()
    {
        const QVariantMap light = LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("none"));
        QCOMPARE(col(light, "signal").name(), QStringLiteral("#c2410c"));
        QCOMPARE(col(light, "paper").name(), QStringLiteral("#fbfbfb"));
        QCOMPARE(col(light, "frame").name(), QStringLiteral("#f3f3f3"));
        QCOMPARE(col(light, "text").name(), QStringLiteral("#1b1b1b"));
        QCOMPARE(col(light, "textMuted").alphaF(), 0.78f);
        const QVariantMap dark = LookMath::resolve(true, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("none"));
        QCOMPARE(col(dark, "signal").name(), QStringLiteral("#fb923c"));
        QCOMPARE(col(dark, "paper").name(), QStringLiteral("#18191b"));
        // the dark theme's active item is lifted toward the ink (here_fill, HERE_LIFT_DARK): #18191b -> about #252628
        QVERIFY(LookMath::luminance(col(dark, "hereFill")) > LookMath::luminance(col(dark, "paper")));
        const QVariantMap gray = LookMath::resolve(true, QStringLiteral("gray"), QStringLiteral("arke"), QStringLiteral("none"));
        QCOMPARE(col(gray, "paper").name(), QStringLiteral("#272727"));
        QCOMPARE(col(gray, "text").name(), QStringLiteral("#f3f3f3"));
        const QVariantMap pure = LookMath::resolve(true, QStringLiteral("pure"), QStringLiteral("arke"), QStringLiteral("none"));
        QCOMPARE(col(pure, "paper").name(), QStringLiteral("#000000"));
        QVERIFY(pure.value(QStringLiteral("framePaper")).toBool()); // pure black: the frame is the paper's colour
    }

    // accent_for: any colour comes out at 4.5:1 on the paper and the frame, and so does the ink on it
    void accentsStayLegible()
    {
        for (const QString &style : {QStringLiteral("light"), QStringLiteral("black"), QStringLiteral("gray"), QStringLiteral("pure")}) {
            const bool dark = style != QLatin1String("light");
            for (const QString &hex : kPresets) {
                const QVariantMap m = LookMath::resolve(dark, dark ? style : QStringLiteral("black"), hex, QStringLiteral("none"));
                const QColor s = col(m, "signal"), on = col(m, "onSignal");
                QVERIFY2(LookMath::contrast(s, col(m, "paper")) >= 4.49, qPrintable(style + u' ' + hex));
                QVERIFY2(LookMath::contrast(s, col(m, "ground")) >= 4.49, qPrintable(style + u' ' + hex));
                QVERIFY2(LookMath::contrast(on, s) >= 4.49, qPrintable(style + u' ' + hex));
                // hue is kept (only lightness moves) for a chromatic colour
                if (LookMath::toOklch(QColor(hex)).c > 0.05)
                    QVERIFY2(std::abs(LookMath::toOklch(s).h - LookMath::toOklch(QColor(hex)).h) < 6.0, qPrintable(hex));
            }
        }
        // a legible colour is left as it is
        QCOMPARE(LookMath::accentFor(QColor(QStringLiteral("#5b5fc7")), QStringLiteral("light")).first.name(), QStringLiteral("#5b5fc7"));
    }

    // wash_strength: a dark accent washes the selection as visibly as Arke orange
    void washesMatchArkeOrange()
    {
        const QColor surface(QStringLiteral("#fbfbfb"));
        const QVariantMap orange = LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("none"));
        const QVariantMap blue = LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("#0078d4"), QStringLiteral("none"));
        const double a = LookMath::contrast(col(orange, "listSelection"), surface);
        const double b = LookMath::contrast(col(blue, "listSelection"), surface);
        QVERIFY2(std::abs(a - b) < 0.02, qPrintable(QString::number(a) + u' ' + QString::number(b)));
    }

    void tints()
    {
        const QVariantMap plain = LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("none"));
        const QVariantMap t = LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("#2e8b3a"));
        const auto frame = LookMath::toOklch(col(t, "frame")), ground = LookMath::toOklch(col(plain, "frame"));
        QVERIFY(std::abs(frame.l - ground.l) < 0.005); // the ground's lightness: text contrast unchanged
        QVERIFY(frame.c <= 0.0351 && frame.c > 0.01);
        QVERIFY(LookMath::toOklch(col(t, "paper")).c <= 0.0161); // the paper gets half
        // accent follows the accent, Arke orange by default
        const QVariantMap a = LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("accent"));
        QVERIFY(std::abs(LookMath::toOklch(col(a, "frame")).h - LookMath::toOklch(QColor(QStringLiteral("#c2410c"))).h) < 3.0);
        // paper: the frame in the list's colour; white: opaque white paper in the light theme only
        const QVariantMap paper = LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("paper"));
        QCOMPARE(col(paper, "frame"), col(paper, "paper"));
        QCOMPARE(col(LookMath::resolve(false, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("white")), "paper").name(), QStringLiteral("#ffffff"));
        QCOMPARE(col(LookMath::resolve(true, QStringLiteral("black"), QStringLiteral("arke"), QStringLiteral("white")), "paper").name(), QStringLiteral("#18191b"));
        // pure black is never tinted
        QCOMPARE(col(LookMath::resolve(true, QStringLiteral("pure"), QStringLiteral("arke"), QStringLiteral("#2e8b3a")), "paper").name(), QStringLiteral("#000000"));
    }

    void hex()
    {
        QCOMPARE(LookMath::parseHex(QStringLiteral("#ABC")), QStringLiteral("#aabbcc"));
        QCOMPARE(LookMath::parseHex(QStringLiteral(" 0078D4 ")), QStringLiteral("#0078d4"));
        QCOMPARE(LookMath::parseHex(QStringLiteral("12345")), QString());
        QCOMPARE(LookMath::parseHex(QStringLiteral("arke")), QString());
        QVERIFY(QColor(LookMath::accentFromHue(250)).isValid());
    }

    // Look.qml itself: the inputs reach the tokens and HX-UI's Theme
    void lookQml()
    {
        QFile f(QStringLiteral(ERABU_QML_DIR "/Look.qml"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QByteArray src = f.readAll();
        src.replace("pragma Singleton\n", "");
        src.replace("import HxUi\n", "import HxUi\nimport LookTest\n");
        LookMath math;
        // its own module and file name: the engine must not take it for the app module's Look
        qmlRegisterSingletonInstance("LookTest", 1, 0, "LookMath", &math);
        QQmlEngine engine;
        QQmlComponent c(&engine);
        c.setData(src, QUrl(QStringLiteral("qrc:/LookUnderTest.qml")));
        std::unique_ptr<QObject> look(c.create());
        QVERIFY2(look, qPrintable(c.errorString()));
        look->setProperty("themeMode", QStringLiteral("light"));
        QCOMPARE(look->property("signal").value<QColor>().name(), QStringLiteral("#c2410c"));
        QCOMPARE(look->property("hRow").toInt(), 32);
        QCOMPARE(look->property("s8").toInt(), 8);
        QCOMPARE(look->property("fs14").toInt(), 14);
        look->setProperty("accent", QStringLiteral("#0078d4"));
        QCOMPARE(look->property("signal").value<QColor>().name(), QStringLiteral("#0078d4"));
        look->setProperty("density", QStringLiteral("compact"));
        QCOMPARE(look->property("hRow").toInt(), 21); // h_row_compact
        QCOMPARE(look->property("rPaper").toInt(), 6);
        look->setProperty("uiScale", 125);
        QCOMPARE(look->property("s8").toInt(), 10);
        look->setProperty("uiScale", 100);
        look->setProperty("textSize", 150);
        QCOMPARE(look->property("fs14").toInt(), 21);
        QVERIFY(look->property("hCtl").toInt() > 32); // controls grow with the text
        look->setProperty("themeMode", QStringLiteral("dark"));
        QCOMPARE(look->property("paper").value<QColor>().name(), QStringLiteral("#18191b"));
        QObject *theme = engine.singletonInstance<QObject *>(QStringLiteral("HxUi"), QStringLiteral("Theme"));
        QVERIFY(theme);
        QCOMPARE(theme->property("mode").toString(), QStringLiteral("dark"));
        QCOMPARE(theme->property("brandOverride").value<QColor>(), look->property("signal").value<QColor>());
    }
};

QTEST_MAIN(TstLook)
#include "tst_look.moc"
