// The title of a group of favorites (Arke crates/app/src/workspace/sidebar/groups.rs:307 `group_title`): its name,
// and how many it holds while folded; a click folds the group to its title or opens it (remembered), its menu
// renames or deletes it, and favorites dropped on it go into it
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

B.AbstractButton {
    id: title
    property SidebarLook look: SidebarLook {}
    property bool folded: false
    property int count: 0
    property bool cursor: false
    property bool dropping: false
    signal menuRequested(real x, real y)

    Layout.fillWidth: true
    implicitHeight: look.rowHeight
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    Accessible.role: Accessible.Button
    Accessible.name: text

    background: Rectangle {
        radius: title.look.radius
        color: title.dropping ? title.look.dropWash : title.hovered ? title.look.hover : Qt.rgba(0, 0, 0, 0)
        border.width: 1
        border.color: title.dropping ? title.look.accent : title.look.line
        FocusRing { shown: title.cursor; radius: title.look.radius + 3 }
    }
    contentItem: RowLayout {
        spacing: title.look.gap
        Text {
            Layout.fillWidth: true
            text: title.text
            color: title.look.ink
            font.pixelSize: title.look.fontSize
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text {
            visible: title.folded
            text: title.count
            color: title.look.faint
            font.pixelSize: title.look.smallFontSize
        }
        Icon {
            name: "chevron-right"
            size: title.look.chevronSize
            color: title.look.faint
            rotation: title.folded ? 0 : 90
            Behavior on rotation { NumberAnimation { duration: Theme.durFast } }
        }
    }
    leftPadding: look.padding
    rightPadding: look.padding
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (ev, button) => title.menuRequested(ev.position.x, ev.position.y)
    }
}
