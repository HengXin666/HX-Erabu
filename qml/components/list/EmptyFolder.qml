// EmptyFolder: what an empty folder's list shows in its middle (Arke view/list.rs:1240-1270, facts.rs:20-35
// empty_hint): the folder icon, "此文件夹为空", and under it how to fill it, "将文件拖到这里，或按 %{shortcut} 新建文件夹"
// (the hint only where files can be made). The host decides when it shows and which title (an error, a filter with no
// match) it carries; looks are ListStyle's.
//   EmptyFolder { anchors.centerIn: parent; visible: files.count === 0 && !files.loading; shortcut: "Ctrl+Shift+N" }
import QtQuick
import HxUi
import HxErabu

Column {
    id: empty
    property string iconName: "folder-open"
    property string title: qsTr("此文件夹为空")
    // the new-folder key for the hint; "" leaves the drop half only (list.empty_drop)
    property string shortcut: "Ctrl+Shift+N"
    property bool fillable: true
    // a line of its own under the title (hidden items, a filter); replaces the hint when set
    property string text: ""
    readonly property string hint: text !== "" ? text
        : !fillable ? ""
        : shortcut !== "" ? qsTr("将文件拖到这里，或按 %1 新建文件夹").arg(shortcut) : qsTr("将文件拖到这里")
    spacing: ListStyle.emptyGap

    Icon {
        anchors.horizontalCenter: parent.horizontalCenter
        name: empty.iconName
        size: ListStyle.emptyIcon
        color: ListStyle.textSubtle
    }
    Text {
        objectName: "emptyTitle"
        anchors.horizontalCenter: parent.horizontalCenter
        text: empty.title
        font.pixelSize: ListStyle.emptyTitleFont
        color: ListStyle.text
    }
    Text {
        objectName: "emptyHint"
        anchors.horizontalCenter: parent.horizontalCenter
        visible: text !== ""
        text: empty.hint
        font.pixelSize: ListStyle.emptyHintFont
        color: ListStyle.textSubtle
    }
}
