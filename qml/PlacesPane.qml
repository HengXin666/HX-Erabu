// Left column: KDE places, mounted devices, and the folder tree of the current place
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: pane
    readonly property string treeRoot: Picker.folder.startsWith(Picker.homePath) ? Picker.homePath : "/"
    function revealFolder() { revealTimer.restart(); }

    color: Theme.dark ? Theme.background : Theme.muted

    Timer {
        id: revealTimer
        interval: 60
        onTriggered: if (Picker.tree && !Picker.folder.startsWith("recent:")) tree.reveal(Picker.treeIndex(Picker.folder))
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space2
        spacing: 2

        SidebarSection { text: qsTr("位置") }
        Repeater {
            model: Picker.places
            delegate: SidebarItem {
                required property var modelData
                implicitHeight: 30
                text: modelData.label
                iconName: modelData.icon
                selected: Picker.folder === modelData.path
                onClicked: Picker.navigate(modelData.path)
            }
        }
        SidebarSection { text: qsTr("设备"); visible: Picker.devices.length > 0 }
        Repeater {
            model: Picker.devices
            delegate: SidebarItem {
                required property var modelData
                implicitHeight: 30
                text: modelData.label
                iconName: modelData.icon
                selected: Picker.folder === modelData.path
                onClicked: Picker.navigate(modelData.path)
            }
        }
        SidebarSection { text: qsTr("文件夹") }
        TreeList {
            id: tree
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: Picker.tree
            rootIndex: Picker.tree ? Picker.treeIndex(pane.treeRoot) : Picker.treeIndex("")
            rowHeight: 26
            iconSource: (index, label, expanded) => Picker.folderIcon(label, expanded)
            onActivated: index => Picker.navigate(Picker.treePath(index))
            onRootIndexChanged: pane.revealFolder()
        }
    }
}
