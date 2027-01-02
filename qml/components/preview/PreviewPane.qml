// The side preview pane: the item's picture or contents in a frame, its name with Open / Open with / Copy path /
// Properties, and the Info list, which folds away (crates/app/src/explorer/preview/pane.rs: pane_title 556-612,
// pane_actions 615-682, pane_info_block 1828-1909, preview_column 1565-1826; the frame and details boundary
// 1476-1563). Several items selected: their summary (preview.rs:1170). Nothing selected: "选择要预览的项目".
// The window's skeleton decides whether the pane is on and where it sits; it hands over only the item:
//   PreviewPane { path: currentPath; selection: selectedPaths; shown: previewOn }
// and does what the pane asks through the signals.
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: pane
    // what the window hands over
    property string path: ""                // the item under the cursor while selected, or the only selected one
    property var selection: []              // every selected path (more than one: the summary)
    property var fallback: ({})             // name / mime / sizeText / modifiedText of an item not on disk (in an archive)
    property bool shown: visible
    property bool showHidden: false
    property bool searchMode: false         // the list shows search results: the location opens the item's folder
    property bool totalsOnRequest: true     // folder sizes wait for "计算" (folder_total.rs)
    property bool infoHidden: false         // the Info list folded away (#180, pane.rs:1911 toggle_info)
    property real frameShare: 0.5           // the frame's share of the pane above the details (preview_split)
    // looks
    property int padding: Theme.space4      // preview_frame: s_16
    property int frameMinHeight: 120        // pane_frame_min_h
    property color paper: Theme.background
    property bool bordered: true
    readonly property alias controller: ctl

    signal openRequested(string path, bool isDir)
    signal openWithRequested(string path)
    signal copyPathRequested(string path)
    signal propertiesRequested(string path)
    signal revealRequested(string path)
    signal passwordRequested(string path)

    color: paper

    PreviewController {
        id: ctl
        path: pane.path
        selection: pane.selection
        fallback: pane.fallback
        active: pane.shown
        showHidden: pane.showHidden
        totalsOnRequest: pane.totalsOnRequest
        pageTarget: Qt.size(Math.max(200, frame.width) * Screen.devicePixelRatio, Math.max(200, frame.height) * Screen.devicePixelRatio)
    }

    Rectangle { visible: pane.bordered; width: 1; height: parent.height; color: Theme.border }

    // nothing selected
    Text {
        anchors.centerIn: parent
        visible: ctl.kind === "none"
        text: qsTr("选择要预览的项目")
        color: Theme.mutedForeground
        font.pixelSize: Theme.fontSmall
    }

    // several selected
    Flickable {
        anchors.fill: parent
        anchors.margins: pane.padding
        visible: ctl.kind === "summary"
        clip: true
        contentHeight: summaryView.implicitHeight
        SelectionSummary { id: summaryView; width: parent.width; summary: ctl.summary }
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: pane.padding
        visible: ctl.kind !== "none" && ctl.kind !== "summary"
        spacing: Theme.space3

        PreviewBody {
            id: frame
            Layout.fillWidth: true
            Layout.preferredHeight: pane.infoHidden ? column.height - title.height - heading.height - column.spacing * 2
                                  : Math.max(pane.frameMinHeight, (column.height - title.height) * pane.frameShare)
            clip: true
            ctl: ctl
            onPasswordRequested: pane.passwordRequested(ctl.itemPath || pane.path)
            onOpenEntry: (p, isDir) => pane.openRequested(p, isDir)
        }
        // the boundary under the frame: drag to share the pane, double click for the default (pane.rs:1485-1563)
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 6
            Layout.topMargin: -Theme.space3 + 2
            Layout.bottomMargin: -Theme.space3 + 2
            visible: !pane.infoHidden
            Rectangle { anchors.centerIn: parent; width: 32; height: 3; radius: 2; color: drag.containsMouse || drag.pressed ? Theme.borderStrong : "transparent" }
            MouseArea {
                id: drag
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeVerCursor
                property real startY: 0
                property real startShare: 0
                onPressed: e => { startY = mapToItem(column, 0, e.y).y; startShare = pane.frameShare; }
                onPositionChanged: e => {
                    if (!pressed) return;
                    const dy = mapToItem(column, 0, e.y).y - startY;
                    pane.frameShare = Math.max(0.15, Math.min(0.85, startShare + dy / Math.max(1, column.height - title.height)));
                }
                onDoubleClicked: pane.frameShare = 0.5
            }
        }

        // name and actions (pane_title)
        RowLayout {
            id: title
            Layout.fillWidth: true
            spacing: Theme.space3
            Image {
                Layout.alignment: Qt.AlignTop
                source: ctl.iconName
                sourceSize: Qt.size(32, 32)
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
            }
            Text {
                objectName: "pane-name"
                Layout.fillWidth: true
                text: ctl.name
                color: Theme.foreground
                font.pixelSize: Theme.fontBody + 1
                font.weight: Font.DemiBold
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            // quiet on purpose, so the preview stays the thing to look at (pane.rs:613-682)
            RowLayout {
                objectName: "pane-actions"
                Layout.alignment: Qt.AlignTop
                spacing: 2
                IconButton { objectName: "pane-open"; iconName: "folder-open"; size: 28; tip: qsTr("打开"); onClicked: pane.openRequested(ctl.itemPath, ctl.isDir) }
                IconButton { objectName: "pane-open-with"; visible: !ctl.isDir; iconName: "app-window"; size: 28; tip: qsTr("打开方式…"); onClicked: pane.openWithRequested(ctl.itemPath) }
                IconButton { objectName: "pane-copy-path"; iconName: "clipboard"; size: 28; tip: qsTr("复制路径"); onClicked: pane.copyPathRequested(ctl.itemPath) }
                IconButton { objectName: "pane-properties"; iconName: "info"; size: 28; tip: qsTr("属性"); onClicked: pane.propertiesRequested(ctl.itemPath) }
            }
        }

        // "信息" and the fold (info_heading, pane.rs:1871-1909)
        RowLayout {
            id: heading
            Layout.fillWidth: true
            Text { text: qsTr("信息"); color: Theme.foreground; font.pixelSize: Theme.fontSmall; font.weight: Font.DemiBold }
            Item { Layout.fillWidth: true }
            IconButton {
                objectName: "pane-info-toggle"
                iconName: pane.infoHidden ? "chevron-up" : "chevron-down"
                size: 24
                iconSize: 14
                tip: pane.infoHidden ? qsTr("显示详细信息") : qsTr("隐藏详细信息")
                onClicked: pane.infoHidden = !pane.infoHidden
            }
        }
        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !pane.infoHidden
            clip: true
            contentHeight: info.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            InfoTable {
                id: info
                width: parent.width
                rows: ctl.details
                locationLinks: pane.searchMode
                onCalculateRequested: ctl.calculateSize()
                onLocationClicked: pane.revealRequested(ctl.itemPath)
            }
        }
        Item { Layout.fillHeight: true; visible: pane.infoHidden; Layout.preferredHeight: 0 }
    }
}
