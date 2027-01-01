// A pane's first row as Arke draws it (crates/app/src/explorer/top_bar.rs:601 `render_pane_row`,
// view/context_bar.rs; docs/arke-parity/pathbar-toolbar.md, section T): Up, the path bar, the folder's buttons (Paste
// with files on the clipboard, New folder) or the selection's (New folder, Open, Rename with one item, Cut, Copy,
// Delete, in context_bar.rs:1206 `hide_order`), a divider, then the view tools: Sort ▾, the view ▾, the preview pane
// and the split toggles. Which buttons show and whether they work is `paneState` (a PaneBarState); the path bar's is
// `pathModel` (a PathBarModel). Presses go out as signals; the preview and split toggles only ask (the window's
// controller decides, signal names in the PR). Standalone: PaneRow { paneState: PaneBarState {}; pathModel: PathBarModel {} }
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: bar
    property var paneState: null
    property var pathModel: null
    property var thisPc: []
    property var network: []
    property string resultsTag: ""
    // the view tools' state
    property string sortKey: "name"
    property bool ascending: true
    property string view: "list"    // list | grid
    property int iconSize: 88
    property bool showHidden: false
    property bool previewShown: false
    property bool split: false
    // ── looks (Arke: h_ctx row, s_4 gaps, icon-only action buttons) ──
    property int buttonSize: 32
    property int gap: 4

    readonly property alias pathBox: path
    // the app's own buttons after the folder's or selection's (HX-Erabu's PaneExtras)
    default property alias extras: extraRow.data

    signal upClicked()
    signal actionClicked(string id, int modifiers) // paste | newFolder | open | rename | cut | copy | delete (Shift: for good)
    signal sortPicked(string key, bool ascending)
    signal viewPicked(string view, int iconSize)
    signal showHiddenToggled()
    signal previewToggleRequested()
    signal splitToggleRequested()

    // context_bar.rs and locales/browse.yml sel.*: the buttons' icons and names
    readonly property var actionLooks: ({
        paste: { icon: "clipboard-paste", tip: qsTr("粘贴（Ctrl+V）") },
        newFolder: { icon: "folder-plus", tip: qsTr("新建文件夹（Ctrl+Shift+N）") },
        open: { icon: "arrow-right", tip: qsTr("打开（Enter）") },
        rename: { icon: "pencil", tip: qsTr("重命名（F2）") },
        cut: { icon: "scissors", tip: qsTr("剪切（Ctrl+X）") },
        copy: { icon: "copy", tip: qsTr("复制（Ctrl+C）") },
        delete: { icon: "trash", tip: qsTr("删除（Delete）"), danger: true }
    })

    implicitHeight: 44
    implicitWidth: 900

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 12
        spacing: bar.gap
        IconButton {
            objectName: "upButton"
            size: bar.buttonSize
            iconName: "arrow-up"
            enabled: !!bar.paneState && bar.paneState.canUp
            tip: qsTr("上一级（Alt+↑）")
            onClicked: bar.upClicked()
        }
        PathBox {
            id: path
            Layout.fillWidth: true
            Layout.minimumWidth: 160
            model: bar.pathModel
            thisPc: bar.thisPc
            network: bar.network
            resultsTag: bar.resultsTag
        }
        Repeater {
            model: bar.paneState ? bar.paneState.actions : []
            delegate: IconButton {
                required property string modelData
                objectName: "action-" + modelData
                size: bar.buttonSize
                iconName: (bar.actionLooks[modelData] || {}).icon || "circle-dot"
                kind: (bar.actionLooks[modelData] || {}).danger ? "danger" : "ghost"
                tip: (bar.actionLooks[modelData] || {}).tip || modelData
                // Delete with Shift deletes for good after asking, as in File Explorer (context_bar.rs:524); the
                // presses go through this area for their modifiers, hover stays the button's
                MouseArea {
                    anchors.fill: parent
                    onClicked: e => bar.actionClicked(modelData, e.modifiers)
                }
            }
        }
        RowLayout { id: extraRow; spacing: bar.gap }
        Rectangle { implicitWidth: 1; implicitHeight: 18; color: Theme.border; Layout.leftMargin: 4; Layout.rightMargin: 4 }
        // Sort ▾ (sort_flyout.rs, sortopts.rs): the column, then the direction
        ToolButton {
            id: sortButton
            objectName: "sortButton"
            iconName: "arrow-up-down"
            tip: qsTr("排序")
            onClicked: sortMenu.popup(sortButton, 0, sortButton.height)
        }
        // the view ▾ (viewopts.rs): the layout, the icon size, hidden items
        ToolButton {
            id: viewButton
            objectName: "viewButton"
            iconName: bar.view === "grid" ? "layout-grid" : "list"
            tip: qsTr("视图选项")
            onClicked: viewMenu.popup(viewButton, 0, viewButton.height)
        }
        IconButton {
            objectName: "previewToggle"
            size: bar.buttonSize
            iconName: "panel-right"
            active: bar.previewShown
            tip: qsTr("预览窗格（%1 快速预览）").arg("Space")
            onClicked: bar.previewToggleRequested()
        }
        IconButton {
            objectName: "splitToggle"
            size: bar.buttonSize
            iconName: "layout-dashboard"
            active: bar.split
            tip: bar.split ? qsTr("取消拆分") : qsTr("拆分为两个窗格")
            onClicked: bar.splitToggleRequested()
        }
    }

    Menu {
        id: sortMenu
        model: [
            { id: "name", text: qsTr("名称"), checkable: true, checked: bar.sortKey === "name" },
            { id: "modified", text: qsTr("修改日期"), checkable: true, checked: bar.sortKey === "modified" },
            { id: "type", text: qsTr("类型"), checkable: true, checked: bar.sortKey === "type" },
            { id: "size", text: qsTr("大小"), checkable: true, checked: bar.sortKey === "size" },
            { separator: true },
            { id: "asc", text: qsTr("递增"), icon: "arrow-up", checkable: true, checked: bar.ascending },
            { id: "desc", text: qsTr("递减"), icon: "arrow-down", checkable: true, checked: !bar.ascending }
        ]
        // a column picked anew starts as Arke's starts_ascending (core/src/sort.rs:50-57): names and types A to Z,
        // dates and sizes newest / largest first
        onTriggered: id => {
            if (id === "asc" || id === "desc") bar.sortPicked(bar.sortKey, id === "asc");
            else bar.sortPicked(id, id === bar.sortKey ? bar.ascending : id === "name" || id === "type");
        }
    }
    Menu {
        id: viewMenu
        model: [
            { id: "list", text: qsTr("详细信息"), icon: "list", shortcut: "Ctrl+Shift+6", checkable: true, checked: bar.view !== "grid" },
            { id: "grid:192", text: qsTr("超大图标"), icon: "layout-grid", shortcut: "Ctrl+Shift+1", checkable: true, checked: bar.view === "grid" && bar.iconSize === 192 },
            { id: "grid:88", text: qsTr("大图标"), icon: "layout-grid", shortcut: "Ctrl+Shift+2", checkable: true, checked: bar.view === "grid" && bar.iconSize === 88 },
            { id: "grid:64", text: qsTr("中等图标"), icon: "layout-grid", shortcut: "Ctrl+Shift+3", checkable: true, checked: bar.view === "grid" && bar.iconSize === 64 },
            { id: "grid:48", text: qsTr("小图标"), icon: "layout-grid", shortcut: "Ctrl+Shift+4", checkable: true, checked: bar.view === "grid" && bar.iconSize === 48 },
            { separator: true },
            { id: "hidden", text: qsTr("显示隐藏的项目"), shortcut: "Ctrl+H", checkable: true, checked: bar.showHidden }
        ]
        onTriggered: id => {
            if (id === "hidden") bar.showHiddenToggled();
            else if (id === "list") bar.viewPicked("list", bar.iconSize);
            else bar.viewPicked("grid", parseInt(id.slice(5)));
        }
    }

    // an icon with a ⌄ after it, opening its menu on press (sort_flyout.rs: the Sort button)
    component ToolButton: IconButton {
        size: bar.buttonSize
        implicitWidth: bar.buttonSize + 14
        Icon {
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-down"
            size: 10
            color: Theme.mutedForeground
        }
    }
}
