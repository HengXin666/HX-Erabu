// GroupHeading: a group's heading in a grouped list (Arke crates/app/src/explorer/groups.rs:1084-1160 group_header):
// the chevron that folds the group, its name in the items' size and the strong weight, how many it holds, and a line
// to the end; sat low in the row. A click selects the group, a double click or the chevron folds it, a right click
// asks for the groups' menu (fold or unfold them all).
import QtQuick
import HxUi
import HxErabu

Rectangle {
    id: root
    property string text: ""
    property int count: 0
    property bool folded: false
    signal toggled()
    signal picked()
    signal menuRequested(real x, real y)

    radius: ListStyle.rowRadius
    color: hover.hovered ? ListStyle.wash : "transparent"

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                root.menuRequested(mouse.x, mouse.y);
            else
                root.picked();
        }
        onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) root.toggled(); }
    }
    Row {
        id: row
        x: ListStyle.rowPadLeft
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        spacing: 8
        Item {
            width: ListStyle.icon
            height: ListStyle.icon
            Icon {
                anchors.centerIn: parent
                name: "chevron-right"
                size: ListStyle.iconSmall
                color: ListStyle.textMuted
                rotation: root.folded ? 0 : 90
            }
            MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: root.toggled() }
        }
        Text {
            text: root.text
            color: ListStyle.text
            font.pixelSize: ListStyle.nameFont
            font.weight: Font.DemiBold
        }
        Text {
            anchors.baseline: parent.children[1].baseline
            text: Number(root.count).toLocaleString(Qt.locale("en_US"), "f", 0)
            color: ListStyle.textSubtle
            font.pixelSize: ListStyle.cellFont
        }
    }
    Rectangle {
        x: row.x + row.width + 8
        width: Math.max(0, root.width - x - ListStyle.rowPadRight)
        height: 1
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6 + 6
        color: ListStyle.line
    }
}
