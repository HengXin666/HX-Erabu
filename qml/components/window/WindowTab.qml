// One tab on a strip on top, as Arke draws it (crates/app/src/workspace/sidebar/tabs.rs render_tab, tab_presses,
// tab_close_button, tab_pin_button; workspace/tabstrip.rs widths): the folder's icon and name, the full path on hover;
// the close button over the end of the tab, shown on the tab the strip shows and the one under the pointer; a pinned
// tab has a pin instead, which unpins. A click brings it forward, a middle click closes it (not a pinned one), a right
// click asks for its menu. UI only: it says what happened through signals; WindowTabBar / WindowFrame act on it.
// Load it alone: tst_windowui, or `qml -I <HxUi> WindowTab.qml` with title set.
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: tab

    // --- what it shows ---
    property string title: ""
    property string folder: ""
    property string iconName: "folder"
    property bool pinned: false
    property bool current: false   // the tab its strip shows
    property bool inUse: false     // its strip is the side in use (the current tab is drawn as the one in use)
    property bool dragging: false
    property bool editing: false   // its name typed in place (a pinned tab, tab_rename.rs)

    // --- how it looks (tabstrip.rs TAB_MIN_W 160, PINNED_TAB_W 132; theme h_row) ---
    property int tabHeight: 30
    property int minWidth: 160
    property int maxWidth: 220
    property int pinnedWidth: 132
    property int radius: Theme.radiusMd
    property int padding: Theme.space2
    property color currentFill: inUse ? Theme.card : Theme.hover
    property color hoverFill: Theme.hover
    property color ink: current ? Theme.foreground : Theme.mutedForeground
    property color currentMark: Theme.brand

    signal clicked(int clicks)
    signal closeRequested()
    signal middleClicked()
    signal menuRequested(real x, real y)
    signal pinClicked()
    // the name typed in place: Enter or a click elsewhere keeps it, Esc gives up (tab_rename.rs RenameEnd)
    signal renameCommitted(string text)
    signal renameCancelled()

    readonly property bool hovered: hover.hovered
    readonly property bool closeShown: !pinned && (current || hovered)

    implicitHeight: tabHeight
    implicitWidth: pinned ? pinnedWidth : maxWidth

    Accessible.role: Accessible.PageTab
    Accessible.name: title
    Accessible.description: folder
    Accessible.selected: current

    Rectangle {
        id: fill
        anchors.fill: parent
        radius: tab.radius
        color: tab.current ? tab.currentFill : tab.hovered ? tab.hoverFill : "transparent"
        opacity: tab.dragging ? 0.6 : 1
        border.width: tab.current && tab.inUse ? 1 : 0
        border.color: Theme.border
        Behavior on color { ColorAnimation { duration: Theme.durFast } }
    }
    // the side in use's tab: a short brand line at the bottom, so which side the keys go to reads at a glance
    Rectangle {
        visible: tab.current && tab.inUse
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 2 * tab.padding, 40)
        height: 2
        radius: 1
        color: tab.currentMark
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: tab.padding
        anchors.rightMargin: tab.padding / 2
        spacing: Theme.space2
        Icon { name: tab.iconName; size: 14; color: tab.ink; Layout.alignment: Qt.AlignVCenter }
        TextField {
            id: nameField
            visible: tab.editing
            Layout.fillWidth: true
            size: "sm"
            property bool done: false
            onVisibleChanged: if (visible) { done = false; text = tab.title; selectAll(); forceActiveFocus(); }
            Keys.onReturnPressed: { done = true; tab.renameCommitted(text); }
            Keys.onEnterPressed: { done = true; tab.renameCommitted(text); }
            Keys.onEscapePressed: { done = true; tab.renameCancelled(); }
            onActiveFocusChanged: if (!activeFocus && visible && !done) { done = true; tab.renameCommitted(text); }
        }
        Text {
            visible: !tab.editing
            Layout.fillWidth: true
            text: tab.title
            elide: Text.ElideRight
            color: tab.ink
            font.pixelSize: Theme.fontSmall
            font.weight: tab.current ? Font.Medium : Font.Normal
            verticalAlignment: Text.AlignVCenter
        }
        IconButton {
            id: endButton
            visible: tab.pinned || tab.closeShown
            size: 20
            iconSize: 12
            iconName: tab.pinned ? "pin" : "x"
            tip: tab.pinned ? qsTr("取消固定标签页") : qsTr("关闭标签页")
            onClicked: tab.pinned ? tab.pinClicked() : tab.closeRequested()
        }
        // its room stays when the button is hidden, so the title does not move (tabstrip.rs close_room)
        Item { visible: !tab.pinned && !tab.closeShown; implicitWidth: 20; implicitHeight: 20 }
    }

    HoverHandler { id: hover }
    Tooltip { text: tab.folder; shown: hover.hovered && !tab.dragging }
    TapHandler {
        acceptedButtons: Qt.LeftButton
        // a click on the close / pin button is that button's alone (Arke stops it there: sidebar/tabs.rs:516)
        onTapped: (ev, button) => {
            const p = endButton.mapFromItem(tab, ev.position.x, ev.position.y);
            if (!(endButton.visible && endButton.contains(p)))
                tab.clicked(tapCount);
        }
    }
    TapHandler {
        acceptedButtons: Qt.MiddleButton
        // pinned tabs don't close by accident; unpin first
        onPressedChanged: if (pressed && !tab.pinned) tab.middleClicked()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onPressedChanged: if (pressed) tab.menuRequested(point.position.x, point.position.y)
    }
}
