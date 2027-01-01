// Files dragged over an archive that can't be changed (anything but a zip of one part, Arke archive.rs Unchangeable):
// nothing goes in, whatever is dragged, and the card says so (Arke explorer/drop_policy.rs:32-33, DestKind::FixedArchive
// 449, Label::FixedArchive 692 "dnd.archive_fixed", into_folder 875-879). The drop is refused, so nothing is taken
// there to fail afterwards. Enabled by its pane while the folder shown is in such an archive.
//   FixedArchiveDrop { anchors.fill: parent; enabled: Picker.archive.active && !Picker.archive.changeable }
import QtQuick
import HxUi

DropArea {
    id: root
    // look (the card as a toast-like chip at the bottom of the pane)
    property color cardColor: Theme.popover
    property color cardBorder: Theme.border
    property color textColor: Theme.mutedForeground
    property int margin: 16
    property string text: qsTr("无法更改此压缩文件")
    readonly property bool hovering: containsDrag

    keys: ["text/uri-list"]
    onEntered: drag => drag.accepted = true // to show the card; the drop itself is refused
    onDropped: drop => drop.accepted = false

    Rectangle {
        visible: root.hovering
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.margin
        width: label.implicitWidth + 2 * root.margin
        height: label.implicitHeight + root.margin
        radius: height / 2
        color: root.cardColor
        border.color: root.cardBorder
        Text {
            id: label
            objectName: "fixedArchiveText"
            anchors.centerIn: parent
            text: root.text
            color: root.textColor
        }
    }
}
