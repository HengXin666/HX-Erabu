// The sidebar's bottom row (Arke crates/app/src/workspace/sidebar/foot.rs): it stays while the places above it
// scroll. Of Arke's buttons HX-Erabu has the Recycle Bin here (Settings are the toolbar's, the workspaces and the Shelf
// are not HX-Erabu's): a click opens it, its menu empties or restores it or moves it up among the sections, and files
// dropped on it go to the trash (Shift: deleted for good, after asking)
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: foot
    property SidebarLook look: SidebarLook {}
    property bool recycle: true
    property bool dropping: false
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
