// Left column, laid out as Arke's sidebar on Linux (crates/app/src/layout.rs:146 the sections' order; table
// /workspace/work/erabu/arke-parity/places-windows.md D1-D6): 收藏夹 (the user's folders as tiles, the file
// managers' bookmarks as rows under them), 此电脑 (the home folder and the local drives with their free space),
// 网络 (network mounts and gvfs shares). Each heading folds its section, remembered. The folder tree of the current
// place stays below until it moves under the rows (D7)
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: pane
    signal trashRequested() // the 回收站 row (Arke's Recycle Bin row, last in the pinned list)
    readonly property string treeRoot: Picker.folder.startsWith(Picker.homePath) ? Picker.homePath : "/"
    function revealFolder() { revealTimer.restart(); }
    function folded(section) { return Picker.collapsedSections.indexOf(section) >= 0; }

    color: Theme.dark ? Theme.background : Theme.muted

    Timer {
        id: revealTimer
        interval: 60
        onTriggered: if (Picker.tree && !Picker.folder.startsWith("recent:")) tree.reveal(Picker.treeIndex(Picker.folder))
    }

    component PlaceRow: SidebarItem {
        required property var modelData
        implicitHeight: 30
        text: modelData.label
        iconName: modelData.icon
        selected: Picker.folder === modelData.path
        onClicked: Picker.navigate(modelData.path)
    }

    // the places scroll on their own as in Arke (workspace/sidebar/layout.rs:5-8, :36 `scrolling`); the folder tree
    // below keeps at least eight rows until it moves under the rows (D7)
    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: Theme.space2
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: column
            width: flick.width
            spacing: 2

            SidebarItem {
                implicitHeight: 30
                text: qsTr("最近")
                iconName: "clock"
                selected: Picker.folder.startsWith("recent:")
                onClicked: Picker.navigate("recent:///")
            }
            SidebarItem {
                implicitHeight: 30
                text: qsTr("回收站")
                iconName: "trash-2"
                onClicked: pane.trashRequested()
            }

            SidebarHeading {
                objectName: "heading-favorites"
                text: qsTr("收藏夹")
                iconName: "pin"
                collapsed: pane.folded("favorites")
                onClicked: Picker.toggleSection("favorites")
            }
            FavoriteTiles {
                visible: !pane.folded("favorites") && Picker.favorites.length > 0
                Layout.fillWidth: true
                model: Picker.favorites
                current: Picker.folder
                onOpened: path => Picker.navigate(path)
            }
            Repeater {
                model: pane.folded("favorites") ? [] : Picker.favoriteRows
                delegate: PlaceRow {}
            }

            SidebarHeading {
                objectName: "heading-thisPc"
                text: qsTr("此电脑")
                iconName: "hard-drive"
                collapsed: pane.folded("thisPc")
                onClicked: Picker.toggleSection("thisPc")
            }
            Repeater {
                model: pane.folded("thisPc") ? [] : Picker.thisPc
                delegate: DriveRow {
                    required property var modelData
                    text: modelData.label
                    iconName: modelData.icon
                    freeText: modelData.freeText || ""
                    used: modelData.used !== undefined ? modelData.used : -1
                    selected: Picker.folder === modelData.path
                    onClicked: Picker.navigate(modelData.path)
                }
            }

            SidebarHeading {
                objectName: "heading-network"
                text: qsTr("网络")
                iconName: "globe"
                collapsed: pane.folded("network")
                onClicked: Picker.toggleSection("network")
            }
            Repeater {
                model: pane.folded("network") ? [] : Picker.network
                delegate: PlaceRow {}
            }

            SidebarSection { text: qsTr("文件夹") }
            TreeList {
                id: tree
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(8 * 26, flick.height - y)
                model: Picker.tree
                rootIndex: Picker.tree ? Picker.treeIndex(pane.treeRoot) : Picker.treeIndex("")
                rowHeight: 26
                iconSource: (index, label, expanded) => Picker.folderIcon(label, expanded)
                onActivated: index => Picker.navigate(Picker.treePath(index))
                onRootIndexChanged: pane.revealFolder()
            }
        }
    }
}
