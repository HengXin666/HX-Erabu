// qml/components/window/*.qml alone, offscreen: the tab strips over two sides (SplitPanes, WindowTabBar, WindowTab)
// and one full file view per side (SideView on the file list's DetailsView / IconView, each side on its own FolderModel
// and ListColumns), on a PanesController. The components are put in a HxErabu module of their own here, as tst_listui
// does, with the C++ types they use. Presses reach the controller only through
// the components' signals, wired here as WindowFrame.qml wires them. ERABU_SHOT_DIR=dir saves the window light and dark.
#include "FolderModel.h"
#include "ListColumns.h"
#include "ListOps.h"
#include "ListStatus.h"
#include "PanesController.h"

#include <HxUi/HxUi.h>

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

using namespace erabu;

class TstWindowUi : public QObject
{
    Q_OBJECT
    QTemporaryDir m_mods, m_dirs[2];
    FolderModel m_files[2];
    ListColumns m_columns[2];

    static bool settle(FolderModel &m)
    {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 10000) {
            QTest::qWait(20);
            if (!m.loading() && m.rowCount() > 0)
                return true;
        }
        return false;
    }

private slots:
    void initTestCase()
    {
        // the module: the file list's components and the window's (WindowFrame needs the app's singletons: not here)
        QVERIFY(QDir().mkpath(m_mods.filePath(QStringLiteral("HxErabu"))));
        QByteArray qmldir = "module HxErabu\n";
        // of the archive's, only the card a side shows over an archive that can't be changed (SideView)
        for (const char *area : {"list", "window", "archive"}) {
            QDirIterator it(QStringLiteral(ERABU_QML_DIR "/components/") + QLatin1String(area), {QStringLiteral("*.qml")});
            while (it.hasNext()) {
                const QFileInfo f(it.next());
                if (f.completeBaseName() == QLatin1String("WindowFrame")
                    || (qstrcmp(area, "archive") == 0 && f.completeBaseName() != QLatin1String("FixedArchiveDrop")))
                    continue;
                QVERIFY(QFile::copy(f.filePath(), m_mods.filePath(QStringLiteral("HxErabu/") + f.fileName())));
                const QByteArray type = f.completeBaseName().toUtf8();
                qmldir += (type == "ListStyle" ? "singleton " : "") + type + " 1.0 " + f.fileName().toUtf8() + "\n";
            }
        }
        QFile q(m_mods.filePath(QStringLiteral("HxErabu/qmldir")));
        QVERIFY(q.open(QIODevice::WriteOnly));
        q.write(qmldir);
        q.close();
        qmlRegisterSingletonType<ListOps>("HxErabu", 1, 0, "ListOps", [](QQmlEngine *, QJSEngine *) -> QObject * { return new ListOps; });
        qmlRegisterType<ListStatus>("HxErabu", 1, 0, "ListStatus");
        // each side a folder of three
        for (int s = 0; s < 2; ++s) {
            for (const char *name : {"a.txt", "b.txt", "c.txt"}) {
                QFile f(m_dirs[s].filePath(QLatin1String(name)));
                QVERIFY(f.open(QIODevice::WriteOnly));
                f.write(QByteArray(100 * (s + 1), 'x'));
            }
            m_files[s].setFolder(m_dirs[s].path());
            QVERIFY(settle(m_files[s]));
            QCOMPARE(m_files[s].rowCount(), 3);
        }
    }

    void stripsAndSides()
    {
        PanesController panes;
        panes.reset(QStringLiteral("/home/u/文档"));
        panes.openFolderTab(QStringLiteral("/home/u/下载"), false);
        panes.openFolderTab(QStringLiteral("/tmp"), false);
        panes.togglePin(0, 2);

        QQmlEngine engine;
        engine.addImportPath(m_mods.path());
        engine.rootContext()->setContextProperty(QStringLiteral("panes"), &panes);
        engine.rootContext()->setContextProperty(QStringLiteral("files0"), &m_files[0]);
        engine.rootContext()->setContextProperty(QStringLiteral("files1"), &m_files[1]);
        engine.rootContext()->setContextProperty(QStringLiteral("cols0"), &m_columns[0]);
        engine.rootContext()->setContextProperty(QStringLiteral("cols1"), &m_columns[1]);
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import QtQml.Models
            import HxUi
            import HxErabu
            B.ApplicationWindow {
                id: root
                width: 900; height: 360; visible: true
                color: Theme.background
                function setMode(m) { Theme.mode = m }
                SplitPanes {
                    id: split
                    objectName: "split"
                    anchors.fill: parent
                    split: panes.split
                    ratio: panes.ratio
                    activeSide: panes.activeSide
                    onRatioEdited: r => panes.ratio = r
                    onRatioReset: panes.resetRatio()
                    onSideActivated: s => panes.activateSide(s)
                    header: WindowTabBar {
                        objectName: "strip" + side
                        model: side === 1 ? panes.right : panes.left
                        inUse: !panes.split || panes.activeSide === side
                        onActivated: (i, clicks) => panes.activateTab(side, i)
                        onCloseRequested: i => panes.closeTab(side, i)
                        onPinClicked: i => panes.togglePin(side, i)
                        onNewTabRequested: panes.newTabOn(side)
                        onMoveRequested: (from, to) => panes.moveTab(side, from, to)
                    }
                }
                Instantiator {
                    model: 2
                    delegate: SideView {
                        required property int index
                        objectName: "side" + index
                        sideIndex: index
                        pane: QtObject { property var files: index === 1 ? files1 : files0; property var columns: index === 1 ? cols1 : cols0; property bool grouped: false; property string folder: files.folder; property string view: index === 1 ? "grid" : "list"; property int iconSize: 64 }
                        parent: split.slot(index)
                        anchors.fill: parent
                    }
                }
            })",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto find = [&](const QString &name) { return win->findChild<QQuickItem *>(name); };
        const auto tabsOf = [&](QQuickItem *strip) {
            // the visual tree: a ListView's delegates are not its QObject children
            QList<QQuickItem *> out, todo{strip};
            while (!todo.isEmpty()) {
                QQuickItem *it = todo.takeLast();
                todo += it->childItems();
                if (it->isVisible() && it->property("closeShown").isValid())
                    out.append(it);
            }
            std::sort(out.begin(), out.end(), [](QQuickItem *a, QQuickItem *b) {
                return a->mapToScene({0, 0}).x() < b->mapToScene({0, 0}).x();
            });
            return out;
        };
        QQuickItem *left = find(QStringLiteral("strip0"));
        QVERIFY(left);
        QTRY_COMPARE(tabsOf(left).size(), 3);
        QCOMPARE(tabsOf(left).at(0)->property("title").toString(), QStringLiteral("tmp")); // pinned first
        QVERIFY(tabsOf(left).at(0)->property("pinned").toBool());

        const auto click = [&](QQuickItem *item, Qt::MouseButton button = Qt::LeftButton) {
            const QPointF at = item->mapToScene(QPointF(item->width() / 3, item->height() / 2));
            QTest::mouseClick(window, button, Qt::NoModifier, at.toPoint());
        };
        click(tabsOf(left).at(2)); // 下载
        QTRY_COMPARE(panes.folder(), QStringLiteral("/home/u/下载"));
        click(tabsOf(left).at(1), Qt::MiddleButton); // middle click closes 文档
        QTRY_COMPARE(panes.left()->count(), 2);
        QVERIFY(panes.canReopen());
        click(tabsOf(left).at(0), Qt::MiddleButton); // not a pinned tab
        QTest::qWait(50);
        QCOMPARE(panes.left()->count(), 2);

        panes.toggleSplit();
        QTRY_VERIFY(find(QStringLiteral("strip1")) && find(QStringLiteral("strip1"))->isVisible());
        QTRY_COMPARE(tabsOf(find(QStringLiteral("strip1"))).size(), 1);
        // each side its own full view, both drawn, neither moved when the other side comes in use
        QQuickItem *side0 = find(QStringLiteral("side0")), *side1 = find(QStringLiteral("side1"));
        QVERIFY(side0 && side1);
        QTRY_VERIFY(side0->isVisible() && side1->isVisible());
        QVERIFY(side0->property("item").value<QQuickItem *>());
        QVERIFY(side1->property("grid").toBool());
        QQuickItem *view0 = side0->property("item").value<QQuickItem *>();
        // a press in the left side makes it the side in use
        QQuickItem *slot0 = find(QStringLiteral("split"))->property("leftSlot").value<QQuickItem *>();
        QVERIFY(slot0);
        click(slot0);
        QTRY_COMPARE(panes.activeSide(), 0);
        QCOMPARE(side0->property("item").value<QQuickItem *>(), view0); // the same view, not handed over
        QVERIFY(side1->isVisible());
        QCOMPARE(qRound(find(QStringLiteral("split"))->property("leftWidth").toReal()), qRound(window->width() * 0.5));

        // each side keeps its own selection while the other side is in use (sides.rs: each Side owns its Explorer)
        QQuickItem *view1 = side1->property("item").value<QQuickItem *>();
        QVERIFY(view1 && view1 != view0);
        const auto selectionOf = [](QQuickItem *view) {
            QVariantList rows = view->property("selection").toList();
            QList<int> out;
            for (const QVariant &r : rows)
                out.append(r.toInt());
            return out;
        };
        QVERIFY(QMetaObject::invokeMethod(view0, "setSelection", Q_ARG(QVariant, QVariant(QVariantList({1})))));
        QVERIFY(QMetaObject::invokeMethod(view1, "setSelection", Q_ARG(QVariant, QVariant(QVariantList({0, 2})))));
        QCOMPARE(selectionOf(view0), QList<int>({1}));
        QCOMPARE(selectionOf(view1), QList<int>({0, 2}));
        panes.activateSide(1);
        QTRY_COMPARE(panes.activeSide(), 1);
        QCOMPARE(side0->property("item").value<QQuickItem *>(), view0);
        QCOMPARE(side1->property("item").value<QQuickItem *>(), view1);
        QCOMPARE(selectionOf(view0), QList<int>({1}));
        QCOMPARE(selectionOf(view1), QList<int>({0, 2}));
        panes.activateSide(0);
        QTRY_COMPARE(panes.activeSide(), 0);
        QCOMPARE(selectionOf(view0), QList<int>({1}));
        QCOMPARE(selectionOf(view1), QList<int>({0, 2}));

        const QString dir = qEnvironmentVariable("ERABU_SHOT_DIR");
        if (!dir.isEmpty()) {
            QDir().mkpath(dir);
            for (const char *mode : {"light", "dark"}) {
                QVERIFY(QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QString::fromLatin1(mode))));
                QTest::qWait(250);
                QVERIFY(window->grabWindow().save(dir + QStringLiteral("/window-split-%1.png").arg(QLatin1String(mode))));
            }
        }
        // too narrow for two: only the side in use is drawn
        window->setWidth(500);
        QTRY_VERIFY(!find(QStringLiteral("strip1"))->isVisible() || !find(QStringLiteral("strip1"))->parentItem()->isVisible());
    }
    // the tabs in the title bar (TitleTabs; Arke workspace/title_bar.rs:163-188 title_part, :224-319): one strip over
    // the one side; with two drawn, each side's over it, meeting over the divider
    void titleTabs()
    {
        PanesController panes;
        panes.reset(QStringLiteral("/home/u/文档"));
        panes.openFolderTab(QStringLiteral("/tmp"), false);
        QQmlEngine engine;
        engine.addImportPath(m_mods.path());
        engine.rootContext()->setContextProperty(QStringLiteral("panes"), &panes);
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import HxErabu
            B.ApplicationWindow {
                width: 900; height: 48; visible: true
                color: Theme.background
                TitleTabs {
                    objectName: "tabs"
                    anchors.fill: parent
                    split: panes.split
                    twoDrawn: panes.split
                    activeSide: panes.activeSide
                    leftWidth: 400
                    strip: Component {
                        WindowTabBar {
                            objectName: "title-strip" + side
                            model: side === 1 ? panes.right : panes.left
                            onNewTabRequested: panes.newTabOn(side)
                        }
                    }
                }
            })",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *tabs = win->findChild<QQuickItem *>(QStringLiteral("tabs"));
        QVERIFY(tabs);
        auto strip = [&](int side) { return tabs->property(side ? "rightStrip" : "leftStrip").value<QQuickItem *>(); };
        QTRY_VERIFY(strip(0));
        QVERIFY(!strip(1));
        QCOMPARE(qRound(strip(0)->width()), 900); // one side: the whole row
        QVERIFY(strip(0)->height() <= window->height());
        panes.toggleSplit();
        QTRY_VERIFY(strip(1));
        QCOMPARE(qRound(strip(0)->width()), 400); // up to the divider
        QCOMPARE(qRound(strip(1)->mapToItem(tabs, QPointF(0, 0)).x()), 401);
        QCOMPARE(qRound(strip(1)->mapToItem(tabs, QPointF(0, 0)).x() + strip(1)->width()), 900);
        QVERIFY(strip(1)->isVisible());
        panes.toggleSplit();
        QTRY_VERIFY(!strip(1));
        QCOMPARE(qRound(strip(0)->width()), 900);
    }
};

QTEST_MAIN(TstWindowUi)
#include "tst_windowui.moc"
