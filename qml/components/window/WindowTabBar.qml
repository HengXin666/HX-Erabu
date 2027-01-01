// A tab strip on top of one side, as Arke's (crates/app/src/workspace/render.rs render_tab_strip / strip_row_end,
// workspace/tabstrip.rs): the side's tabs, each as wide as the strip allows down to WindowTab.minWidth, past that the
// strip scrolls (the wheel too) with a button at each end and the "所有标签页" list; then "+" for a new tab on this side. A tab dragged along
// the strip moves live (tabdrag.rs); let go elsewhere, the strip says where (dragReleased) so the window can put it on
// the other side. Files dropped on a tab go into its folder (Arke #32).
// UI only: `model` is a TabsModel (roles title, folder, pinned, current) or any model with those roles; everything it
// does goes out through the signals. Load it alone with a ListModel (tst_windowui).
import QtQuick
import QtQuick.Layouts
import HxUi

FocusScope {
    id: bar

    property var model: null
    property bool inUse: true      // this side takes the keys
    property int side: 0           // 0 left, 1 right: passed back in the signals' users, not used here
    property int flashIndex: -1    // a tab asked for again in the background (tabs.rs flash_tab)
    property int renameIndex: -1   // the pinned tab whose name is being typed in place

    // --- how it looks ---
    property int barHeight: 38
    property int tabSpacing: Theme.space1
    property int sidePadding: Theme.space2
    property color background: "transparent"
    property Component tabDelegate: null // another WindowTab-like look; gets the same properties and signals

    signal activated(int index, int clicks)
    signal closeRequested(int index)
    signal menuRequested(int index, real x, real y) // x, y in the bar
    signal pinClicked(int index)
    signal newTabRequested()
    signal moveRequested(int from, int to)
    // a dragged tab let go outside the strip, at this point of the window's content (scene coordinates)
    signal dragReleased(int index, real sceneX, real sceneY)
    signal dragMoved(int index, real sceneX, real sceneY)
    signal filesDropped(int index, var urls, int action)
    signal renameCommitted(int index, string text)
    signal renameCancelled()

    readonly property int count: list.count
    // what the tabs take at a given unpinned width: the pinned ones at theirs, the others at w, the gaps between
    readonly property int pinnedTabs: model && model.pinnedCount !== undefined ? Math.min(model.pinnedCount, list.count) : 0
    function tabsWidth(w) {
        const n = list.count;
        return pinnedTabs * probe.pinnedWidth + (n - pinnedTabs) * w + Math.max(0, n - 1) * tabSpacing;
    }
    // the room the strip has for tabs with no scroll buttons: the strip less its padding and "+"
    readonly property real fullRoom: Math.max(0, width - 2 * sidePadding - 30 - 4 * Theme.space1)
    // the tabs do not fit even at their least width: they scroll. Worked out from the model, not from the list's
    // contentWidth, so the scroll buttons coming in (less room, narrower tabs) cannot make them fit again and back
    readonly property bool overflow: tabsWidth(probe.minWidth) > fullRoom + 1
    // the room the tabs have: less the scroll buttons once they don't fit
    readonly property real room: Math.max(0, fullRoom - (overflow ? 3 * 28 : 0))
    // each unpinned tab's width: the room the pinned ones leave, shared out, between the tab's least and most
    readonly property real tabWidth: {
        const n = Math.max(1, list.count - pinnedTabs);
        const free = room - pinnedTabs * probe.pinnedWidth - Math.max(0, list.count - 1) * tabSpacing;
        return Math.max(probe.minWidth, Math.min(probe.maxWidth, free / n));
    }
    // the tab under a point of the strip (list coordinates), for a live drag
    function indexAt(x) {
        const i = list.indexAt(x + list.contentX, list.height / 2);
        return i >= 0 ? i : (x < 0 ? 0 : list.count - 1);
    }

    implicitHeight: barHeight
    implicitWidth: 400

    WindowTab { id: probe; visible: false } // the look's sizes, read once

    Rectangle { anchors.fill: parent; color: bar.background }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: bar.sidePadding
        anchors.rightMargin: bar.sidePadding
        spacing: Theme.space1

        IconButton {
            visible: bar.overflow
            size: 24; iconSize: 14
            iconName: "chevron-left"
            tip: qsTr("向左滚动标签页")
            enabled: list.contentX > 0
            onClicked: list.contentX = Math.max(0, list.contentX - bar.tabWidth)
        }
        ListView {
            id: list
            Layout.fillHeight: true
            // as wide as its tabs, "+" right after them, up to the room there is; past that it scrolls
            Layout.preferredWidth: Math.min(bar.room, bar.tabsWidth(bar.tabWidth))
            orientation: ListView.Horizontal
            spacing: bar.tabSpacing
            clip: true
            interactive: bar.overflow
            boundsBehavior: Flickable.StopAtBounds
            model: bar.model
            currentIndex: -1
            // the tab shown is scrolled into view each time it changes (render.rs reveal)
            function reveal() {
                for (let i = 0; i < count; ++i) {
                    const it = itemAtIndex(i);
                    if (it && it.isCurrent) { positionViewAtIndex(i, ListView.Contain); return; }
                }
            }
            onCountChanged: Qt.callLater(reveal)
            moveDisplaced: Transition { NumberAnimation { properties: "x"; duration: Theme.durFast } }
            delegate: Item {
                id: slot
                required property int index
                required property string title
                required property string folder
                required property bool pinned
                required property bool current
                readonly property bool isCurrent: current
                width: pinned ? look.pinnedWidth : bar.tabWidth
                height: list.height
                onIsCurrentChanged: if (isCurrent) Qt.callLater(list.reveal)

                WindowTab {
                    id: look
                    anchors.fill: parent
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    title: slot.title
                    folder: slot.folder
                    pinned: slot.pinned
                    current: slot.current
                    inUse: bar.inUse
                    dragging: drag.active
                    editing: bar.renameIndex === slot.index
                    onRenameCommitted: text => bar.renameCommitted(slot.index, text)
                    onRenameCancelled: bar.renameCancelled()
                    onClicked: clicks => bar.activated(slot.index, clicks)
                    onCloseRequested: bar.closeRequested(slot.index)
                    onMiddleClicked: bar.closeRequested(slot.index)
                    onPinClicked: bar.pinClicked(slot.index)
                    onMenuRequested: (x, y) => {
                        const p = look.mapToItem(bar, x, y);
                        bar.menuRequested(slot.index, p.x, p.y);
                    }
                    Rectangle {
                        // asked for again in the background: fades out from the brand colour
                        id: flash
                        anchors.fill: parent
                        radius: look.radius
                        color: Theme.brandSoft
                        opacity: 0
                        SequentialAnimation on opacity {
                            id: flashAnim
                            running: false
                            NumberAnimation { to: 1; duration: 0 }
                            NumberAnimation { to: 0; duration: 600 }
                        }
                    }
                    Connections {
                        target: bar
                        function onFlashIndexChanged() { if (bar.flashIndex === slot.index) flashAnim.restart(); }
                    }
                }
                DragHandler {
                    id: drag
                    target: null
                    acceptedButtons: Qt.LeftButton
                    property int from: -1
                    onActiveChanged: {
                        if (active) {
                            from = slot.index;
                            return;
                        }
                        const p = centroid.scenePosition;
                        const local = list.mapFromItem(null, p.x, p.y);
                        if (local.y < -bar.barHeight / 2 || local.y > list.height + bar.barHeight / 2 || local.x < -40 || local.x > list.width + 40)
                            bar.dragReleased(from, p.x, p.y);
                        from = -1;
                    }
                    onCentroidChanged: {
                        if (!active || from < 0)
                            return;
                        const p = centroid.scenePosition;
                        const local = list.mapFromItem(null, p.x, p.y);
                        bar.dragMoved(from, p.x, p.y);
                        if (local.y < -bar.barHeight / 2 || local.y > list.height + bar.barHeight / 2)
                            return; // off the strip: not a reorder
                        const to = bar.indexAt(local.x);
                        if (to !== from && to >= 0) {
                            bar.moveRequested(from, to);
                            from = to;
                        }
                    }
                }
                DropArea {
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: drop => {
                        if (!drop.hasUrls) return;
                        bar.filesDropped(slot.index, drop.urls, drop.proposedAction === Qt.MoveAction ? Qt.MoveAction : Qt.CopyAction);
                        drop.accept();
                    }
                }
            }
            WheelHandler {
                enabled: bar.overflow
                onWheel: ev => list.contentX = Math.max(0, Math.min(list.contentWidth - list.width, list.contentX - (ev.angleDelta.y || ev.angleDelta.x) / 2))
            }
        }
        IconButton {
            visible: bar.overflow
            size: 24; iconSize: 14
            iconName: "chevron-right"
            tip: qsTr("向右滚动标签页")
            enabled: list.contentX + list.width < list.contentWidth - 1
            onClicked: list.contentX = Math.min(list.contentWidth - list.width, list.contentX + bar.tabWidth)
        }
        // "所有标签页" (title_bar.rs all_tabs_list / all_tabs_menu): every tab of this strip by its title, to pick one
        // without scrolling to it; only when they do not fit
        IconButton {
            id: allTabs
            objectName: "allTabs"
            visible: bar.overflow
            size: 24; iconSize: 14
            iconName: "chevron-down"
            tip: qsTr("所有标签页")
            onClicked: {
                const rows = [];
                for (let i = 0; i < list.count; ++i)
                    rows.push({ id: String(i), text: bar.model.titleAt ? bar.model.titleAt(i) : (bar.model.get(i).title || ""),
                                icon: "folder", checkable: true, checked: bar.model.current !== undefined ? i === bar.model.current : false });
                allMenu.model = rows;
                allMenu.popup(allTabs, 0, allTabs.height);
            }
        }
        Menu {
            id: allMenu
            onTriggered: id => bar.activated(Number(id), 1)
        }
        IconButton {
            size: 26; iconSize: 14
            iconName: "plus"
            tip: qsTr("在当前文件夹打开新标签页")
            onClicked: bar.newTabRequested()
        }
        Item { Layout.fillWidth: true } // the strip's empty end (Arke's drag area)
    }
}
