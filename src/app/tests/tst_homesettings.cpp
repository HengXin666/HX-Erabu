// Prefs, the Settings rows, the commands and their keys, the Ctrl+T / Ctrl+Shift+P palette and Home's data, without
// the window (Arke settings.rs, settings/registry.rs, commands.rs, palette.rs, home.rs)
#include "Commands.h"
#include "HomeModel.h"
#include "PaletteModel.h"
#include "Prefs.h"
#include "SettingsModel.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

class TstHomeSettings : public QObject
{
    Q_OBJECT
private slots:
    void prefs()
    {
        QTemporaryDir dir;
        Prefs p(dir.filePath(QStringLiteral("settings.json")));
        QSignalSpy changed(&p, &Prefs::changed);
        QCOMPARE(p.get(QStringLiteral("show_hidden")).toBool(), false);
        QVERIFY(p.set(QStringLiteral("show_hidden"), true));
        QCOMPARE(p.get(QStringLiteral("show_hidden")).toBool(), true);
        QVERIFY(changed.count() >= 1);
        QCOMPARE(changed.last().first().toString(), QStringLiteral("show_hidden"));
        QVERIFY(!p.isDefault(QStringLiteral("show_hidden")));
        QVERIFY(p.changedCount() >= 1);
        const QVariant snap = p.snapshot();
        p.set(QStringLiteral("theme"), QStringLiteral("dark"));
        p.restore(snap);
        QCOMPARE(p.get(QStringLiteral("theme")).toString(), QStringLiteral("system"));
        p.reset(QStringLiteral("show_hidden"));
        QVERIFY(p.isDefault(QStringLiteral("show_hidden")));
        p.setInList(QStringLiteral("home_hidden"), QStringLiteral("drives"), true);
        QVERIFY(p.inList(QStringLiteral("home_hidden"), QStringLiteral("drives")));
        p.setInList(QStringLiteral("home_hidden"), QStringLiteral("drives"), false);
        QVERIFY(!p.inList(QStringLiteral("home_hidden"), QStringLiteral("drives")));
        // written on flush and read back by the next Prefs
        p.set(QStringLiteral("density"), QStringLiteral("compact"));
        p.flush();
        Prefs again(dir.filePath(QStringLiteral("settings.json")));
        QCOMPARE(again.get(QStringLiteral("density")).toString(), QStringLiteral("compact"));
    }

    void settingsModel()
    {
        SettingsModel m;
        const QVariantList pages = SettingsModel::pages();
        QVERIFY(!pages.isEmpty());
        for (const QVariant &pg : pages) {
            m.setPage(pg.toMap().value(QStringLiteral("id")).toString());
            for (int i = 0; i < m.rowCount(); ++i) {
                const QVariantMap r = m.rowAt(i);
                QVERIFY(!r.value(QStringLiteral("title")).toString().isEmpty());
                QCOMPARE(m.indexOfKey(r.value(QStringLiteral("key")).toString()), i);
            }
        }
        m.setQuery(QStringLiteral("主题"));
        QVERIFY(m.rowCount() > 0);
        m.setQuery(QStringLiteral("zzzzqqqq-nothing"));
        QCOMPARE(m.rowCount(), 0);
    }

    void commands()
    {
        QTemporaryDir dir;
        Prefs p(dir.filePath(QStringLiteral("settings.json")));
        Commands c(&p);
        // the window says which commands it carries out (CommandKeys.handlers); only those are listed and bound
        c.setAvailable({QStringLiteral("command_palette"), QStringLiteral("go_to_folder"), QStringLiteral("toggle_hidden")});
        QVERIFY(c.rowCount() > 0);
        QCOMPARE(c.sequences(QStringLiteral("command_palette")), QStringList{QStringLiteral("Ctrl+Shift+P")});
        QVERIFY(!c.keyText(QStringLiteral("go_to_folder")).isEmpty());
        QVERIFY(!c.name(QStringLiteral("toggle_hidden")).isEmpty());
        QVERIFY(c.holders(QStringLiteral("Ctrl+H")).contains(QStringLiteral("toggle_hidden")));
        QSignalSpy keys(&c, &Commands::keysChanged);
        c.setKeys(QStringLiteral("toggle_hidden"), {QStringLiteral("Ctrl+Alt+H")});
        QVERIFY(keys.count() >= 1);
        QVERIFY(c.isChanged(QStringLiteral("toggle_hidden")));
        QCOMPARE(c.sequences(QStringLiteral("toggle_hidden")), QStringList{QStringLiteral("Ctrl+Alt+H")});
        QVERIFY(!c.holders(QStringLiteral("Ctrl+H")).contains(QStringLiteral("toggle_hidden")));
        c.resetKeys(QStringLiteral("toggle_hidden"));
        QVERIFY(!c.isChanged(QStringLiteral("toggle_hidden")));
        QSignalSpy ran(&c, &Commands::triggered);
        c.run(QStringLiteral("toggle_hidden"));
        QCOMPARE(ran.count(), 1);
        QCOMPARE(Commands::keyOf(Qt::Key_P, int(Qt::ControlModifier | Qt::ShiftModifier)), QStringLiteral("Ctrl+Shift+P"));
        QVERIFY(!c.paletteCommands().isEmpty());
        // a Shift+digit key is bound by its symbol too, in the same Shortcut (Ctrl+Shift+1 and Ctrl+!)
        QCOMPARE(c.bindings(QStringLiteral("view_icons_extra_large")), (QStringList{QStringLiteral("Ctrl+Shift+1"), QStringLiteral("Ctrl+!")}));
        QCOMPARE(c.bindings(QStringLiteral("view_details")), (QStringList{QStringLiteral("Ctrl+Shift+6"), QStringLiteral("Ctrl+^")}));
        QCOMPARE(c.bindings(QStringLiteral("command_palette")), QStringList{QStringLiteral("Ctrl+Shift+P")});
    }

    void palette()
    {
        QTemporaryDir dir;
        Prefs p(dir.filePath(QStringLiteral("settings.json")));
        Commands c(&p);
        c.setAvailable({QStringLiteral("toggle_hidden"), QStringLiteral("refresh")});
        PaletteModel m(&p, &c, dir.filePath(QStringLiteral("session.json")));
        QVERIFY(PaletteModel::looksLikePath(QStringLiteral("~/Downloads")));
        QVERIFY(PaletteModel::looksLikePath(QStringLiteral("/etc")));
        QVERIFY(!PaletteModel::looksLikePath(QStringLiteral("downloads")));
        QVERIFY(!PaletteModel::looksLikePath(QStringLiteral("ext:png")));
        QVERIFY(PaletteModel::webAddress(QStringLiteral("https://example.com/x")));
        QVERIFY(!PaletteModel::webAddress(QStringLiteral("https://user@example.com/")));
        m.setPlaces({QVariantMap{{QStringLiteral("name"), QStringLiteral("Downloads")},
                                 {QStringLiteral("path"), dir.path() + QStringLiteral("/Downloads")}}});
        m.setQuery(QStringLiteral(">"));
        QVERIFY(m.commandMode());
        QVERIFY(m.rowCount() > 0);
        m.setQuery(QStringLiteral(">隐藏"));
        QVERIFY(m.rowCount() > 0);
        m.setQuery(QString());
        QVERIFY(!m.commandMode());
        m.visited(dir.path());
        QVERIFY(m.recent().contains(dir.path()));
        m.forgetRecent();
        QVERIFY(m.recent().isEmpty());
    }

    void home()
    {
        QTemporaryDir dir;
        Prefs p(dir.filePath(QStringLiteral("settings.json")));
        HomeModel h(&p, dir.filePath(QStringLiteral("recently-used.xbel")));
        QCOMPARE(h.parts().size(), 4);
        QVERIFY(!h.isHidden(QStringLiteral("drives")));
        h.setHidden(QStringLiteral("drives"), true);
        QVERIFY(h.isHidden(QStringLiteral("drives")));
        h.setHidden(QStringLiteral("recent"), true); // its own switch, home_recent_files
        QCOMPARE(p.get(QStringLiteral("home_recent_files")).toBool(), false);
        h.setHidden(QStringLiteral("recent"), false);
        h.fold(QStringLiteral("favorites"), true);
        QVERIFY(h.isFolded(QStringLiteral("favorites")));
        h.fold(QStringLiteral("favorites"), false);
        QVERIFY(!h.isFolded(QStringLiteral("favorites")));

        const QDateTime now = QDateTime::currentDateTime();
        QCOMPARE(HomeModel::agoText(now, now.addSecs(-10)), QStringLiteral("刚刚"));
        QCOMPARE(HomeModel::agoText(now, now.addSecs(-5 * 60)), QStringLiteral("5 分钟前"));
        QCOMPARE(HomeModel::agoText(now, now.addSecs(-3 * 3600)), QStringLiteral("3 小时前"));
        QCOMPARE(HomeModel::agoText(now, now.addSecs(-30 * 3600)), QStringLiteral("昨天"));
        QCOMPARE(HomeModel::agoText(now, now.addDays(-3)), QStringLiteral("3 天前"));

        // the arrow keys between the cards (step_to, home.rs:219-281; tests_home_keys.rs): favorites in a row of three
        // then two, then a folded drives heading, then the recent files in a column
        const auto card = [](const char *part, double x, double y, double w = 100, double h = 80) {
            return QVariant(QVariantMap{{QStringLiteral("part"), QString::fromLatin1(part)}, {QStringLiteral("x"), x},
                                        {QStringLiteral("y"), y}, {QStringLiteral("w"), w}, {QStringLiteral("h"), h}});
        };
        const auto heading = [](const char *part, bool folded, double y) {
            return QVariant(QVariantMap{{QStringLiteral("part"), QString::fromLatin1(part)}, {QStringLiteral("heading"), true},
                                        {QStringLiteral("folded"), folded}, {QStringLiteral("x"), 0.0}, {QStringLiteral("y"), y},
                                        {QStringLiteral("w"), 1000.0}, {QStringLiteral("h"), 24.0}});
        };
        const QVariantList spots{heading("favorites", false, 0),            // 0
                                 card("favorites", 0, 30), card("favorites", 110, 30), card("favorites", 220, 30), // 1-3
                                 card("favorites", 0, 120), card("favorites", 110, 120),                          // 4-5
                                 heading("drives", true, 220),              // 6
                                 heading("recent", false, 260),             // 7
                                 card("recent", 0, 290, 1000, 32), card("recent", 0, 322, 1000, 32)};           // 8-9
        QCOMPARE(HomeModel::stepTo(spots, 1, QStringLiteral("right")), 2);
        QCOMPARE(HomeModel::stepTo(spots, 3, QStringLiteral("right")), 4);     // the next card, on the next row
        QCOMPARE(HomeModel::stepTo(spots, 5, QStringLiteral("right")), -1);    // not out of the part
        QCOMPARE(HomeModel::stepTo(spots, 1, QStringLiteral("left")), 0);      // the heading
        QCOMPARE(HomeModel::stepTo(spots, 0, QStringLiteral("right")), 1);
        QCOMPARE(HomeModel::stepTo(spots, 3, QStringLiteral("down")), 5);      // nearest by the middle in the row below
        QCOMPARE(HomeModel::stepTo(spots, 4, QStringLiteral("up")), 1);
        QCOMPARE(HomeModel::stepTo(spots, 1, QStringLiteral("up")), -1);       // an open heading is passed over
        QCOMPARE(HomeModel::stepTo(spots, 5, QStringLiteral("down")), 6);      // a folded part's heading stands for it
        QCOMPARE(HomeModel::stepTo(spots, 6, QStringLiteral("down")), 8);      // on into the next part
        QCOMPARE(HomeModel::stepTo(spots, 9, QStringLiteral("left")), 7);      // a recent file: Left to its heading
        QCOMPARE(HomeModel::stepTo(spots, 8, QStringLiteral("right")), -1);
        QCOMPARE(HomeModel::stepTo(spots, 8, QStringLiteral("down")), 9);
        QCOMPARE(HomeModel::stepTo(spots, 9, QStringLiteral("down")), -1);

        bool changed = false;
        const QString xbel = QStringLiteral("<xbel><bookmark href=\"file:///a/b.txt\"><title>b</title></bookmark>"
                                            "<bookmark href=\"file:///a/c.txt\"/></xbel>");
        const QString out = HomeModel::withoutBookmark(xbel, QStringLiteral("/a/b.txt"), &changed);
        QVERIFY(changed);
        QVERIFY(!out.contains(QStringLiteral("b.txt")));
        QVERIFY(out.contains(QStringLiteral("c.txt")));
    }
};

QTEST_MAIN(TstHomeSettings)
#include "tst_homesettings.moc"
