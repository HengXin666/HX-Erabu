// The path bar, the search box and the pane row (docs/arke-parity/pathbar-toolbar.md): PathBarModel, SearchController
// and PaneBarState without QML, then each qml/components/toolbar component loaded alone offscreen on them, the way a
// designer would preview it (ERABU_SHOT_DIR=dir saves toolbar-{light,dark}.png)
#include "PaneBarState.h"
#include "PathBarModel.h"
#include "SearchController.h"

#include <functional>
#include <HxUi/HxUi.h>

#include <QDir>
#include <QFile>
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

void touch(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
}

} // namespace

class TstToolbar : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        qmlRegisterType<PathBarModel>("ErabuToolbar", 1, 0, "PathBarModel");
        qmlRegisterType<SearchController>("ErabuToolbar", 1, 0, "SearchController");
        qmlRegisterType<PaneBarState>("ErabuToolbar", 1, 0, "PaneBarState");
        qmlRegisterUncreatableType<SearchResultsModel>("ErabuToolbar", 1, 0, "SearchResultsModel", QStringLiteral("made by SearchController"));
    }

    void crumbsAndTyping()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        for (const char *d : {"Documents", "docker", "Downloads", ".dotfiles", "Music"})
            QDir().mkpath(root + QLatin1Char('/') + QLatin1String(d));
        PathBarModel m;
        m.setFolder(root + QStringLiteral("/Music"));
        QCOMPARE(m.rowCount(), int(breadcrumbs(root).size()) + 1);
        QCOMPARE(m.data(m.index(m.rowCount() - 1), PathBarModel::LabelRole).toString(), QStringLiteral("Music"));
        QVERIFY(m.data(m.index(m.rowCount() - 1), PathBarModel::LastRole).toBool());
        QCOMPARE(m.labels().constLast(), QStringLiteral("Music"));

        QSignalSpy go(&m, &PathBarModel::navigateRequested);
        m.edit();
        QVERIFY(m.editing());
        QCOMPARE(m.text(), root + QStringLiteral("/Music"));
        QVERIFY(!m.tab()); // nothing typed since the box opened: Tab moves on
        m.setText(root + QStringLiteral("/do"));
        QTRY_COMPARE(m.suggestions().size(), 3); // Documents, docker, Downloads; not .dotfiles
        QCOMPARE(m.suggestions().constFirst().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("docker"));
        m.setText(root + QStringLiteral("/.do"));
        QTRY_COMPARE(m.suggestions().size(), 1); // a hidden one once its dot is typed
        m.setText(root + QStringLiteral("/Docu"));
        QTRY_COMPARE(m.suggestions().size(), 1);
        QVERIFY(m.tab());
        QCOMPARE(m.text(), root + QStringLiteral("/Documents/"));
        m.setText(root + QStringLiteral("/Do"));
        QTRY_COMPARE(m.suggestions().size(), 3);
        m.move(true);
        m.move(true);
        QCOMPARE(m.highlighted(), 1);
        m.accept(); // the chosen one
        QCOMPARE(go.size(), 1);
        QVERIFY(!m.editing());

        // a typed relative path, and ~ and $VAR expanded
        m.edit();
        m.setText(QStringLiteral("../Downloads"));
        m.accept();
        QCOMPARE(go.constLast().at(0).toString(), root + QStringLiteral("/Downloads"));
        m.edit();
        m.setText(QStringLiteral("~"));
        m.accept();
        QCOMPARE(go.constLast().at(0).toString(), QDir::homePath());
        // a command whose program is not there says so and goes nowhere
        QSignalSpy notice(&m, &PathBarModel::notice);
        m.edit();
        m.setText(QStringLiteral("no-such-program-erabu --x"));
        m.accept();
        QCOMPARE(go.size(), 3);
        QCOMPARE(notice.size(), 1);
        QCOMPARE(notice.constFirst().at(1).toString(), QStringLiteral("error"));
        // a folder of that name here is a folder, not a command
        m.edit();
        m.setText(QStringLiteral("Music"));
        m.setFolder(root);
        QVERIFY(!m.editing()); // going elsewhere ends the typing
        m.edit();
        m.setText(QStringLiteral("Music"));
        m.accept();
        QCOMPARE(go.constLast().at(0).toString(), root + QStringLiteral("/Music"));
    }

    void menus()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        for (const char *d : {"a", "b", ".c"})
            QDir().mkpath(root + QLatin1Char('/') + QLatin1String(d));
        PathBarModel m;
        m.setFolder(root + QStringLiteral("/b"));
        QSignalSpy listed(&m, &PathBarModel::foldersListed);
        const int req = m.listFolders(root, root + QStringLiteral("/b"));
        QVERIFY(listed.wait(3000));
        QCOMPARE(listed.constFirst().at(0).toInt(), req);
        QCOMPARE(listed.constFirst().at(2).toList().size(), 2); // .c hidden as the list hides it
        QCOMPARE(listed.constFirst().at(3).toInt(), 1);        // b in bold
        m.setShowHidden(true);
        m.listFolders(root, QString());
        QVERIFY(listed.wait(3000));
        QCOMPARE(listed.constLast().at(2).toList().size(), 3);

        // the "…" lists the folded levels; fit folds from the middle
        const QVariantMap fit = m.fit({20, 50, 50, 50, 60}, 160, 20, 32);
        QCOMPARE(fit.value(QStringLiteral("from")).toInt(), 1);
        QCOMPARE(fit.value(QStringLiteral("to")).toInt(), 3);
        QCOMPARE(m.levels(0, 2).size(), 2);

        // the leading ›: the drives (with their free space) and the network places, the one the path is on in bold
        const QVariantList pc{QVariantMap{{"kind", "profile"}, {"path", QDir::homePath()}, {"label", "hx"}},
                              QVariantMap{{"kind", "drive"}, {"path", "/"}, {"label", "文件系统"}, {"freeText", "12 GB"}}};
        const QVariantList net{QVariantMap{{"kind", "share"}, {"path", "/run/user/1000/gvfs/smb"}, {"label", "d 上的 nas"}}};
        const QVariantList roots = m.roots(pc, net);
        int drives = 0;
        for (const QVariant &r : roots) {
            const QVariantMap row = r.toMap();
            if (row.value("path").toString() == QLatin1String("/")) {
                ++drives;
                QVERIFY(row.value("current").toBool());
                QCOMPARE(row.value("detail").toString(), QStringLiteral("12 GB 可用"));
            }
            QVERIFY(row.value("path").toString() != QDir::homePath()); // the home folder is no drive
        }
        QCOMPARE(drives, 1);
        QCOMPARE(roots.constLast().toMap().value("path").toString(), QStringLiteral("/run/user/1000/gvfs/smb"));

        // recent locations: at most 20, each once, long ones with their middle left out
        QStringList recent;
        for (int i = 0; i < 30; ++i)
            recent.append(QStringLiteral("/home/hx/资料/工作/二〇二六年第四季度/报告/最终版本合集%1").arg(i));
        m.setRecent(recent);
        QCOMPARE(m.recentRows().size(), 20);
        const QVariantMap first = m.recentRows().constFirst().toMap();
        QVERIFY(first.value("text").toString().contains(QChar(0x2026)));
        QCOMPARE(first.value("tip").toString(), recent.constFirst());
    }

    void paneButtons()
    {
        PaneBarState s;
        s.setProperty("folder", QStringLiteral("/home/hx"));
        QVERIFY(s.canUp());
        QCOMPARE(s.actions(), QStringList{"newFolder"});
        s.setProperty("clipboardHasFiles", true);
        QCOMPARE(s.actions(), (QStringList{"paste", "newFolder"}));
        s.setProperty("selectionCount", 1);
        QCOMPARE(s.actions(), (QStringList{"newFolder", "open", "rename", "cut", "copy", "delete"}));
        s.setProperty("selectionCount", 3);
        QCOMPARE(s.actions(), (QStringList{"newFolder", "open", "cut", "copy", "delete"}));
        s.setProperty("inArchive", true); // only what leaves the items alone
        QCOMPARE(s.actions(), (QStringList{"open", "copy"}));
        s.setProperty("inArchive", false);
        s.setProperty("peer", true);
        QCOMPARE(s.actions(), (QStringList{"newFolder", "moveToPeer", "copyToPeer", "delete"}));
        s.setProperty("searching", true); // search results: no folder of its own to make things in
        QVERIFY(s.actions().isEmpty());
        s.setProperty("folder", QStringLiteral("/"));
        QVERIFY(!s.canUp());
        s.setProperty("folder", QStringLiteral("recent:///"));
        QVERIFY(!s.canUp());
        QVERIFY(!s.showNewFolder());
    }

    void paneRowFolds()
    {
        // explorer/fold.rs: the path bar keeps 40 % of the row between 240 and 520, the rest gives way: Sort into "⋯"
        // first, then the selection's buttons in hide_order, Delete last; with nothing selected nothing folds but Sort
        QCOMPARE(PaneBarState::pathBarWidth(500), 240.0);
        QCOMPARE(PaneBarState::pathBarWidth(1000), 400.0);
        QCOMPARE(PaneBarState::pathBarWidth(2000), 520.0);
        PaneBarState s;
        s.setProperty("folder", QStringLiteral("/home/hx"));
        s.setProperty("selectionCount", 1);
        s.setProperty("fixedWidth", 200);
        QVERIFY(!s.moreShown()); // not laid out: everything
        s.setProperty("rowWidth", 1400); // room 1400-520-200 = 680
        QCOMPARE(s.shownActions(), s.actions());
        QVERIFY(!s.sortFolded());
        QVERIFY(!s.moreShown());
        s.setProperty("rowWidth", 880); // room 880-352-200 = 328: 6 buttons (216) + Sort (50) fit
        QVERIFY(!s.moreShown());
        s.setProperty("rowWidth", 800); // room 280: 6 + Sort = 266 fits
        QVERIFY(!s.moreShown());
        s.setProperty("rowWidth", 760); // room 256: Sort folds, 6 + "⋯" = 252 fit
        QVERIFY(s.sortFolded());
        QVERIFY(s.moreShown());
        QCOMPARE(s.shownActions(), s.actions());
        s.setProperty("rowWidth", 700); // room 220: New folder goes first
        QCOMPARE(s.shownActions(), (QStringList{"open", "rename", "cut", "copy", "delete"}));
        s.setProperty("rowWidth", 600); // room 160: Open, Rename go too
        QCOMPARE(s.shownActions(), (QStringList{"cut", "copy", "delete"}));
        s.setProperty("rowWidth", 300); // nothing left but "⋯"
        QVERIFY(s.shownActions().isEmpty());
        s.setProperty("selectionCount", 0);
        s.setProperty("clipboardHasFiles", true); // Paste and New folder never fold
        QCOMPARE(s.shownActions(), (QStringList{"paste", "newFolder"}));
        QVERIFY(s.sortFolded());
        // a split pane narrower than the path box's least width and the rest: those fold too
        s.setProperty("pathMinWidth", 120);
        s.setProperty("rowWidth", 400); // 400-120-200 = 80: one button (36) and "⋯" (36)
        QCOMPARE(s.shownActions(), (QStringList{"newFolder"}));
        s.setProperty("rowWidth", 340);
        QVERIFY(s.shownActions().isEmpty());
        QVERIFY(s.moreShown());
        s.setProperty("rowWidth", 1400);
        QCOMPARE(s.shownActions(), (QStringList{"paste", "newFolder"}));
        QVERIFY(!s.extrasFolded());
        // the app's own buttons (180 wide) go behind their "⋯" (36) first
        s.setProperty("extrasWidth", 180);
        QVERIFY(!s.extrasFolded()); // 1400: room enough
        s.setProperty("rowWidth", 520); // 520-120-200-180 = 20 < 108: extras fold, 520-120-200-36 = 164 keeps both
        QVERIFY(s.extrasFolded());
        QCOMPARE(s.shownActions(), (QStringList{"paste", "newFolder"}));
    }

    void similarResults()
    {
        // explorer/similar.rs: after the exact hits a closed "相近结果" row that looks for them only when opened; with
        // no exact hit they come at once ("only")
        QTemporaryDir dir;
        for (const char *name : {"Report.pdf", "ReXport.txt", "other.md"}) {
            QFile f(dir.filePath(QString::fromLatin1(name)));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        SearchController s;
        s.setFolder(dir.path());
        s.setScope(QStringLiteral("subfolders"));
        s.setText(QStringLiteral("report"));
        QTRY_VERIFY(!s.running() && s.similar() == QLatin1String("closed"));
        QCOMPARE(s.results()->rowCount(), 1);
        s.openSimilar();
        QCOMPARE(s.similar(), QStringLiteral("open"));
        QCOMPARE(s.similarFrom(), 1);
        QTRY_VERIFY(!s.running());
        QTRY_COMPARE(s.results()->rowCount(), 2);
        QCOMPARE(s.results()->get(1).value(QStringLiteral("name")).toString(), QStringLiteral("ReXport.txt"));
        s.setText(QStringLiteral("rxprt"));
        QTRY_VERIFY(!s.running() && s.similar() == QLatin1String("only"));
        QTRY_COMPARE(s.results()->rowCount(), 1);
        QCOMPARE(s.similarFrom(), 0);
        s.setText(QStringLiteral("md")); // two ASCII letters: as typed only, no row
        QTRY_VERIFY(!s.running());
        QTRY_COMPARE(s.results()->rowCount(), 1);
        QCOMPARE(s.similar(), QString());
    }

    void f6Regions()
    {
        // workspace/sidebar_keys.rs:1095 Region::ORDER: list, sidebar, path bar, the pane row, search, and round
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("list"), true, true), QStringLiteral("sidebar"));
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("sidebar"), true, true), QStringLiteral("pathBar"));
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("pathBar"), true, true), QStringLiteral("toolbar"));
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("toolbar"), true, true), QStringLiteral("search"));
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("search"), true, true), QStringLiteral("list"));
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("list"), false, true), QStringLiteral("search"));
        // a hidden sidebar is skipped both ways
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("list"), true, false), QStringLiteral("pathBar"));
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("pathBar"), false, false), QStringLiteral("list"));
        QCOMPARE(PaneBarState::nextRegion(QStringLiteral("somewhere"), true, true), QStringLiteral("sidebar"));
    }

    void searchScopes()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        touch(root + QStringLiteral("/a/report.txt"));
        touch(root + QStringLiteral("/b/c/report.pdf"));
        SearchController s;
        s.setFolder(root);
        const QString name = root.section(QLatin1Char('/'), -1);
        QCOMPARE(s.scope(), QStringLiteral("here"));
        QCOMPARE(s.placeholder(), QStringLiteral("搜索“%1”（Ctrl+F）").arg(name));
        QVERIFY(!s.chipShown());
        s.setText(QStringLiteral("rep"));
        QCOMPARE(s.filterText(), QStringLiteral("rep")); // this folder: the list is filtered
        QVERIFY(s.chipShown());
        QVERIFY(!s.showingResults());

        // Alt+S: subfolders, the text kept; the list unfiltered, the results shown
        s.toggleMode();
        QCOMPARE(s.scope(), QStringLiteral("subfolders"));
        QCOMPARE(s.filterText(), QString());
        QVERIFY(s.showingResults());
        QCOMPARE(s.placeholder(), QStringLiteral("搜索“%1”的子文件夹").arg(name));
        QCOMPARE(s.resultsTag(), QStringLiteral("“%1”的搜索结果").arg(name));
        QTRY_COMPARE(s.results()->rowCount(), 2);
        QTRY_VERIFY(!s.running());
        s.setText(QStringLiteral("report ext:pdf"));
        QTRY_COMPARE(s.results()->rowCount(), 1);
        QCOMPARE(s.results()->get(0).value(QStringLiteral("location")).toString(), QStringLiteral("b/c"));

        // Ctrl+F in the box: back to this folder, the text kept
        s.focusFilter(true);
        QCOMPARE(s.scope(), QStringLiteral("here"));
        QCOMPARE(s.text(), QStringLiteral("report ext:pdf"));
        QCOMPARE(s.results()->rowCount(), 0);

        // Esc: cleared; a wider scope picked with nothing typed waits for the first character
        s.reset();
        QCOMPARE(s.text(), QString());
        s.focusSearch();
        QVERIFY(s.waiting());
        QCOMPARE(s.scope(), QStringLiteral("subfolders"));
        QVERIFY(!s.showingResults());
        s.setText(QStringLiteral("r"));
        QVERIFY(!s.waiting());
        QVERIFY(s.showingResults());

        // going to another folder ends it
        s.setFolder(root + QStringLiteral("/a"));
        QCOMPARE(s.scope(), QStringLiteral("here"));
        QCOMPARE(s.text(), QString());

        // the filters as terms of the query
        s.setText(QStringLiteral("report"));
        s.setFacet(QStringLiteral("type"), QStringLiteral("image"));
        QCOMPARE(s.text(), QStringLiteral("type:image report"));
        s.setFacet(QStringLiteral("type"), QStringLiteral("document"));
        s.setFacet(QStringLiteral("date"), QStringLiteral("today"));
        QCOMPARE(s.text(), QStringLiteral("type:document dm:today report"));
        QCOMPARE(s.facetValue(QStringLiteral("date")), QStringLiteral("today"));
        s.setFacet(QStringLiteral("type"), QString());
        s.setFacet(QStringLiteral("date"), QString());
        QCOMPARE(s.text(), QStringLiteral("report"));
        // "Search in this folder": below the folder shown
        s.searchIn(root + QStringLiteral("/a"));
        QCOMPARE(s.scope(), QStringLiteral("subfolders"));
    }

    void componentsLoadAlone()
    {
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath(QStringLiteral("Pictures/2026/东京")));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("startFolder"), dir.filePath(QStringLiteral("Pictures/2026/东京")));
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import QtQuick.Layouts
            import HxUi
            import ErabuToolbar
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR "/components/toolbar")).toString().toUtf8() + R"("
            B.ApplicationWindow {
                id: root
                width: 1100; height: 420; visible: true
                color: Theme.background
                function setMode(m) { Theme.mode = m }
                PathBarModel { id: pathBar; folder: startFolder; recent: ["/usr/share", "/tmp"] }
                SearchController { id: searchCtl; folder: startFolder }
                PaneBarState { id: barState; folder: startFolder; selectionCount: 2 }
                property alias regions: regionFocus
                RegionFocus { id: regionFocus; paneState: barState; list: resultsView; sidebar: null
                              paneRow: paneRowView; pathModel: pathBar; searchBox: titleRowView.searchBox }
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0
                    TitleRow { id: titleRowView; objectName: "titleRow"; Layout.fillWidth: true; search: searchCtl; canBack: true
                               backHistory: [{ path: "/tmp", name: "tmp" }] }
                    PaneRow { id: paneRowView; objectName: "paneRow"; Layout.fillWidth: true; paneState: barState; pathModel: pathBar }
                    SearchResults { id: resultsView; objectName: "results"; Layout.fillWidth: true; Layout.fillHeight: true; search: searchCtl }
                }
            })",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        // Repeater delegates hang under their parent item, not always under the window's QObject tree: walk both
        std::function<QQuickItem *(QQuickItem *, const QString &)> walk = [&](QQuickItem *it, const QString &name) -> QQuickItem * {
            if (!it)
                return nullptr;
            if (it->objectName() == name)
                return it;
            for (QQuickItem *child : it->childItems())
                if (QQuickItem *hit = walk(child, name))
                    return hit;
            return nullptr;
        };
        auto find = [&](const char *name) -> QQuickItem * {
            if (auto *hit = win->findChild<QQuickItem *>(QLatin1String(name)))
                return hit;
            return walk(window->contentItem(), QLatin1String(name));
        };
        QVERIFY(find("titleRow") && find("paneRow") && find("results"));
        QVERIFY(find("backButton")->isEnabled());
        QVERIFY(!find("forwardButton")->isEnabled());
        QVERIFY(find("upButton")->isEnabled());
        QTRY_VERIFY(find("action-cut")); // two selected: Cut, Copy, Delete, no Rename
        QVERIFY(find("action-delete"));
        QVERIFY(!find("action-rename"));
        QVERIFY(find("sortButton") && find("viewButton") && find("previewToggle") && find("splitToggle"));

        // the path bar types: the field shows with the folder in it
        auto *paths = qobject_cast<PathBarModel *>(win->findChild<PathBarModel *>());
        QVERIFY(paths);
        paths->edit();
        QTRY_VERIFY(find("pathField")->isVisible());
        QCOMPARE(find("pathField")->property("text").toString(), dir.filePath(QStringLiteral("Pictures/2026/东京")));
        paths->leave();

        // F6 round (RegionFocus on PaneBarState.nextRegion): list -> (no sidebar) path bar -> the pane row's first
        // button -> search -> list; Right moves along the row, Escape leaves it
        auto *regions = win->property("regions").value<QObject *>();
        QVERIFY(regions);
        find("results")->forceActiveFocus();
        auto step = [&](bool forward) {
            QVariant next;
            QMetaObject::invokeMethod(regions, "step", Q_RETURN_ARG(QVariant, next), Q_ARG(QVariant, forward),
                                      Q_ARG(QVariant, QVariant::fromValue(window->activeFocusItem())));
            return next.toString();
        };
        QCOMPARE(step(true), QStringLiteral("pathBar"));
        QTRY_VERIFY(paths->editing());
        QCOMPARE(step(true), QStringLiteral("toolbar"));
        QVERIFY(!paths->editing());
        QTRY_COMPARE(window->activeFocusItem(), find("upButton"));
        QTest::keyClick(window, Qt::Key_Right);
        QVERIFY(window->activeFocusItem() != find("upButton"));
        QTest::keyClick(window, Qt::Key_Home);
        QCOMPARE(window->activeFocusItem(), find("upButton"));
        QCOMPARE(step(true), QStringLiteral("search"));
        QCOMPARE(step(true), QStringLiteral("list"));
        QCOMPARE(step(false), QStringLiteral("search"));

        // a narrow row folds Sort, then New folder into "⋯" (fold.rs)
        window->resize(620, 420);
        QTRY_VERIFY(find("moreButton") && find("moreButton")->isVisible());
        QVERIFY(!find("sortButton")->isVisible());
        QTRY_VERIFY(!find("action-newFolder"));
        window->resize(1100, 420);
        QTRY_VERIFY(find("sortButton")->isVisible());

        const QString shots = qEnvironmentVariable("ERABU_SHOT_DIR");
        if (!shots.isEmpty()) {
            QDir().mkpath(shots);
            for (const char *mode : {"light", "dark"}) {
                QVERIFY(QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QString::fromLatin1(mode))));
                QTest::qWait(250);
                QVERIFY(window->grabWindow().save(shots + QStringLiteral("/toolbar-%1.png").arg(QLatin1String(mode))));
            }
        }
    }
    // the tabs in the title bar: the path box doubles as the search box (Arke top_bar.rs:5-25, 776-860; tests/
    // title_bar_tabs.rs ctrl_f_turns_the_path_box_into_the_search_box, the_magnifier_and_the_close_button,
    // a_query_keeps_the_search_box, an_empty_search_left_shows_the_path)
    void searchInPathBox()
    {
        QTemporaryDir dir;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("startFolder"), dir.path());
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import QtQuick.Layouts
            import HxUi
            import ErabuToolbar
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR "/components/toolbar")).toString().toUtf8() + R"("
            B.ApplicationWindow {
                width: 1000; height: 200; visible: true
                color: Theme.background
                PathBarModel { id: pathBar; folder: startFolder }
                SearchController { id: searchCtl; folder: startFolder }
                PaneBarState { id: barState; folder: startFolder }
                ColumnLayout {
                    anchors.fill: parent
                    PaneRow { objectName: "paneRow"; Layout.fillWidth: true; paneState: barState; pathModel: pathBar
                              search: searchCtl; searchInPath: true; onSearchClosed: list.forceActiveFocus() }
                    Item { id: list; objectName: "list"; focus: true; Layout.fillWidth: true; Layout.fillHeight: true; activeFocusOnTab: true }
                }
            })",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        std::function<QQuickItem *(QQuickItem *, const QString &)> walk = [&](QQuickItem *it, const QString &name) -> QQuickItem * {
            if (!it)
                return nullptr;
            if (it->objectName() == name)
                return it;
            for (QQuickItem *child : it->childItems())
                if (QQuickItem *hit = walk(child, name))
                    return hit;
            return nullptr;
        };
        auto find = [&](const char *name) { return walk(window->contentItem(), QLatin1String(name)); };
        auto *search = win->findChild<SearchController *>();
        const auto type = [&](const char *text) { // QTest::keyClicks is QWidget's
            for (const char *c = text; *c; ++c)
                QTest::keyClick(window, *c);
        };
        QQuickItem *row = find("paneRow"), *box = find("pathSearchBox"), *magnifier = find("pathSearch");
        QVERIFY(row && box && magnifier);
        QQuickItem *path = box->parentItem()->childItems().first();
        // at rest: the path, a magnifier at its end
        QVERIFY(path->isVisible() && !box->isVisible() && magnifier->isVisible());
        QVERIFY(magnifier->mapToItem(path, QPointF(magnifier->width(), 0)).x() <= path->width() + 0.5);
        const QRectF pathRect(path->mapToScene(QPointF(0, 0)), path->size());
        // the magnifier: the same box, as wide, is the search with the keyboard
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, magnifier->mapToScene(QPointF(magnifier->width() / 2, magnifier->height() / 2)).toPoint());
        QTRY_VERIFY(box->isVisible() && box->property("typing").toBool());
        QVERIFY(!path->isVisible());
        QCOMPARE(QRectF(box->mapToScene(QPointF(0, 0)), box->size()), pathRect);
        type("item");
        QCOMPARE(search->text(), QStringLiteral("item"));
        // a query keeps the box without the keyboard
        find("list")->forceActiveFocus();
        QTRY_VERIFY(!box->property("typing").toBool());
        QVERIFY(box->isVisible());
        // Esc with a query empties it and keeps it; Esc in the empty box brings the path back
        QMetaObject::invokeMethod(row, "openSearch");
        QTRY_VERIFY(box->property("typing").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(search->text().isEmpty());
        QVERIFY(box->isVisible() && box->property("typing").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(path->isVisible());
        QVERIFY(!box->isVisible());
        // the ×: cleared, the path back
        QMetaObject::invokeMethod(row, "openSearch");
        QTRY_VERIFY(box->isVisible());
        type("abc");
        QQuickItem *close = find("pathSearchClose");
        QVERIFY(close && close->isVisible());
        QSignalSpy closed(row, SIGNAL(searchClosed()));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
        QCOMPARE(closed.count(), 1);
        QVERIFY(search->text().isEmpty());
        find("list")->forceActiveFocus();
        QTRY_VERIFY(path->isVisible());
        // opened and left empty: the path again
        QMetaObject::invokeMethod(row, "openSearch");
        QTRY_VERIFY(box->isVisible());
        find("list")->forceActiveFocus();
        QTRY_VERIFY(path->isVisible());
        QVERIFY(!box->isVisible());
        // typing a path: never the search
        QMetaObject::invokeMethod(row, "openSearch");
        type("q");
        QVERIFY(box->isVisible());
        win->findChild<PathBarModel *>()->edit();
        QTRY_VERIFY(!box->isVisible());
        QVERIFY(path->isVisible());
    }
};

QTEST_MAIN(TstToolbar)
#include "tst_toolbar.moc"
