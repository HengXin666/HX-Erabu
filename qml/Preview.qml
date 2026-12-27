// Right column: a large thumbnail of the current entry and its details
import QtQuick
import QtQuick.Layouts
import HxUi

Rectangle {
    id: pane
    property var entry: null
    readonly property bool isImage: !!entry && String(entry.mime).startsWith("image/")

    color: Theme.background

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space3
        spacing: Theme.space3
        visible: !!pane.entry

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: width * 0.8
            radius: Theme.radiusMd
            color: Theme.muted
            clip: true
            Image {
                id: big
                anchors.fill: parent
                anchors.margins: pane.isImage ? 0 : parent.width * 0.3
                source: !pane.entry ? "" : pane.isImage ? pane.entry.url : pane.entry.source
                sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }
        }
        Text {
            Layout.fillWidth: true
            text: pane.entry ? pane.entry.name : ""
            wrapMode: Text.WrapAnywhere
            maximumLineCount: 3
            elide: Text.ElideRight
            color: Theme.foreground
            font.pixelSize: Theme.fontBody
            font.weight: Font.Medium
        }
        KeyValueRow { Layout.fillWidth: true; key: qsTr("类型"); value: pane.entry ? pane.entry.mime : "" }
        KeyValueRow { Layout.fillWidth: true; visible: !!pane.entry && !pane.entry.isDir; key: qsTr("大小"); value: pane.entry ? pane.entry.sizeText : "" }
        KeyValueRow { Layout.fillWidth: true; key: qsTr("修改时间"); value: pane.entry ? pane.entry.modifiedText : "" }
        KeyValueRow { Layout.fillWidth: true; key: qsTr("位置"); value: pane.entry ? pane.entry.path : ""; mono: true }
        Item { Layout.fillHeight: true }
    }
    EmptyState {
        anchors.centerIn: parent
        visible: !pane.entry
        iconName: "panel-right"
        title: qsTr("选中文件查看预览")
    }
}
