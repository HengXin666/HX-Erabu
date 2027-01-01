// settings.json (SettingsStore), the Settings rows (SettingsRegistry), the command list and its keys (CommandList)
// and the palette's ranking (FuzzyRank), as Arke's settings.rs, registry.rs, commands.rs and palette.rs have them
#include "CommandList.h"
#include "FuzzyRank.h"
#include "SettingsRegistry.h"
#include "SettingsStore.h"

#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

class TstSettings : public QObject
{
    Q_OBJECT
private slots:
    void defaultsAreArkes()
    {
        QTemporaryDir dir;
        SettingsStore s(dir.filePath(QStringLiteral("settings.json")));
        QCOMPARE(s.value(QStringLiteral("theme")).toString(), QStringLiteral("system"));
        QCOMPARE(s.value(QStringLiteral("accent")).toString(), QStringLiteral("arke"));
        QCOMPARE(s.value(QStringLiteral("density")).toString(), QStringLiteral("standard"));
        QCOMPARE(s.value(QStringLiteral("ui_scale")).toInt(), 100);
        QCOMPARE(s.value(QStringLiteral("show_hidden")).toBool(), false);
        QCOMPARE(s.value(QStringLiteral("preview_pane")).toBool(), false);
        QVERIFY(s.changedKeys().isEmpty());
        QSet<QString> keys;
        for (const SettingSpec &sp : SettingsStore::specs()) {
            QVERIFY2(!keys.contains(sp.key), qPrintable(sp.key));
            keys.insert(sp.key);
            QVERIFY2(s.isDefault(sp.key), qPrintable(sp.key));
        }
    }

    void setClampSaveLoad()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("settings.json"));
        {
            SettingsStore s(file);
            QVERIFY(s.set(QStringLiteral("theme"), QStringLiteral("dark")));
            QVERIFY(!s.set(QStringLiteral("theme"), QStringLiteral("purple"))); // not one of its choices
            QCOMPARE(s.value(QStringLiteral("theme")).toString(), QStringLiteral("dark"));
            s.set(QStringLiteral("ui_scale"), 500); // clamped to 80 .. 150
            QVERIFY(s.value(QStringLiteral("ui_scale")).toInt() <= 150);
            QVERIFY(s.set(QStringLiteral("show_hidden"), true));
            QVERIFY(s.set(QStringLiteral("accent"), QStringLiteral("#0078d4")));
            QVERIFY(s.save());
        }
        SettingsStore again(file);
        QCOMPARE(again.value(QStringLiteral("theme")).toString(), QStringLiteral("dark"));
        QCOMPARE(again.value(QStringLiteral("show_hidden")).toBool(), true);
        QCOMPARE(again.value(QStringLiteral("accent")).toString(), QStringLiteral("#0078d4"));
        QVERIFY(again.changedKeys().contains(QStringLiteral("theme")));
        QVERIFY(again.reset(QStringLiteral("theme")));
        QVERIFY(again.isDefault(QStringLiteral("theme")));
    }

    void resetAllKeepsUserData()
    {
        QTemporaryDir dir;
        SettingsStore s(dir.filePath(QStringLiteral("settings.json")));
        s.set(QStringLiteral("show_hidden"), true);
        const QStringList changed = s.resetAll();
        QVERIFY(changed.contains(QStringLiteral("show_hidden")));
        QVERIFY(s.isDefault(QStringLiteral("show_hidden")));
        for (const SettingSpec &sp : SettingsStore::specs())
            if (sp.userData || sp.system)
                QVERIFY2(!changed.contains(sp.key), qPrintable(sp.key));
    }

    void exportImport()
    {
        QTemporaryDir dir;
        SettingsStore a(dir.filePath(QStringLiteral("a.json")));
        a.set(QStringLiteral("density"), QStringLiteral("compact"));
        const QJsonObject backup = a.exportJson();
        QVERIFY(backup.value(QLatin1String(SettingsStore::exportMark)).toBool());
        SettingsStore b(dir.filePath(QStringLiteral("b.json")));
        b.set(QStringLiteral("show_hidden"), true);
        QString error;
        const QStringList changed = b.importJson(backup, &error);
        QVERIFY(error.isEmpty());
        QVERIFY(changed.contains(QStringLiteral("density")));
        QVERIFY(changed.contains(QStringLiteral("show_hidden"))); // left out of the backup: back to its default
        QCOMPARE(b.value(QStringLiteral("density")).toString(), QStringLiteral("compact"));
        QVERIFY(b.importJson(QJsonObject{{QStringLiteral("theme"), QStringLiteral("dark")}}, &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void registry()
    {
        QVERIFY(!SettingsRegistry::pages().isEmpty());
        QSet<QString> pages;
        for (const SettingsPageDef &p : SettingsRegistry::pages())
            pages.insert(p.id);
        QSet<QString> keys;
        for (const SettingsRowDef &r : SettingsRegistry::rows()) {
            QVERIFY2(!keys.contains(r.key), qPrintable(r.key));
            keys.insert(r.key);
            QVERIFY2(pages.contains(r.page), qPrintable(r.key + u' ' + r.page));
            QVERIFY2(!r.title.isEmpty(), qPrintable(r.key));
            QVERIFY2(r.arkeLine > 0, qPrintable(r.key));
            // every row HX-Erabu shows that holds a setting holds one settings.json knows
            if (!r.setting.isEmpty() && r.notOnLinux.isEmpty())
                QVERIFY2(SettingsStore::spec(r.setting), qPrintable(r.key + u' ' + r.setting));
            QCOMPARE(SettingsRegistry::row(r.key), &r);
        }
        for (const SettingsPageDef &p : SettingsRegistry::pages())
            for (const SettingsRowDef *r : SettingsRegistry::rowsOf(p.id))
                QCOMPARE(r->page, p.id);
        const auto hits = SettingsRegistry::search(QStringLiteral("主题"));
        QVERIFY(!hits.isEmpty());
        QVERIFY(SettingsRegistry::search(QStringLiteral("zzzzqqqq-nothing")).isEmpty());
    }

    void commands()
    {
        QVERIFY(CommandList::all().size() >= 70);
        QSet<QString> ids;
        for (const ArkeCommand &c : CommandList::all()) {
            QVERIFY2(!ids.contains(c.id), qPrintable(c.id));
            ids.insert(c.id);
            QVERIFY2(!c.name.isEmpty() && !c.en.isEmpty(), qPrintable(c.id));
            QVERIFY2(c.arkeLine > 0, qPrintable(c.id));
            QCOMPARE(CommandList::find(c.id), &c);
        }
        const QJsonObject none;
        QCOMPARE(CommandList::keysFor(QStringLiteral("command_palette"), none), QStringList{QStringLiteral("ctrl-shift-p")});
        QCOMPARE(CommandList::keysFor(QStringLiteral("go_to_folder"), none), QStringList{QStringLiteral("ctrl-t")});
        QVERIFY(CommandList::commandsWithKey(QStringLiteral("ctrl-h"), none).contains(QStringLiteral("toggle_hidden")));
        // a user's keys replace the defaults of that command only
        const QJsonObject mine = CommandList::withKeys(QStringLiteral("toggle_hidden"), {QStringLiteral("ctrl-alt-h")}, none);
        QCOMPARE(CommandList::keysFor(QStringLiteral("toggle_hidden"), mine), QStringList{QStringLiteral("ctrl-alt-h")});
        QCOMPARE(CommandList::keysFor(QStringLiteral("go_to_folder"), mine), QStringList{QStringLiteral("ctrl-t")});
    }

    void keyNames()
    {
        QCOMPARE(CommandList::toQt(QStringLiteral("ctrl-shift-p")), QStringLiteral("Ctrl+Shift+P"));
        QCOMPARE(CommandList::toQt(QStringLiteral("ctrl-t")), QStringLiteral("Ctrl+T"));
        QCOMPARE(CommandList::toQt(QString()), QString());
        QCOMPARE(CommandList::fromQt(QStringLiteral("Ctrl+Shift+P")), QStringLiteral("ctrl-shift-p"));
        for (const ArkeCommand &c : CommandList::all())
            for (const QString &k : c.keys)
                QCOMPARE(CommandList::fromQt(CommandList::toQt(k)), k);
    }

    void fuzzy()
    {
        const QStringList c{QStringLiteral("/home/u/Documents"), QStringLiteral("/home/u/Downloads"), QStringLiteral("/etc/xdg")};
        const auto all = rankPaths(c, QString());
        QCOMPARE(all.size(), c.size());
        const auto dl = rankPaths(c, QStringLiteral("dl"));
        QVERIFY(!dl.isEmpty());
        QCOMPARE(c.at(dl.first().index), QStringLiteral("/home/u/Downloads"));
        QVERIFY(!dl.first().highlights.isEmpty());
        QVERIFY(rankPaths(c, QStringLiteral("qqqz")).isEmpty());
        QList<int> pos;
        QVERIFY(fuzzyScore(QStringLiteral("Documents"), QStringLiteral("doc"), &pos) >= 0);
        QCOMPARE(pos.size(), 3);
    }
};

QTEST_GUILESS_MAIN(TstSettings)
#include "tst_settings.moc"
