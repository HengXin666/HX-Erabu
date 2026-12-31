// A sidebar section's heading as Arke draws it (crates/app/src/workspace/sidebar/sections.rs:47 `section_header`,
// :180 `section_label`, :149 `heading_chevron`): a muted icon and the title in the items' size, semibold and full
// ink; a click folds the section to its heading or opens it again. The chevron follows the title, shows on hover,
// and always while the section is folded so it doesn't seem to be gone
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

B.AbstractButton {
    id: head
    property string iconName: ""
    property bool collapsed: false
    default property alias buttons: extra.data

    Layout.fillWidth: true
    Layout.topMargin: Theme.space2
    implicitHeight: 30
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.Button
    Accessible.name: text

    background: Rectangle {
        radius: Theme.radiusSm
        color: head.pressed ? Theme.pressed : "transparent"
        FocusRing { shown: head.visualFocus; radius: Theme.radiusSm + 3 }
    }
    contentItem: RowLayout {
        spacing: 8
        Icon { name: head.iconName; size: 16; color: Theme.mutedForeground }
        Text {
            text: head.text
            color: Theme.foreground
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            Layout.maximumWidth: head.width - 60
        }
        Icon {
            name: "chevron-right"
            size: 14
            color: Theme.textFaint
            opacity: head.collapsed || head.hovered ? 1 : 0
            rotation: head.collapsed ? 0 : 90
            Behavior on rotation { NumberAnimation { duration: Theme.durFast } }
        }
        Item { Layout.fillWidth: true }
        Row { id: extra; spacing: 4 }
    }
    leftPadding: 8
    rightPadding: 8
}
