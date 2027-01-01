// The pane row's tools for two sides, as Arke puts them beside the split toggle (explorer/view/context_bar.rs
// render_sync_toggle; explorer/compare.rs render_compare_toggle, render_compare_chip): synchronized browsing, compare
// folders, and while comparing "N 项不同" of the side in use with "选择" (select the differences on both sides).
// Only while the window shows two sides. UI only: it reads Picker.panes / Picker.comparing and asks through them;
// the owner (Main.qml) puts it in PaneRow's extras slot and answers selectDifferencesRequested.
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

RowLayout {
    id: tools
    property var panes: Picker.panes
    property bool comparing: Picker.comparing
    property var compareCounts: Picker.compareCounts
    // --- how it looks ---
    property int buttonSize: 32
    spacing: 4
    visible: Picker.browsing && !!panes && panes.split

    signal selectDifferencesRequested()

    IconButton {
        objectName: "syncToggle"
        size: tools.buttonSize
        iconName: "link"
        active: tools.panes.synced
        tip: qsTr("同步浏览 (Ctrl+Shift+S)")
        onClicked: tools.panes.synced = !tools.panes.synced
    }
    IconButton {
        objectName: "compareToggle"
        size: tools.buttonSize
        iconName: "layers"
        active: tools.comparing
        tip: qsTr("比较文件夹 (Ctrl+Shift+D)")
        onClicked: Picker.toggleCompare()
    }
    Text {
        readonly property int n: tools.comparing ? tools.compareCounts[tools.panes.activeSide] : 0
        visible: tools.comparing
        text: n === 0 && tools.compareCounts[1 - tools.panes.activeSide] === 0 ? qsTr("内容相同") : qsTr("%1 项不同").arg(n)
        color: Theme.mutedForeground
        font.pixelSize: Theme.fontSmall
    }
    Button {
        visible: tools.comparing && (tools.compareCounts[0] + tools.compareCounts[1]) > 0
        size: "sm"
        kind: "ghost"
        text: qsTr("选择")
        tip: qsTr("在两个窗格选择不同的项目")
        onClicked: tools.selectDifferencesRequested()
    }
}
