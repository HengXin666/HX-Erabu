// StatusBar: the status row under a list (Arke crates/app/src/explorer/status_chip.rs:113-250 render_status_row):
// s_24 tall, starting where the Name column starts, the item count (a click shows or hides the folder's size,
// status_total.rs) and the selection's count, size and dates, in the subtle 12 px text. Always drawn while a list is
// shown so the list does not change height as a folder loads. Texts come from a ListStatus (C++):
//   StatusBar { status: ListStatus { model: Picker.files; rows: view.item ? view.item.selection : [] } }
import QtQuick
import HxUi
import HxErabu

Item {
    id: bar
    property var status: null  // ListStatus
    implicitHeight: ListStyle.statusHeight
    implicitWidth: row.implicitWidth

    Row {
        id: row
        anchors.left: parent.left
        anchors.leftMargin: ListStyle.listInset + ListStyle.rowPadLeft
        anchors.right: parent.right
        anchors.rightMargin: ListStyle.statusGap
        anchors.verticalCenter: parent.verticalCenter
        spacing: ListStyle.statusGap
        clip: true

        Text {
            id: info
            objectName: "statusInfo"
            visible: text !== ""
            text: bar.status ? bar.status.info : ""
            font.pixelSize: ListStyle.cellFont
            color: hover.hovered && bar.status && bar.status.totalAvailable ? ListStyle.text : ListStyle.textSubtle
            elide: Text.ElideRight
            HoverHandler { id: hover; cursorShape: bar.status && bar.status.totalAvailable ? Qt.PointingHandCursor : Qt.ArrowCursor }
            TapHandler { enabled: !!bar.status && bar.status.totalAvailable; onTapped: bar.status.toggleTotal() }
            Tooltip {
                shown: hover.hovered && !!bar.status && bar.status.totalAvailable
                text: bar.status && bar.status.totalShown ? qsTr("隐藏文件夹大小") : qsTr("显示文件夹大小")
            }
        }
        Text {
            objectName: "statusSelection"
            visible: text !== ""
            width: Math.min(implicitWidth, row.width - (info.visible ? info.width + row.spacing : 0))
            text: bar.status ? bar.status.selection : ""
            font.pixelSize: ListStyle.cellFont
            color: ListStyle.textSubtle
            elide: Text.ElideRight
        }
    }
}
