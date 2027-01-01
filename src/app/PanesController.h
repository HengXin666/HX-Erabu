// The window's skeleton, as Arke lays it out with the tabs on top (crates/app/src/workspace/sides.rs, tabs.rs,
// panes.rs): one side, or two beside each other (the left and the right pane), each with a tab strip of its own;
// the side in use takes the keys and its tab's folder is the one the toolbar, menus and preview act on.
// Also the preview pane's switch (Arke's Preview button, settings.preview_pane) and the divider's place.
// Logic only, no listing and no QML: Picker lists each side's folder (Pane) and follows `sideFolderChanged`;
// qml/components/window/*.qml draw it through the properties and call back through the invokables.
#pragma once

#include "TabsModel.h"

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>

#include <functional>

namespace erabu {

class PanesController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Picker.panes")
    Q_PROPERTY(erabu::TabsModel *left READ left CONSTANT)
    Q_PROPERTY(erabu::TabsModel *right READ right CONSTANT)
    // two sides beside each other (the right one has tabs)
    Q_PROPERTY(bool split READ split NOTIFY splitChanged)
    // the side in use: 0 left, 1 right
    Q_PROPERTY(int activeSide READ activeSide NOTIFY activeSideChanged)
    Q_PROPERTY(erabu::TabsModel *activeTabs READ activeTabs NOTIFY activeSideChanged)
    // the left side's share of the width (Arke Pair::ratio), 0.5 by default
    Q_PROPERTY(qreal ratio READ ratio WRITE setRatio NOTIFY ratioChanged)
    Q_PROPERTY(bool previewOn READ previewOn WRITE setPreviewOn NOTIFY previewOnChanged)
    // synchronized browsing (Ctrl+Shift+S, Arke Pair::synced)
    Q_PROPERTY(bool synced READ synced WRITE setSynced NOTIFY syncedChanged)
    Q_PROPERTY(bool canReopen READ canReopen NOTIFY closedChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(bool canBack READ canBack NOTIFY folderChanged)
    Q_PROPERTY(bool canForward READ canForward NOTIFY folderChanged)

public:
    // a closed tab (tabs.rs ClosedTab) as Ctrl+Shift+T brings it back
    struct Closed {
        QStringList history;
        qsizetype pos = -1;
        int at = 0;
        bool right = false;
        bool pinned = false;
        QString name;
        bool shown = false;
        bool withPrevious = false; // closed in one go with the one before it (Together::WithPrevious)
    };

    explicit PanesController(QObject *parent = nullptr);

    TabsModel *left() { return &m_sides[0]; }
    TabsModel *right() { return &m_sides[1]; }
    TabsModel *side(int s) { return &m_sides[qBound(0, s, 1)]; }
    const TabsModel *side(int s) const { return &m_sides[qBound(0, s, 1)]; }
    TabsModel *activeTabs() { return side(m_active); }
    bool split() const { return m_sides[1].count() > 0 && m_sides[0].count() > 0; }
    int activeSide() const { return m_active; }
    qreal ratio() const { return m_ratio; }
    void setRatio(qreal r);
    bool previewOn() const { return m_previewOn; }
    void setPreviewOn(bool on);
    bool synced() const { return m_synced; }
    void setSynced(bool on);
    bool canReopen() const { return !m_closed.isEmpty(); }
    QString folder() const { return side(m_active)->currentFolder(); }
    bool canBack() const;
    bool canForward() const;
    Q_INVOKABLE QString sideFolder(int s) const { return side(s)->currentFolder(); }
    // whether closing the last tab shuts the window (Arke LastTabAction::CloseWindow, the default)
    int closedCount() const { return int(m_closed.size()); }

    // one tab on `folder`, one side, nothing to reopen: a new portal request or a window without a session
    Q_INVOKABLE void reset(const QString &folder);

    // --- navigation of the side in use (Picker goes through these, so each tab keeps its own history) ---
    // the side in use went to `folder` (recorded in its tab's history); with synchronized browsing the other side
    // follows into the same child folder or up (Arke explorer sync: the step repeated, not the path)
    void record(const QString &folder);
    QString back();
    QString forward();
    QString step(int n); // n steps back (n < 0) or forward in the tab in use (navigation.rs:946 history menu)

    // --- tabs (Arke workspace/tabs.rs, sides.rs) ---
    Q_INVOKABLE void activateSide(int s);
    Q_INVOKABLE void activateTab(int s, int i);
    // Ctrl+T / "+" with Arke's new_tab = current folder: a tab on the folder in use at the end of its side
    Q_INVOKABLE void newTab();
    // "+" over side `s`: that side comes in use first (render.rs new_tab_on)
    Q_INVOKABLE void newTabOn(int s);
    // "Open in new tab" and the like (tabs.rs open_folder_tab, one tab per folder on): the tab already on `folder`
    // comes forward instead, or in the background flashes (tabFlash)
    Q_INVOKABLE void openFolderTab(const QString &folder, bool inFront);
    // "Open in new tab" from the content of the tab in use (tabs.rs open_child_tab / child_slot): right after it, and
    // later ones opened in the background from it after the earlier ones, in the order they were opened
    Q_INVOKABLE void openChildTab(const QString &folder, bool inFront);
    // Ctrl+W (tabs.rs close_active / close_side): the tab in use
    Q_INVOKABLE void closeActive();
    // a tab's close button, a middle click, the menu (tabs.rs close_tab): closing the last tab asks the window to close
    Q_INVOKABLE void closeTab(int s, int i);
    // Ctrl+Shift+T (tabs.rs reopen_closed_tab)
    Q_INVOKABLE void reopenClosed();
    // Ctrl+Tab / Ctrl+PageDown, Ctrl+Shift+Tab / Ctrl+PageUp: around the ends of the strip in use
    Q_INVOKABLE void nextTab();
    Q_INVOKABLE void prevTab();
    // Ctrl+1..8: tab N of the strip in use; Ctrl+9 its last one (tabs.rs on_key_down)
    Q_INVOKABLE void selectTab(int n);
    Q_INVOKABLE void duplicateTab(int s, int i);
    Q_INVOKABLE void togglePin(int s, int i);
    Q_INVOKABLE void closeOtherTabs(int s, int i);
    Q_INVOKABLE void closeTabsAfter(int s, int i);
    Q_INVOKABLE void closeDuplicateTabs();
    Q_INVOKABLE void closeAllTabs(const QString &home);
    // dragging a tab along its strip
    Q_INVOKABLE int moveTab(int s, int from, int to);
    // the tab menu's "移到另一侧" / a tab dropped on the other strip (sides.rs move_to_side): before `at` there, at the
    // end for -1; with one side, the tab opens a right side of its own
    Q_INVOKABLE void moveToSide(int s, int i, int toSide, int at = -1);
    // "在另一侧也打开" (sides.rs copy_tab_to_other_side)
    Q_INVOKABLE void copyToOtherSide(int s, int i);
    // which tab-menu rows apply to tab i of side s, for the menu (sidebar/menu.rs tab_menu)
    Q_INVOKABLE QVariantMap tabMenu(int s, int i) const;

    // --- the two sides (sides.rs, panes.rs) ---
    // the split button and toggle_split: a right side on the folder in use, or back to one side keeping the one in use
    Q_INVOKABLE void toggleSplit();
    // the tab menu's "取消拆分" (panes.rs unsplit with the tabs on top: close_sides): one side again, side `keep`'s
    // tab in front
    Q_INVOKABLE void unsplit(int keep) { closeSides(qBound(0, keep, 1)); }
    // swap_panes: the sides change places with their tabs; the one in use stays in use
    Q_INVOKABLE void swapSides();
    // same_folder_in_other_pane: the other side goes to this folder (with one side, it opens beside it)
    Q_INVOKABLE void sameFolderInOtherPane();
    // the divider's double click
    Q_INVOKABLE void resetRatio() { setRatio(0.5); }
    // the folder the side not in use shows (Alt+C / Alt+M copy and move there), empty with one side
    Q_INVOKABLE QString peerFolder() const;
    // folders let go on the split button (context_bar.rs Item::Split DropPlace → palette_overlay.rs open_beside): one
    // folder opens on the other side; two: the first here, the second beside. The side beside comes in use
    Q_INVOKABLE void openBeside(const QStringList &folders);

    // --- the session (Arke session_save.rs / restore.rs: tabs, the side each is on, the one shown, the divider) ---
    QJsonObject save() const;
    // false when `o` holds no tab; folders that are gone are skipped
    bool restore(const QJsonObject &o, const std::function<bool(const QString &)> &exists);

signals:
    void splitChanged();
    void activeSideChanged();
    void ratioChanged();
    void previewOnChanged();
    void syncedChanged();
    void closedChanged();
    // what the side in use shows changed (another tab, another folder, the other side in use)
    void folderChanged();
    // side `s` now shows `folder` (its current tab changed or went somewhere): its pane lists it
    void sideFolderChanged(int s, const QString &folder);
    // the last tab closed: the window closes (Arke's default LastTabAction::CloseWindow)
    void lastTabClosed();
    // a tab asked for again in the background flashes (tabs.rs flash_tab)
    void tabFlash(int s, int i);

private:
    quint64 nextId() { return m_nextId++; }
    void setActive(int s);
    void remember(int s, int i, bool withPrevious = false, bool shown = false);
    void takeTab(int s, int i);
    void settleSides();
    void closeSides(int keep);
    void closeByIds(int s, const QList<quint64> &doomed);
    void wire(int s);

    TabsModel m_sides[2];
    int m_active = 0;
    qreal m_ratio = 0.5;
    bool m_previewOn = false;
    bool m_synced = false;
    quint64 m_nextId = 1;
    // the run of background tabs opened from one tab (tabs.rs opener_run): {opener id, last opened id}
    quint64 m_runOpener = 0, m_runLast = 0;
    void openFolderTabAt(const QString &folder, int at, bool inFront);
    quint64 m_fresh = 0; // the tab the split button just opened on the folder of the other side (Sides::fresh)
    QList<Closed> m_closed;
    bool m_settling = false;
};

} // namespace erabu
