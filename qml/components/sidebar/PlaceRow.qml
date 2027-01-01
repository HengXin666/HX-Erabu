// One row of the sidebar's places as Arke draws it (crates/app/src/workspace/sidebar/tree.rs:619 `render_tree`,
// :1143 `tree_chevron`, :2070 `tree_label`): indented by its depth, a chevron that opens its folders (its room kept
// when it has none, so the names line up), the place's icon, its name; a drive adds its free space on the right and a
// hairline usage bar under its name, in the accent colour and the danger colour past 90 % used. The current folder's
// row is marked; a row the keyboard is on has the focus ring; a drag over it that drops into it washes it
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

B.AbstractButton {
    id: row
    property SidebarLook look: SidebarLook {}
    property int depth: 0
    property string iconName: "folder"
    property string imageSource: ""   // a picture in place of the glyph: a folder's theme icon, a favorite's own
    property bool chevron: true       // keep the chevron's room (Home's row has none)
    property bool expandable: false
    property bool expanded: false
    property string freeText: ""
    property real used: -1
    property bool marked: false
    property bool cursor: false       // the keyboard's row
    property bool busy: false
    property bool dimmed: false       // not mounted, or a favorite whose folder is gone
    property bool dropping: false
    property string tip: ""
    signal chevronClicked()
    signal middleClicked()
    signal menuRequested(real x, real y)

    Layout.fillWidth: true
    implicitHeight: used >= 0 ? look.driveRowHeight : look.rowHeight
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    Accessible.role: Accessible.ListItem
    Accessible.name: text

    background: Rectangle {
        radius: row.look.radius
        color: row.dropping ? row.look.dropWash : row.marked ? row.look.marked : row.pressed ? row.look.pressed
               : row.hovered ? row.look.hover : "transparent"
        border.width: row.dropping ? 1 : 0
        border.color: row.look.accent
        FocusRing { shown: row.cursor; radius: row.look.radius + 3 }
    }
    leftPadding: row.look.padding + row.depth * row.look.indent
    rightPadding: free.visible ? free.implicitWidth + row.look.padding * 2 : row.look.padding
    contentItem: Item {
        RowLayout {
            id: line
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: row.used >= 0 ? -2 : 0
            spacing: row.look.gap
            Item {
                visible: row.chevron
                implicitWidth: row.look.chevronSize
                implicitHeight: row.look.chevronSize
                Icon {
                    anchors.centerIn: parent
                    visible: row.expandable
                    name: "chevron-right"
                    size: row.look.chevronSize
                    color: row.look.faint
                    rotation: row.expanded ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Theme.durFast } }
                }
                TapHandler { enabled: row.expandable; onTapped: row.chevronClicked() }
            }
            Item {
                implicitWidth: row.look.iconSize
                implicitHeight: row.look.iconSize
                Icon {
                    anchors.centerIn: parent
                    visible: row.imageSource === "" || picture.status !== Image.Ready
                    name: row.iconName
                    size: row.look.iconSize
                    color: row.marked || row.hovered ? row.look.ink : row.look.muted
                }
                Image {
                    id: picture
                    anchors.fill: parent
                    visible: row.imageSource !== "" && status === Image.Ready
                    source: row.imageSource
                    sourceSize: Qt.size(row.look.iconSize * 2, row.look.iconSize * 2)
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                }
            }
            Text {
                id: label
                Layout.fillWidth: true
                text: row.text
                color: row.marked || row.hovered ? row.look.ink : Theme.sidebarForeground
                opacity: row.dimmed ? 0.55 : 1
                font.pixelSize: row.look.fontSize
                elide: Text.ElideRight
            }
            Spinner { visible: row.busy; running: visible; size: 14 }
        }
        Rectangle {
            visible: row.used >= 0
            anchors.left: line.left
            anchors.leftMargin: (row.chevron ? row.look.chevronSize + row.look.gap : 0) + row.look.iconSize + row.look.gap
            anchors.right: parent.right
            anchors.top: line.bottom
            anchors.topMargin: 3
            height: row.look.usageBarHeight
            radius: 1
            color: row.look.line
            Rectangle {
                width: parent.width * Math.max(0, Math.min(1, row.used))
                height: parent.height
                radius: 1
                color: row.used > row.look.usageDanger ? row.look.danger : row.look.accent
            }
        }
    }
    Text {
        id: free
        visible: row.freeText !== ""
        anchors.right: parent.right
        anchors.rightMargin: row.look.padding
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: row.used >= 0 ? -2 : 0
        text: row.freeText
        color: row.look.faint
        font.pixelSize: row.look.smallFontSize
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (ev, button) => row.menuRequested(ev.position.x, ev.position.y)
    }
    TapHandler {
        acceptedButtons: Qt.MiddleButton
        onTapped: row.middleClicked()
    }
    Tooltip { text: row.tip !== "" ? row.tip : row.text; shown: row.hovered && (label.truncated || row.tip !== "") }
}
