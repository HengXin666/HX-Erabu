// TabsModel and PanesController without a listing: the tabs on top of one side or two as Arke's
// crates/app/src/workspace/tabs.rs, sides.rs and panes.rs keep them, with the cases of Arke's own tests
// (crates/app/src/tests/tabs.rs, sides.rs, tabs_and_panes.rs) that do not need a window
#include "FolderCompare.h"
#include "PanesController.h"
#include "TabsModel.h"

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QStringList folders(const TabsModel *m)
{
    QStringList out;
    for (const TabsModel::Tab &t : m->tabs())
        out.append(t.folder());
    return out;
}

} // namespace

class TstPanes : public QObject
{
    Q_OBJECT
private slots:
    // tabs.rs tab_order_tests::indices_follow_the_moved_tab
    void indexAfterMove()
    {
        for (int len = 1; len < 6; ++len)
            for (int from = 0; from < len; ++from)
                for (int to = 0; to < len; ++to) {
                    QList<int> order;
                    for (int k = 0; k < len; ++k)
                        order.append(k);
                    order.move(from, to);
                    for (int ix = 0; ix < len; ++ix)
                        QCOMPARE(order.at(TabsModel::indexAfterMove(ix, from, to)), ix);
                }
    }

    // tabs.rs open_child_tab / child_slot: after the opener, a background run in the order it was opened
    void childTabsAfterTheOpener()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.openFolderTab(QStringLiteral("/z"), false);
        p.openChildTab(QStringLiteral("/b"), false);
        p.openChildTab(QStringLiteral("/c"), false);
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/a"), QStringLiteral("/b"), QStringLiteral("/c"), QStringLiteral("/z")}));
        QCOMPARE(p.left()->current(), 0);
        p.openChildTab(QStringLiteral("/d"), true);
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/a"), QStringLiteral("/b"), QStringLiteral("/c"), QStringLiteral("/d"), QStringLiteral("/z")}));
        QCOMPARE(p.left()->current(), 3);
        p.openChildTab(QStringLiteral("/e"), false); // a new opener: right after it
        QCOMPARE(p.left()->folderAt(4), QStringLiteral("/e"));
        p.openChildTab(QStringLiteral("/b"), false); // one tab per folder: no second /b
        QCOMPARE(p.left()->count(), 6);
    }

    // tabs.rs navigate_active: a pinned tab keeps its folder, a step elsewhere opens a tab beside it
    void pinnedTabKeepsItsFolder()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.openFolderTab(QStringLiteral("/z"), false);
        p.togglePin(0, 0);
        QVERIFY(p.left()->at(0).pinned);
        p.record(QStringLiteral("/a/b"));
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/a"), QStringLiteral("/a/b"), QStringLiteral("/z")}));
        QCOMPARE(p.left()->current(), 1);
        QCOMPARE(p.folder(), QStringLiteral("/a/b"));
        p.record(QStringLiteral("/a/b/c")); // not pinned: goes there in place
        QCOMPARE(p.left()->count(), 3);
    }

    // tab_rename.rs: only a pinned tab takes a name; nothing or the folder's name brings the folder's back; unpinning drops it
    void pinnedTabName()
    {
        PanesController p;
        p.reset(QStringLiteral("/a/src"));
        p.left()->rename(0, QStringLiteral("x"));
        QCOMPARE(p.left()->titleAt(0), QStringLiteral("src"));
        p.togglePin(0, 0);
        p.left()->rename(0, QStringLiteral("  代码 "));
        QCOMPARE(p.left()->titleAt(0), QStringLiteral("代码"));
        QCOMPARE(p.left()->data(p.left()->index(0), TabsModel::TitleRole).toString(), QStringLiteral("代码"));
        p.left()->rename(0, QStringLiteral("src"));
        QCOMPARE(p.left()->at(0).name, QString());
        p.left()->rename(0, QStringLiteral("代码"));
        p.togglePin(0, 0);
        QCOMPARE(p.left()->titleAt(0), QStringLiteral("src"));
    }

    // palette_overlay.rs open_beside: folders let go on the split button
    void openBesideFromTheSplitButton()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.openBeside({QStringLiteral("/b")});
        QVERIFY(p.split());
        QCOMPARE(p.activeSide(), 1);
        QCOMPARE(p.sideFolder(0), QStringLiteral("/a"));
        QCOMPARE(p.sideFolder(1), QStringLiteral("/b"));
        p.openBeside({QStringLiteral("/c"), QStringLiteral("/d")}); // the first here (right), the second beside (left)
        QCOMPARE(p.sideFolder(1), QStringLiteral("/c"));
        QCOMPARE(p.sideFolder(0), QStringLiteral("/d"));
        QCOMPARE(p.activeSide(), 0);
        QCOMPARE(p.left()->count(), 1); // stepped in place, not a new tab
    }

    // arke_core compare.rs tests: unique by name without case, newer / older past 2 s, else differs by size
    void compareFolders()
    {
        using namespace erabu::compare;
        const qint64 t0 = 1'700'000'000'000;
        const Result r = compare::compare(
            {{QStringLiteral("same.txt"), false, 1, t0}, {QStringLiteral("changed.txt"), false, 1, t0},
             {QStringLiteral("left.txt"), false, 1, t0}, {QStringLiteral("sub"), true, 0, t0},
             {QStringLiteral("new.txt"), false, 1, t0 + 5000}, {QStringLiteral("near.txt"), false, 1, t0 + 1500},
             {QStringLiteral("kind"), true, 0, t0}},
            {{QStringLiteral("same.txt"), false, 1, t0}, {QStringLiteral("Changed.txt"), false, 2, t0},
             {QStringLiteral("right.txt"), false, 1, t0}, {QStringLiteral("new.txt"), false, 1, t0},
             {QStringLiteral("near.txt"), false, 1, t0}, {QStringLiteral("kind"), false, 3, t0}});
        QCOMPARE(r.left.value(QStringLiteral("changed.txt")), QStringLiteral("differs"));
        QCOMPARE(r.right.value(QStringLiteral("Changed.txt")), QStringLiteral("differs"));
        QCOMPARE(r.left.value(QStringLiteral("left.txt")), QStringLiteral("unique"));
        QCOMPARE(r.left.value(QStringLiteral("sub")), QStringLiteral("unique"));
        QCOMPARE(r.right.value(QStringLiteral("right.txt")), QStringLiteral("unique"));
        QCOMPARE(r.left.value(QStringLiteral("new.txt")), QStringLiteral("newer"));
        QCOMPARE(r.right.value(QStringLiteral("new.txt")), QStringLiteral("older"));
        QVERIFY(!r.left.contains(QStringLiteral("near.txt"))); // within the tolerance, same size
        QVERIFY(!r.left.contains(QStringLiteral("same.txt")));
        QCOMPARE(r.left.value(QStringLiteral("kind")), QStringLiteral("differs"));
        QCOMPARE(r.left.size(), qsizetype(5));
        QCOMPARE(r.right.size(), qsizetype(4));
    }

    void historyPerTab()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.record(QStringLiteral("/a/b"));
        QVERIFY(p.canBack());
        p.newTab(); // on the folder in use, at the end, in front
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/a/b"), QStringLiteral("/a/b")}));
        QCOMPARE(p.left()->current(), 1);
        QVERIFY(!p.canBack()); // a new tab starts its own history
        p.record(QStringLiteral("/c"));
        p.activateTab(0, 0);
        QCOMPARE(p.folder(), QStringLiteral("/a/b"));
        QCOMPARE(p.back(), QStringLiteral("/a"));
        QVERIFY(p.canForward());
        p.record(QStringLiteral("/d")); // a new step drops the ones after it
        QVERIFY(!p.canForward());
        p.activateTab(0, 1);
        QCOMPARE(p.back(), QStringLiteral("/a/b"));
    }

    // tabs.rs ctrl_tab_and_ctrl_shift_tab_cycle_in_tab_order_and_wrap, on_key_down
    void cycleAndNumbers()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.openFolderTab(QStringLiteral("/b"), true);
        p.openFolderTab(QStringLiteral("/c"), true);
        p.selectTab(1);
        QCOMPARE(p.left()->current(), 0);
        p.prevTab(); // back from the first wraps to the last, like a browser
        QCOMPARE(p.left()->current(), 2);
        p.prevTab();
        QCOMPARE(p.left()->current(), 1);
        p.nextTab();
        p.nextTab();
        QCOMPARE(p.left()->current(), 0);
        p.selectTab(9); // the last tab
        QCOMPARE(p.left()->current(), 2);
        p.selectTab(5); // no 5th tab: nothing
        QCOMPARE(p.left()->current(), 2);
    }

    // one tab per folder: the tab on it comes forward, in the background it flashes
    void oneTabPerFolder()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.openFolderTab(QStringLiteral("/b"), false);
        QCOMPARE(p.left()->count(), 2);
        QCOMPARE(p.left()->current(), 0);
        QSignalSpy flash(&p, &PanesController::tabFlash);
        p.openFolderTab(QStringLiteral("/b/"), false);
        QCOMPARE(p.left()->count(), 2);
        QCOMPARE(flash.count(), 1);
        p.openFolderTab(QStringLiteral("/b"), true);
        QCOMPARE(p.left()->current(), 1);
    }

    // tabs.rs close_tab / take_tab: the next tab takes the closed one's place, else the last; the last tab closes
    // the window; Ctrl+Shift+T brings it back where it was with its history
    void closeAndReopen()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.openFolderTab(QStringLiteral("/b"), true);
        p.record(QStringLiteral("/b/x"));
        p.openFolderTab(QStringLiteral("/c"), false);
        QCOMPARE(p.left()->current(), 1);
        p.closeActive();
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/a"), QStringLiteral("/c")}));
        QCOMPARE(p.folder(), QStringLiteral("/c")); // the one after it came in its place
        QVERIFY(p.canReopen());
        p.reopenClosed();
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/a"), QStringLiteral("/b/x"), QStringLiteral("/c")}));
        QCOMPARE(p.left()->current(), 1);
        QCOMPARE(p.back(), QStringLiteral("/b")); // with its Back history
        QVERIFY(!p.canReopen());

        PanesController one;
        one.reset(QStringLiteral("/a"));
        QSignalSpy last(&one, &PanesController::lastTabClosed);
        one.closeActive();
        QCOMPARE(last.count(), 1);
        QCOMPARE(one.left()->count(), 1); // the window decides; the tab is still there
    }

    // pinned tabs stay first and among themselves (tabs.rs toggle_pin, clamp_move, put_tab); the menu's close rows
    // spare them
    void pins()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        p.openFolderTab(QStringLiteral("/b"), false);
        p.openFolderTab(QStringLiteral("/c"), true);
        p.togglePin(0, 2);
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/c"), QStringLiteral("/a"), QStringLiteral("/b")}));
        QCOMPARE(p.left()->current(), 0); // the same tab in front
        QCOMPARE(p.moveTab(0, 2, 0), 1);   // an unpinned tab can't go before the pinned ones
        QCOMPARE(p.moveTab(0, 0, 2), 0);   // nor a pinned one after them
        p.newTab();
        QCOMPARE(p.left()->count(), 4);
        QVERIFY(!p.left()->at(3).pinned);
        p.closeOtherTabs(0, 3);
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/c"), QStringLiteral("/c")}));
        p.togglePin(0, 0); // unpinned: just after the pinned ones (none)
        QVERIFY(!p.left()->at(0).pinned);
    }

    void closeRows()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        for (const char *f : {"/b", "/a/", "/c", "/b"})
            p.left()->open(QString::fromLatin1(f), p.left()->count(), false, 100 + p.left()->count());
        QCOMPARE(p.left()->count(), 5);
        // tabs.rs duplicate_tabs: of the tabs on one folder the first stays, the current one always
        p.activateTab(0, 2); // the second "/a"
        p.closeDuplicateTabs();
        QCOMPARE(folders(p.left()), (QStringList{QStringLiteral("/b"), QStringLiteral("/a"), QStringLiteral("/c")}));
        QCOMPARE(p.folder(), QStringLiteral("/a"));
        p.closeTabsAfter(0, 0);
        QCOMPARE(folders(p.left()), QStringList{QStringLiteral("/b")});
        p.reopenClosed(); // one at a time, the last closed first
        QCOMPARE(p.left()->count(), 2);
        p.closeAllTabs(QStringLiteral("/home/u")); // nothing pinned: one tab on the home folder stays
        QCOMPARE(folders(p.left()), QStringList{QStringLiteral("/home/u")});
    }

    // sides.rs open_sides / close_sides / take_tab / move_to_side / swap_sides, panes.rs same_folder_beside
    void sides()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        QSignalSpy folderOf(&p, &PanesController::sideFolderChanged);
        p.toggleSplit(); // a right side on the same folder, in use
        QVERIFY(p.split());
        QCOMPARE(p.activeSide(), 1);
        QCOMPARE(p.sideFolder(1), QStringLiteral("/a"));
        QVERIFY(!folderOf.isEmpty());
        QCOMPARE(folderOf.last().at(0).toInt(), 1);
        p.toggleSplit(); // unused since: the tab it opened closes, nothing is left behind (Arke #796)
        QVERIFY(!p.split());
        QCOMPARE(p.left()->count(), 1);
        QVERIFY(!p.canReopen());

        p.toggleSplit();
        p.record(QStringLiteral("/r"));
        p.newTab(); // on the side in use
        QCOMPARE(p.right()->count(), 2);
        QCOMPARE(p.left()->count(), 1);
        QCOMPARE(p.peerFolder(), QStringLiteral("/a"));
        p.selectTab(1); // Ctrl+1 on the strip in use
        QCOMPARE(p.right()->current(), 0);
        p.swapSides(); // the tabs change sides, the one in use stays in use
        QCOMPARE(p.activeSide(), 0);
        QCOMPARE(p.left()->count(), 2);
        QCOMPARE(p.folder(), QStringLiteral("/r"));
        p.sameFolderInOtherPane();
        QCOMPARE(p.sideFolder(1), QStringLiteral("/r"));
        QCOMPARE(p.activeSide(), 0);

        // the right side's last tab closed: one side again
        p.activateSide(1);
        p.closeActive();
        QVERIFY(!p.split());
        QCOMPARE(p.activeSide(), 0);
        QCOMPARE(p.left()->count(), 2);

        // a tab moved to the other side with one side opens a right side with it
        p.moveToSide(0, 1, 1);
        QVERIFY(p.split());
        QCOMPARE(p.right()->count(), 1);
        QCOMPARE(p.activeSide(), 1);
        // closing the split puts every tab on one side, the left side's first, the one in use in front
        p.toggleSplit();
        QVERIFY(!p.split());
        QCOMPARE(p.left()->count(), 2);
        QCOMPARE(p.left()->current(), 1);
        // the left side's last tab closed: the right side's tabs are the window's tabs
        p.moveToSide(0, 0, 1);
        p.activateSide(0);
        QCOMPARE(p.left()->count(), 1);
        p.closeActive();
        QVERIFY(!p.split());
        QCOMPARE(p.left()->count(), 1);
    }

    // saved.rs pane_navigated: with synchronized browsing a step into a subfolder or up repeats in the other side
    void syncedBrowsing()
    {
        QTemporaryDir d;
        QVERIFY(d.isValid());
        QDir(d.path()).mkpath(QStringLiteral("l/sub"));
        QDir(d.path()).mkpath(QStringLiteral("r/sub"));
        const QString l = d.filePath(QStringLiteral("l")), r = d.filePath(QStringLiteral("r"));
        PanesController p;
        p.reset(l);
        p.setSynced(true);
        QVERIFY(!p.synced()); // one side: nothing to sync with
        p.toggleSplit();
        p.record(r);
        p.activateSide(0);
        p.setSynced(true);
        QVERIFY(p.synced());
        p.record(l + QStringLiteral("/sub"));
        QCOMPARE(p.sideFolder(1), r + QStringLiteral("/sub"));
        p.record(l);
        QCOMPARE(p.sideFolder(1), r);
        p.record(l + QStringLiteral("/gone"));
        QCOMPARE(p.sideFolder(1), r); // not there: that side stays
    }

    void session()
    {
        QTemporaryDir d;
        const QString a = d.filePath(QStringLiteral("a")), b = d.filePath(QStringLiteral("b"));
        QDir().mkpath(a);
        QDir().mkpath(b);
        PanesController p;
        p.reset(a);
        p.openFolderTab(b, false);
        p.togglePin(0, 1);
        p.left()->rename(0, QStringLiteral("工作")); // the pinned tab, now first
        p.toggleSplit();
        p.record(b);
        p.setRatio(0.3);
        p.setPreviewOn(true);
        const QJsonObject saved = p.save();

        PanesController q;
        QVERIFY(q.restore(saved, [](const QString &f) { return QDir(f).exists(); }));
        QVERIFY(q.split());
        QCOMPARE(folders(q.left()), (QStringList{b, a}));
        QVERIFY(q.left()->at(0).pinned);
        QCOMPARE(q.left()->titleAt(0), QStringLiteral("工作"));
        QCOMPARE(q.sideFolder(1), b);
        QCOMPARE(q.activeSide(), 1);
        QCOMPARE(q.ratio(), 0.3);
        QVERIFY(q.previewOn());

        // folders gone since are left out; none left: nothing restored
        QVERIFY(q.restore(saved, [&](const QString &f) { return f == a; }));
        QVERIFY(!q.split());
        QCOMPARE(folders(q.left()), QStringList{a});
        QVERIFY(!q.restore(saved, [](const QString &) { return false; }));
    }

    void menuRows()
    {
        PanesController p;
        p.reset(QStringLiteral("/a"));
        QVariantMap m = p.tabMenu(0, 0);
        QVERIFY(!m.value(QStringLiteral("closeOthers")).toBool());
        QVERIFY(!m.value(QStringLiteral("toOtherSide")).toBool()); // alone: its side would be gone
        QVERIFY(!m.value(QStringLiteral("reopen")).toBool());
        p.openFolderTab(QStringLiteral("/b"), true);
        m = p.tabMenu(0, 1);
        QVERIFY(m.value(QStringLiteral("closeOthers")).toBool());
        QVERIFY(!m.value(QStringLiteral("closeAfter")).toBool());
        QVERIFY(m.value(QStringLiteral("toOtherSide")).toBool());
        QVERIFY(!m.value(QStringLiteral("unsplit")).toBool());
        p.copyToOtherSide(0, 1);
        QVERIFY(p.split());
        QCOMPARE(p.sideFolder(1), QStringLiteral("/b"));
        QVERIFY(p.tabMenu(1, 0).value(QStringLiteral("unsplit")).toBool());
    }
};

QTEST_GUILESS_MAIN(TstPanes)
#include "tst_panes.moc"
