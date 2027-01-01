// The window's content as one side or two beside each other, as Arke lays it out (crates/app/src/workspace/panes.rs
// render_pane_area, render.rs tab_strip_under_bar): over each side its own header (the tab strip), meeting where the
// panes do; between the sides a divider that is dragged to share the width (each side keeps sideMinimum, sides.rs
// side_min 280) and double-clicked back to half and half (panes.rs on_double_click). A press anywhere in a side makes
// it the side in use (sideActivated). While a tab is dragged over the content, the half it would open in is lit
// (panes.rs render_split_drop_zone, "松开即可并排打开“%1”").
// UI only: the owner puts each side's content into slot(0) / slot(1) (parent: it) and answers the signals.
import QtQuick
import HxUi

Item {
    id: root

    // --- state, from the owner ---
    property bool split: false
    property real ratio: 0.5       // the left side's share of the width
    property int activeSide: 0
    property Component header: null // made once per side, with `side` (0 / 1) set on it
    property Component subHeader: null // under the header, the same way (each side's own pane row)
    property string dropZoneText: "" // non-empty: a tab is over the content and would open on dropZoneSide
    property int dropZoneSide: 1

    // --- how it looks ---
    // each side a paper on the window's frame (Arke explorer/view.rs:341-358 "the paper": r_paper, paper(), a
    // paper_gap below it and to its right, workspace/panes.rs:466-470 the divider in the gap between two papers); the
    // side in use of two faintly tinted (view.rs:355-357 active_tint). Transparent and no gap: the side fills its place
    property color paperColor: "transparent"
    property int paperGap: 0
    property int paperRadius: 0
    property color activeTint: "transparent"
    property int sideMinimum: 280
    property int handleSize: 8
    property color divider: Theme.border
    property color dividerHot: Theme.brand
    property color dividerHover: divider // pointed at (Arke panes.rs:478-482: a line_strong pill in the gap)
    property color inactiveShade: "transparent" // a tint over the side not in use; transparent by default as Arke
    property color dropFill: Theme.brandSoft
    property color dropLine: Theme.brand
    property real slideIn: 12      // a new right side slides in from the right as it fades in (motion.rs SLIDE_LG)

    signal ratioEdited(real ratio)
    signal ratioReset()
    signal sideActivated(int side)

    readonly property Item leftSlot: leftSide.slot
    readonly property Item rightSlot: rightSide.slot
    function slot(side) { return side === 1 ? rightSide.slot : leftSide.slot; }
    // each side's header and sub-header as made (null until loaded)
    readonly property Item leftSub: leftSide.subItem
    readonly property Item rightSub: rightSide.subItem
    function subOf(side) { return side === 1 ? rightSide.subItem : leftSide.subItem; }
    // the side (0 / 1) under a point of the window, -1 outside the content
    function sideAt(sceneX, sceneY) {
        const p = root.mapFromItem(null, sceneX, sceneY);
        if (p.x < 0 || p.y < 0 || p.x > width || p.y > height)
            return -1;
        return split && p.x > leftWidth ? 1 : (split && !twoDrawn ? activeSide : 0);
    }

    // both sides drawn: a window too narrow for two folders shows the one in use, the other comes back with the room
    // (sides.rs drawn / too_narrow)
    readonly property bool twoDrawn: split && width >= 2 * sideMinimum
    // the left side's width: the ratio, with room for both sides in a window that got narrower
    readonly property real leftWidth: {
        if (!split)
            return width;
        if (!twoDrawn)
            return activeSide === 0 ? width : 0;
        const least = Math.min(sideMinimum, width / 2);
        return Math.round(Math.max(least, Math.min(width - least - 1, width * ratio)));
    }

    component Side: Item {
        id: side
        property int index: 0
        readonly property Item slot: slotItem
        readonly property Item subItem: sub.item
        clip: true
        // as tall as what they hold, nothing once unloaded (a Loader keeps its last implicit height)
        Loader {
            id: head
            width: parent.width
            height: item ? item.implicitHeight : 0
            sourceComponent: root.header
            onLoaded: item.side = side.index
        }
        Rectangle {
            id: paper
            objectName: "paper"
            anchors.top: head.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: root.paperGap
            anchors.bottomMargin: root.paperGap
            radius: root.paperRadius
            color: root.paperColor
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: root.activeTint
                visible: root.twoDrawn && root.activeSide === side.index
            }
        }
        Loader {
            id: sub
            anchors.top: paper.top
            anchors.left: paper.left
            anchors.right: paper.right
            height: item ? item.implicitHeight : 0
            sourceComponent: root.subHeader
            onLoaded: item.side = side.index
        }
        Item {
            id: slotItem
            anchors.top: sub.bottom
            anchors.left: paper.left
            anchors.right: paper.right
            anchors.bottom: paper.bottom
        }
        Rectangle { anchors.fill: parent; color: root.inactiveShade; visible: root.split && root.activeSide !== side.index }
        // a press anywhere in the side: it comes in use. The handler sits on an item over the content, so it sees the
        // press before a view under it takes it; it only watches (passive), the press still reaches what is under it.
        Item {
            anchors.fill: parent
            z: 10
            PointHandler {
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onActiveChanged: if (active && root.activeSide !== side.index) root.sideActivated(side.index)
            }
        }
    }

    Side {
        id: leftSide
        index: 0
        visible: !root.split || root.twoDrawn || root.activeSide === 0
        x: 0
        width: root.leftWidth
        height: root.height
    }
    // just split: the right side slides in (panes.rs render_split_right, sides.rs slide_in)
    onSplitChanged: if (split) slide.restart()
    ParallelAnimation {
        id: slide
        NumberAnimation { target: rightShift; property: "x"; from: root.slideIn; to: 0; duration: Theme.durBase > 0 ? 180 : 0; easing.type: Easing.OutCubic }
        NumberAnimation { target: rightSide; property: "opacity"; from: 0; to: 1; duration: Theme.durBase > 0 ? 180 : 0; easing.type: Easing.OutCubic }
    }
    Side {
        id: rightSide
        index: 1
        transform: Translate { id: rightShift }
        visible: root.split && (root.twoDrawn || root.activeSide === 1)
        x: root.twoDrawn ? root.leftWidth + 1 : 0
        width: root.twoDrawn ? Math.max(0, root.width - root.leftWidth - 1) : root.width
        height: root.height
    }

    // the divider: a 1 px line in a wider hit area
    Item {
        id: handle
        visible: root.twoDrawn
        readonly property bool hot: hover.hovered || drag.active
        x: root.leftWidth + 0.5 - width / 2
        width: root.handleSize
        height: root.height
        z: 2
        Accessible.role: Accessible.Separator
        Accessible.name: qsTr("分隔条")
        Rectangle {
            anchors.centerIn: parent
            width: handle.hot ? 3 : 1
            height: parent.height
            radius: handle.hot ? 1.5 : 0
            color: drag.active ? root.dividerHot : handle.hot ? root.dividerHover : root.divider
        }
        HoverHandler { id: hover; cursorShape: Qt.SplitHCursor }
        DragHandler {
            id: drag
            target: null
            xAxis.enabled: true
            yAxis.enabled: false
            cursorShape: Qt.SplitHCursor
            property real start: 0
            onActiveChanged: if (active) start = root.leftWidth
            onActiveTranslationChanged: {
                if (!active || root.width <= 0)
                    return;
                const least = Math.min(root.sideMinimum, root.width / 2);
                const px = Math.max(least, Math.min(root.width - least, start + activeTranslation.x));
                root.ratioEdited(px / root.width);
            }
        }
        TapHandler { onDoubleTapped: root.ratioReset() }
    }

    // where a dragged tab would open
    Rectangle {
        visible: root.dropZoneText !== ""
        z: 3
        x: root.split ? (root.dropZoneSide === 1 ? rightSide.x : 0) + Theme.space2 : root.width / 2 + Theme.space2
        y: Theme.space2
        width: (root.split ? (root.dropZoneSide === 1 ? rightSide.width : root.leftWidth) : root.width / 2) - 2 * Theme.space2
        height: root.height - 2 * Theme.space2
        radius: Theme.radiusLg
        color: root.dropFill
        border.width: 2
        border.color: root.dropLine
        Text {
            anchors.centerIn: parent
            width: parent.width - 2 * Theme.space4
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.dropZoneText
            color: Theme.foreground
            font.pixelSize: Theme.fontBody
            font.weight: Font.Medium
        }
    }
}
