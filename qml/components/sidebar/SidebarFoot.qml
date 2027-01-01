// The sidebar's bottom row (Arke crates/app/src/workspace/sidebar/foot.rs:5-13, render_foot_row :266-308): it stays
// while the places above it scroll. Settings first (raised while Settings are open, foot_button :142-170), then the
// saved workspaces (the `workspaces` slot: whoever has them puts their icons and "+" here), then the Recycle Bin: a
// click opens it, its menu empties or restores it or moves it up among the sections, and files dropped on it go to the
// trash (Shift: deleted for good, after asking). The Shelf is not HX-Erabu's
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: foot
    property SidebarLook look: SidebarLook {}
    property bool recycle: true
    property bool dropping: false
    property bool settingsOpen: false
    // the saved workspaces' icons and their "+" (foot.rs:5-6)
    default property alias workspaces: slot.data
    signal settingsClicked()
    signal recycleClicked()
    signal recycleMenu(var item, real x, real y)
    signal dragOver(var drag)
    signal dropped(var drop)
    signal dragLeft()

    implicitHeight: look.footHeight
    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: foot.look.line; opacity: 0.6 }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: foot.look.padding
        anchors.rightMargin: foot.look.padding
        IconButton {
            objectName: "foot-settings"
            iconName: "sliders-horizontal" // Arke Icon::Settings is its sliders (crates/ui/assets/icons/settings.svg)
            size: 28
            tip: qsTr("设置")
            active: foot.settingsOpen
            onClicked: foot.settingsClicked()
        }
        Row {
            id: slot
            spacing: 4
            Layout.alignment: Qt.AlignVCenter
        }
        Item { Layout.fillWidth: true }
        IconButton {
            id: bin
            objectName: "foot-recycle"
            visible: foot.recycle
            iconName: "trash-2"
            size: 28
            tip: qsTr("回收站")
            active: foot.dropping
            onClicked: foot.recycleClicked()
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: (ev, button) => foot.recycleMenu(bin, ev.position.x, ev.position.y)
            }
            DropArea {
                anchors.fill: parent
                keys: ["text/uri-list"]
                onEntered: drag => foot.dragOver(drag)
                onExited: foot.dragLeft()
                onDropped: drop => foot.dropped(drop)
            }
        }
    }
}
