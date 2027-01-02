// A pane's first row as Arke draws it (crates/app/src/explorer/top_bar.rs:601 `render_pane_row`,
// view/context_bar.rs; docs/arke-parity/pathbar-toolbar.md, section T): Up, the path bar, the folder's buttons (Paste
// with files on the clipboard, New folder) or the selection's (New folder, Open, Rename with one item, Cut, Copy,
// Delete, in context_bar.rs:1206 `hide_order`), a divider, then the view tools: Sort ▾, the view ▾, the preview pane
// and the split toggles. Which buttons show and whether they work is `paneState` (a PaneBarState); the path bar's is
// `pathModel` (a PathBarModel). Presses go out as signals; the preview and split toggles only ask (the window's
// controller decides, signal names in the PR). As the row narrows Sort, then the selection's buttons fold into "⋯"
// (explorer/fold.rs, PaneBarState::shownActions), which asks for the selection's or the folder's menu (moreRequested).
// From the keyboard (explorer/toolbar.rs:5-7, F6 reaches it through focusButtons()): Left / Right move between the
// buttons, Home / End to the first and last, Space / Enter press, Escape goes back to the list (escaped). Standalone: PaneRow { paneState: PaneBarState {}; pathModel: PathBarModel {} }
import QtQuick
import QtQuick.Controls.Basic as B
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
    // the tabs in the title bar (Arke settings.rs:243-252 TabStripPlace::TitleBar, top_bar.rs:5-25): the path box doubles
    // as this pane's search box, in the same slot and at the same width. `search` is this pane's SearchController. The
    // box shows the search while it has the keyboard or holds a query (top_bar.rs:781-790 `path_shows_search`), never
    // while the path is being typed; left empty, the path comes back.
    property var search: null
    property bool searchInPath: false
    property bool searchWanted: false // the magnifier or Ctrl+F asked for it, until the box has the keyboard
    readonly property bool searchShown: searchInPath && !!search && !(pathModel && pathModel.editing)
                                        && (searchWanted || searchField.typing || searchField.optionsOpen || search.text !== "" || search.showingResults)
    readonly property alias searchBox: searchField
    // ── looks (Arke: h_ctx row, s_4 gaps, icon-only action buttons) ──
    property int buttonSize: 32
    property int gap: 4

    readonly property alias pathBox: path
    // the magnifier, Ctrl+F, F6: the search box in the path box, with the keyboard (FocusFilter, top_bar.rs:817-833)
    function openSearch() {
        searchWanted = true;
        searchField.focusField();
        Qt.callLater(() => { if (!searchField.typing) searchWanted = false; });
    }
    // the app's own buttons after the folder's or selection's (HX-Erabu's PaneExtras)
    default property alias extras: extraRow.data

    signal upClicked()
    signal actionClicked(string id, int modifiers) // paste | newFolder | open | rename | cut | copy | delete (Shift: for good)
    signal sortPicked(string key, bool ascending)
    signal viewPicked(string view, int iconSize)
    signal showHiddenToggled()
    signal previewToggleRequested()
    signal splitToggleRequested()
    signal splitDropped(var paths) // folders let go on the split toggle (context_bar.rs:423-434 DropTarget::Split)
    signal moreRequested(real x, real y)   // "⋯" (context_bar.rs:1226 `more_button`), the window point under it
    signal escaped()                       // Escape on a button: the keyboard back to the list (toolbar.rs:365)
    signal searchClosed()                  // the search in the path box ended (its ×, Esc when empty): the keyboard to the list

    // F6 stops here: the keyboard on the first button (toolbar.rs:5)
    function focusButtons() {
        const list = bar.buttons();
        if (list.length > 0)
            list[0].forceActiveFocus(Qt.TabFocusReason);
    }
    // the buttons the keyboard walks, in the order drawn: shown and enabled
    function buttons() {
        const out = [];
        const walk = item => {
            for (let i = 0; i < item.children.length; ++i) {
                const c = item.children[i];
                if (!c.visible || c === pathSlot)
                    continue; // the path bar (or the search in its place) is a stop of its own
                if (c.focusPolicy !== undefined && c.activeFocusOnTab !== undefined && c.enabled && c.iconName !== undefined)
                    out.push(c);
                else
                    walk(c);
            }
        };
        walk(rowLayout);
        return out.filter(b => b.visible).sort((a, b) => a.mapToItem(bar, 0, 0).x - b.mapToItem(bar, 0, 0).x);
    }

    // context_bar.rs and locales/browse.yml sel.*: the buttons' icons and names
    readonly property var actionLooks: ({
        paste: { icon: "clipboard-paste", tip: qsTr("粘贴（Ctrl+V）") },
        newFolder: { icon: "folder-plus", tip: qsTr("新建文件夹（Ctrl+Shift+N）") },
        open: { icon: "folder-open", tip: qsTr("打开（Enter）") }, // Arke Icon::Open (properties/view.rs:242); not the Forward arrow (#69)
        rename: { icon: "pencil", tip: qsTr("重命名（F2）") },
        cut: { icon: "scissors", tip: qsTr("剪切（Ctrl+X）") },
        copy: { icon: "copy", tip: qsTr("复制（Ctrl+C）") },
        delete: { icon: "trash", tip: qsTr("删除（Delete）"), danger: true }
    })

    implicitHeight: 44
    implicitWidth: 900

    // what the row gives way by (PaneBarState fold): never folding are Up, the divider, the view options, the preview and
    // split toggles, the app's own buttons and the margins
    Binding { target: bar.paneState; property: "rowWidth"; value: bar.width; when: !!bar.paneState }
    Binding { target: bar.paneState; property: "buttonWidth"; value: bar.buttonSize; when: !!bar.paneState }
    Binding { target: bar.paneState; property: "sortWidth"; value: bar.buttonSize + 14; when: !!bar.paneState }
    Binding { target: bar.paneState; property: "gap"; value: bar.gap; when: !!bar.paneState }
    Binding { target: bar.paneState; property: "pathMinWidth"; value: pathSlot.Layout.minimumWidth; when: !!bar.paneState }
    Binding {
        target: bar.paneState; property: "fixedWidth"; when: !!bar.paneState
        value: rowLayout.anchors.leftMargin + rowLayout.anchors.rightMargin + (bar.buttonSize + bar.gap) * 3
               + (bar.buttonSize + 14 + bar.gap) + (9 + bar.gap)
    }
    Binding {
        // folded, the row sits in a closed popup and may measure 0 there: keep the last width then
        target: bar.paneState; property: "extrasWidth"; restoreMode: Binding.RestoreNone
        when: !!bar.paneState && (!bar.extrasFolded || extraRow.implicitWidth > 0)
        value: extraRow.implicitWidth > 0 ? extraRow.implicitWidth + bar.gap : 0
    }
    // a pane too narrow for the app's own buttons: they go behind a "⋯" of their own (PaneBarState.extrasFolded)
    readonly property bool extrasFolded: !!paneState && paneState.extrasFolded
    onExtrasFoldedChanged: if (!extrasFolded) extrasPopup.close()


    RowLayout {
        id: rowLayout
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 12
        spacing: bar.gap
        // the keyboard in the row (toolbar.rs:318 `toolbar_key`): the buttons pass on what they do not take
        Keys.onPressed: e => {
            if (e.modifiers & ~Qt.KeypadModifier)
                return;
            const list = bar.buttons();
            const at = list.findIndex(b => b.activeFocus);
            if (at < 0)
                return;
            let to = -1;
            if (e.key === Qt.Key_Left) to = Math.max(0, at - 1);
            else if (e.key === Qt.Key_Right) to = Math.min(list.length - 1, at + 1);
            else if (e.key === Qt.Key_Home) to = 0;
            else if (e.key === Qt.Key_End) to = list.length - 1;
            else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { list[at].clicked(); e.accepted = true; return; }
            else if (e.key === Qt.Key_Escape) { bar.escaped(); e.accepted = true; return; }
            else return;
            list[to].forceActiveFocus(Qt.TabFocusReason);
            e.accepted = true;
        }
        IconButton {
            objectName: "upButton"
            size: bar.buttonSize
            iconName: "arrow-up"
            enabled: !!bar.paneState && bar.paneState.canUp
            tip: qsTr("上一级（Alt+↑）")
            onClicked: bar.upClicked()
        }
        // the path box's slot: the path, or this pane's search in its place (path-bar / path-search-box)
        Item {
            id: pathSlot
            Layout.fillWidth: true
            // top_bar.rs:219-225 path_min 160, path_min_split 64 (a split pane: half as wide, "… › current folder"); the
            // box's own ›, ⌄ and magnifier need about 120 here, so no less than that
            Layout.minimumWidth: bar.split ? 120 : 160
            clip: true
            implicitHeight: path.implicitHeight
            PathBox {
                id: path
                anchors.fill: parent
                visible: !bar.searchShown
                model: bar.pathModel
                thisPc: bar.thisPc
                network: bar.network
                resultsTag: bar.resultsTag
                searchButton: bar.searchInPath && !!bar.search
                onSearchRequested: bar.openSearch()
            }
            SearchBox {
                id: searchField
                objectName: "pathSearchBox"
                anchors.fill: parent
                visible: bar.searchShown
                search: bar.search
                inPath: true
                onTypingChanged: if (typing) bar.searchWanted = false
                onClosed: bar.searchClosed()
                onEscaped: bar.searchClosed() // Esc in the empty box: the path back, the keyboard to the list
            }
        }
        Repeater {
            model: bar.paneState ? bar.paneState.shownActions : []
            delegate: IconButton {
                required property string modelData
                objectName: "action-" + modelData
                size: bar.buttonSize
                iconName: (bar.actionLooks[modelData] || {}).icon || "circle-dot"
                kind: (bar.actionLooks[modelData] || {}).danger ? "danger" : "ghost"
                tip: (bar.actionLooks[modelData] || {}).tip || modelData
                // Space / Enter from the keyboard (the mouse goes through the area below)
                onClicked: bar.actionClicked(modelData, 0)
                // Delete with Shift deletes for good after asking, as in File Explorer (context_bar.rs:524); the
                // presses go through this area for their modifiers, hover stays the button's
                MouseArea {
                    anchors.fill: parent
                    onClicked: e => bar.actionClicked(modelData, e.modifiers)
                }
            }
        }
        // "⋯" with a selection: after its buttons (context_bar.rs:1226 `more_button`)
        IconButton {
            id: moreSel
            objectName: "moreButton"
            visible: !!bar.paneState && bar.paneState.moreShown && bar.paneState.selectionCount > 0 && !bar.paneState.searching
            size: bar.buttonSize
            iconName: "ellipsis"
            tip: qsTr("更多操作") // locales/browse.yml sel.more
            onClicked: { const p = moreSel.mapToItem(null, 0, moreSel.height); bar.moreRequested(p.x, p.y); }
        }
        Item {
            id: extrasSlot
            visible: !bar.extrasFolded
            implicitWidth: extraRow.implicitWidth
            implicitHeight: extraRow.implicitHeight
            RowLayout { id: extraRow; parent: bar.extrasFolded ? extrasHolder : extrasSlot; spacing: bar.gap }
        }
        IconButton {
            id: extrasMore
            objectName: "extrasMoreButton"
            visible: bar.extrasFolded
            size: bar.buttonSize
            iconName: "ellipsis"
            active: extrasPopup.opened
            tip: qsTr("更多工具")
            onClicked: extrasPopup.opened ? extrasPopup.close() : extrasPopup.open()
            B.Popup {
                id: extrasPopup
                y: extrasMore.height + 4
                x: extrasMore.width - width
                padding: 4
                background: Rectangle { radius: Theme.radiusMd; color: Theme.popover; border.color: Theme.border }
                contentItem: Item { id: extrasHolder; implicitWidth: extraRow.implicitWidth; implicitHeight: extraRow.implicitHeight }
            }
        }
        Rectangle { implicitWidth: 1; implicitHeight: 18; color: Theme.border; Layout.leftMargin: 4; Layout.rightMargin: 4 }
        // Sort ▾ (sort_flyout.rs, sortopts.rs): the column, then the direction
        ToolButton {
            id: sortButton
            objectName: "sortButton"
            visible: !(bar.paneState && bar.paneState.sortFolded)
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
        // "⋯" with nothing selected: among the view tools, holding Sort (fold.rs:33)
        IconButton {
            id: moreView
            objectName: "moreViewButton"
            visible: !!bar.paneState && bar.paneState.moreShown && !moreSel.visible
            size: bar.buttonSize
            iconName: "ellipsis"
            tip: qsTr("更多操作")
            onClicked: { const p = moreView.mapToItem(null, 0, moreView.height); bar.moreRequested(p.x, p.y); }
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
            DropArea {
                anchors.fill: parent
                keys: ["text/uri-list"]
                onDropped: drop => {
                    if (!drop.hasUrls) return;
                    bar.splitDropped(drop.urls.map(u => decodeURIComponent(u.toString().replace(/^file:\/\//, ""))));
                    drop.accept(Qt.LinkAction);
                }
            }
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
