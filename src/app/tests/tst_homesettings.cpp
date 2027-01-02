// Prefs, the Settings rows, the commands and their keys, the Ctrl+T / Ctrl+Shift+P palette and Home's data, without
// the window (Arke settings.rs, settings/registry.rs, commands.rs, palette.rs, home.rs)
#include "Commands.h"
#include "HomeModel.h"
#include "PaletteModel.h"
#include "Prefs.h"
#include "LookMath.h"
#include "SettingsLinks.h"
#include "SettingsModel.h"
#include "SettingsRegistry.h"
#include "SettingsStore.h"

#include <QDateTime>
#include <QWheelEvent>
#include <memory>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QQuickItem *findItem(QQuickItem *root, const QString &name)
{
    if (!root)
        return nullptr;
    if (root->objectName() == name && root->isVisible())
        return root;
    for (QQuickItem *c : root->childItems())
        if (QQuickItem *f = findItem(c, name))
            return f;
    return nullptr;
}

void clickItem(QQuickWindow *w, QQuickItem *it)
{
    const QPointF c = it->mapToScene(QPointF(it->width() / 2, it->height() / 2));
    QTest::mouseClick(w, Qt::LeftButton, Qt::NoModifier, c.toPoint());
}

} // namespace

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


    // #69: every row the Settings page shows does something; a row nothing reads is not drawn, nor a page left empty
    void shownRowsAreInEffect()
    {
        QStringList shownPages;
        for (const SettingsPageDef &p : SettingsRegistry::shownPages()) {
            shownPages << p.id;
            QVERIFY2(!SettingsRegistry::rowsOf(p.id).isEmpty(), qPrintable(p.id));
            for (const SettingsRowDef *r : SettingsRegistry::rowsOf(p.id)) {
                QVERIFY2(SettingsRegistry::inEffect(*r), qPrintable(r->key));
                if (!r->setting.isEmpty())
                    QVERIFY2(SettingsStore::spec(r->setting), qPrintable(r->key));
            }
        }
        for (const QVariant &v : SettingsModel::pages())
            QVERIFY(shownPages.contains(v.toMap().value(QStringLiteral("id")).toString()));
        for (const SettingsRowDef *r : SettingsRegistry::search(QStringLiteral("文件")))
            QVERIFY2(SettingsRegistry::shown(*r), qPrintable(r->key));
        // the switch that was the toolbar's settings menu (#66) is on 浏览 › 点击与导航 now (Arke registry.rs:866)
        SettingsModel m;
        m.setPage(QStringLiteral("Browsing"));
        QVERIFY(m.indexOfKey(QStringLiteral("archives-as-folders")) >= 0);
        QVERIFY(m.indexOfKey(QStringLiteral("show-hidden")) >= 0);
        QCOMPARE(m.indexOfKey(QStringLiteral("show-thumbnails")), -1); // nothing reads show_thumbnails yet
        m.setPage(QStringLiteral("TabsWindows"));
        QVERIFY(m.indexOfKey(QStringLiteral("new-tab")) >= 0);
    }

    // #69: a new tab opens the home folder by default (the owner's own; new_tab_folder empty = ~), and no welcome
    // preset turns new tabs or new windows into the Home page
    void newTabOpensHomeFolder()
    {
        QTemporaryDir dir;
        Prefs p(dir.filePath(QStringLiteral("settings.json")));
        QCOMPARE(p.get(QStringLiteral("new_tab")).toString(), QStringLiteral("folder"));
        QVERIFY(p.get(QStringLiteral("new_tab_folder")).toString().isEmpty());
        QVERIFY(p.set(QStringLiteral("new_tab"), QStringLiteral("go_to_folder"))); // Arke's still there to choose
        for (const QVariant &v : Prefs::presets()) {
            const QString id = v.toMap().value(QStringLiteral("id")).toString();
            p.resetAll();
            p.applyPreset(id);
            QVERIFY2(p.get(QStringLiteral("new_tab")).toString() != QLatin1String("home"), qPrintable(id));
            QVERIFY2(p.get(QStringLiteral("start_location")).toString() != QLatin1String("home_page"), qPrintable(id));
        }
    }

    // #69: the settings whose switch is another part's follow the setting, now and on every change (SettingsLinks)
    void linkedSettingsFollow()
    {
        QTemporaryDir dir;
        Prefs p(dir.filePath(QStringLiteral("settings.json")));
        QObject picker, actions;
        picker.setProperty("archivesAsFolders", true);
        actions.setProperty("confirmRecycle", true);
        linkSettings(&p, {{QStringLiteral("archives_as_folders"), &picker, "archivesAsFolders"},
                          {QStringLiteral("confirm_recycle"), &actions, "confirmRecycle"}});
        QCOMPARE(picker.property("archivesAsFolders").toBool(), false); // the setting's value, at once
        QCOMPARE(actions.property("confirmRecycle").toBool(), false);
        p.set(QStringLiteral("archives_as_folders"), true);
        QCOMPARE(picker.property("archivesAsFolders").toBool(), true);
        QCOMPARE(actions.property("confirmRecycle").toBool(), false);
        p.reset(QStringLiteral("archives_as_folders"));
        QCOMPARE(picker.property("archivesAsFolders").toBool(), false);
        p.set(QStringLiteral("confirm_recycle"), true);
        QCOMPARE(actions.property("confirmRecycle").toBool(), true);
    }

    // #69 "设置页面进去根本就用不了": the page built offscreen as the window shows it, used with the mouse and keys:
    // a switch flips its setting (and what is linked to it) and is saved to settings.json, a page scrolls, another page
    // opens from the list, Esc closes it
    void settingsPageIsUsable()
    {
        QTemporaryDir dir, mods;
        const QString file = dir.filePath(QStringLiteral("settings.json"));
        Prefs prefs(file);
        Commands commands(&prefs);
        HomeModel home(&prefs, dir.filePath(QStringLiteral("recent.xbel")));
        QObject picker;
        linkSettings(&prefs, {{QStringLiteral("archives_as_folders"), &picker, "archivesAsFolders"}});
        // a HxErabu module of the settings components and Look, over these objects
        QVERIFY(QDir().mkpath(mods.filePath(QStringLiteral("HxErabu"))));
        QByteArray qmldir = "module HxErabu\nsingleton Look 1.0 Look.qml\n";
        QVERIFY(QFile::copy(QStringLiteral(ERABU_QML_DIR "/Look.qml"), mods.filePath(QStringLiteral("HxErabu/Look.qml"))));
        QDirIterator it(QStringLiteral(ERABU_QML_DIR "/components/settings"), {QStringLiteral("*.qml")});
        while (it.hasNext()) {
            const QFileInfo f(it.next());
            QVERIFY(QFile::copy(f.filePath(), mods.filePath(QStringLiteral("HxErabu/") + f.fileName())));
            qmldir += f.completeBaseName().toUtf8() + " 1.0 " + f.fileName().toUtf8() + "\n";
        }
        QFile q(mods.filePath(QStringLiteral("HxErabu/qmldir")));
        QVERIFY(q.open(QIODevice::WriteOnly));
        q.write(qmldir);
        q.close();
        qmlRegisterSingletonInstance("HxErabu", 1, 0, "Prefs", &prefs);
        qmlRegisterSingletonInstance("HxErabu", 1, 0, "Commands", &commands);
        qmlRegisterSingletonInstance("HxErabu", 1, 0, "HomeModel", &home);
        qmlRegisterSingletonType<LookMath>("HxErabu", 1, 0, "LookMath", [](QQmlEngine *, QJSEngine *) -> QObject * { return new LookMath; });
        qmlRegisterType<SettingsModel>("HxErabu", 1, 0, "SettingsModel");

        QQmlEngine engine;
        engine.addImportPath(mods.path());
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import HxErabu
            B.ApplicationWindow {
                id: win
                width: 900; height: 520; visible: true
                property int closes: 0
                property alias panel: panel
                Item { id: behind; objectName: "behind"; anchors.fill: parent; focus: true }
                SettingsPanel { id: panel; objectName: "panel"; anchors.fill: parent; visible: false; page: "Browsing"
                                onCloseRequested: { win.closes++; /* the window: the panel's parent is its content item */ visible = false } }
            }
        )", QUrl(QStringLiteral("file:///tst_settings_page.qml")));
        std::unique_ptr<QObject> root(c.create());
        QVERIFY2(root, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *panel = root->property("panel").value<QQuickItem *>();
        panel->setVisible(true);
        QQuickItem *content = window->contentItem();
        QTest::qWait(300); // laid out and drawn once before the mouse comes

        // a switch: flips the setting, and back
        QQuickItem *hidden = nullptr;
        QTRY_VERIFY((hidden = findItem(content, QStringLiteral("setting-show-hidden"))));
        // the page has the room beside the list of pages, and its rows' controls are inside the window (#69: the list
        // of pages took the whole width, the rows were drawn off to the right)
        QQuickItem *list = nullptr;
        for (QQuickItem *i : panel->findChildren<QQuickItem *>())
            if (QByteArray(i->metaObject()->className()).startsWith("QQuickListView"))
                list = i;
        QVERIFY(list);
        QVERIFY2(list->width() > panel->width() / 2, qPrintable(QString::number(list->width())));
        const QPointF end = hidden->mapToScene(QPointF(hidden->width(), hidden->height()));
        QVERIFY2(end.x() <= window->width() && end.y() <= window->height(), qPrintable(QString::number(end.x())));
        clickItem(window, hidden);
        QTRY_COMPARE(prefs.get(QStringLiteral("show_hidden")).toBool(), true);
        QTRY_COMPARE(hidden->property("checked").toBool(), true);
        clickItem(window, hidden);
        QTRY_COMPARE(prefs.get(QStringLiteral("show_hidden")).toBool(), false);
        // the one that left the toolbar: the setting and what reads it
        QQuickItem *archives = nullptr;
        QTRY_VERIFY((archives = findItem(content, QStringLiteral("setting-archives-as-folders"))));
        clickItem(window, archives);
        QTRY_COMPARE(prefs.get(QStringLiteral("archives_as_folders")).toBool(), true);
        QCOMPARE(picker.property("archivesAsFolders").toBool(), true);
        // a reset from outside shows on the switch (it follows the setting after a click)
        prefs.reset(QStringLiteral("archives_as_folders"));
        QTRY_COMPARE(archives->property("checked").toBool(), false);
        clickItem(window, archives);
        QTRY_COMPARE(prefs.get(QStringLiteral("archives_as_folders")).toBool(), true);
        // saved to settings.json
        prefs.flush();
        QFile saved(file);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().contains("\"archives_as_folders\": true"));

        // the page scrolls under the wheel (a window too low for the page)
        window->setHeight(260);
        QTRY_COMPARE(panel->height(), 260.0);
        // the page follows the window down: the list of pages beside it must not hold it at its own height (#69)
        QTRY_VERIFY2(list->height() <= 260.0, qPrintable(QString::number(list->height())));
        QVERIFY(list->property("contentHeight").toReal() > list->height());
        const qreal before = list->property("contentY").toReal();
        const QPoint mid = list->mapToScene(QPointF(list->width() / 2, list->height() / 2)).toPoint();
        for (int i = 0; i < 4; ++i) {
            QWheelEvent wheel(mid, window->mapToGlobal(mid), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(window, &wheel);
            // Flickable drops a wheel turn that comes no later than the one before it (elapsed <= 0), as a real
            // wheel's never do: space them out like a hand would
            QTest::qWait(40);
        }
        QTRY_VERIFY(list->property("contentY").toReal() > before);

        // another page from the list on the left
        QQuickItem *nav = findItem(content, QStringLiteral("settings-page-Appearance"));
        QVERIFY(nav);
        clickItem(window, nav);
        QTRY_COMPARE(panel->property("page").toString(), QStringLiteral("Appearance"));

        // Esc closes it: the keys are the page's while it is shown
        panel->setVisible(false);
        panel->setVisible(true);
        QTRY_VERIFY(panel->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(root->property("closes").toInt(), 1);
    }

    void newTabHomeMigrates()
    {
        // a settings.json the old welcome presets wrote new_tab = "home" into opens new tabs on the home folder (#69)
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("settings.json"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"new_tab": "home", "new_tab_folder": "/tmp"})");
        f.close();
        {
            Prefs p(file);
            QCOMPARE(p.get(QStringLiteral("new_tab")).toString(), QStringLiteral("folder"));
            QCOMPARE(p.get(QStringLiteral("new_tab_folder")).toString(), QString());
            QCOMPARE(p.value(QStringLiteral("new_tab")).toString(), QStringLiteral("folder"));
        }
        Prefs again(file); // written back
        QCOMPARE(again.get(QStringLiteral("new_tab")).toString(), QStringLiteral("folder"));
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
