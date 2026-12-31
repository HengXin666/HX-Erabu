// A drive's sidebar row as Arke draws it (crates/app/src/workspace/sidebar/tree.rs:1319 and :2095): the free space
// on the right in the small subtle type, and a hairline usage bar under the label, in the accent color past
// nothing and the danger color once more than 90 % is used (crates/ui/src/theme.rs:2000 USAGE_DANGER)
import QtQuick
import HxUi

SidebarItem {
    id: row
    property string freeText: ""
    property real used: -1

    implicitHeight: used >= 0 ? 36 : 30
    rightPadding: free.visible ? free.width + 18 : 10
    Text {
        id: free
        visible: row.freeText !== ""
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: row.used >= 0 ? -2 : 0
        text: row.freeText
        color: Theme.textFaint
        font.pixelSize: Theme.fontSmall
    }
    Rectangle {
        visible: row.used >= 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 37
        anchors.rightMargin: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        height: 2
        radius: 1
        color: Theme.border
        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, row.used))
            height: parent.height
            radius: 1
            color: row.used > 0.9 ? Theme.destructive : Theme.brand
        }
    }
}
