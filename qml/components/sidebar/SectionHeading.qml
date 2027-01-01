// A sidebar section's heading as Arke draws it (crates/app/src/workspace/sidebar/sections.rs:47 `section_header`,
// :180 `section_label`, :149 `heading_chevron`): a muted icon and the title in the items' size, semibold and full
// ink; a click folds the section to its heading or opens it again (remembered). The chevron follows the title, shows
// on hover, and always while the section is folded so it doesn't seem to be gone. Network's heading has "+" for
// "添加网络位置…" (tree.rs:1580 `map_drive_button`), which stays while the section is folded
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

B.AbstractButton {
    id: head
    property SidebarLook look: SidebarLook {}
    property string iconName: ""
    property bool collapsed: false
    property bool addButton: false
    property bool cursor: false
    property bool dropping: false
    signal addClicked()
    signal menuRequested(real x, real y)

    Layout.fillWidth: true
    implicitHeight: look.rowHeight
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    Accessible.role: Accessible.Button
    Accessible.name: text

    background: Rectangle {
        radius: head.look.radius
        color: head.dropping ? head.look.dropWash : head.pressed ? head.look.pressed : "transparent"
        border.width: head.dropping ? 1 : 0
        border.color: head.look.accent
        FocusRing { shown: head.cursor; radius: head.look.radius + 3 }
    }
    contentItem: RowLayout {
        spacing: head.look.gap
        Icon { name: head.iconName; size: head.look.iconSize; color: head.look.muted }
        Text {
            text: head.text
            color: head.look.ink
            font.pixelSize: head.look.fontSize
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            Layout.maximumWidth: head.width - 80
        }
        Icon {
            name: "chevron-right"
            size: head.look.chevronSize
            color: head.look.faint
            opacity: head.collapsed || head.hovered ? 1 : 0
            rotation: head.collapsed ? 0 : 90
            Behavior on rotation { NumberAnimation { duration: Theme.durFast } }
        }
        Item { Layout.fillWidth: true }
        IconButton {
            objectName: "network-add"
            visible: head.addButton
            iconName: "plus"
            size: 24
            iconSize: 14
            tip: qsTr("添加网络位置…")
            onClicked: head.addClicked()
        }
    }
    leftPadding: look.padding
    rightPadding: look.padding
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (ev, button) => head.menuRequested(ev.position.x, ev.position.y)
    }
}
