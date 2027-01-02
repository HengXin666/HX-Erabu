// The window's skeleton wired to its controller: the tab strips (WindowTabBar) over one side or two (SplitPanes), the
// tab menu and the keys Arke binds for tabs and sides (crates/app/src/commands.rs
// COMMANDS: new_tab / go_to_folder Ctrl+T, close_tab Ctrl+W / Ctrl+F4, reopen_closed_tab Ctrl+Shift+T, next_tab
// Ctrl+Tab / Ctrl+PageDown, prev_tab Ctrl+Shift+Tab / Ctrl+PageUp, toggle_sync_browsing Ctrl+Shift+S, compare_folders Ctrl+Shift+D, copy_to_peer
// Alt+C, move_to_peer Alt+M, new_window Ctrl+N; workspace/tabs.rs on_key_down Ctrl+1..8 / Ctrl+9).
// This is the only window component that knows PanesController (`panes`) and Picker; the pieces it puts together
// take properties and give signals, so their look can change on its own. Main.qml mounts it and parents the file
// view of the side in use into `activeSlot`.
import QtQuick
import HxUi
import HxErabu

Item {
    id: frame

    property var panes: Picker.panes
    property bool showTabs: Picker.browsing
    // the paths selected in the side in use and whether its list has the keys (Alt+C / Alt+M work from the list)
    property var selectedPaths: []
    property bool listFocused: false
    property bool keysEnabled: showTabs
    // the tab strip in the title bar (Arke settings.rs:243-252 TabStripPlace::TitleBar, HX-Erabu's default so the files
    // have the room): the window's title row takes `tabStrip` (TitleTabs), the sides keep only their pane rows. Off, each
    // side has its strip on top in a row of its own (TabStripPlace::OwnRow).
    property bool tabsInTitle: true
    readonly property Component tabStrip: showTabs && tabsInTitle ? strip : null
    // each side's own pane row under its tabs (Arke explorer/top_bar.rs:601 render_pane_row, one per pane): a Component
    // made once per side with `side` set, the owner's (Main.qml SideRow); rowOf(side) is the one made
    property Component sideRow: null
    function rowOf(side) { return split.subOf(side); }
    // where the divider is and whether both sides show, for the tabs in the title row
    readonly property real leftWidth: split.leftWidth
    readonly property bool twoDrawn: split.twoDrawn

    // where each side's file view goes (Main.qml puts one full SideView in each, so both keep their selection and scroll)
    function slotOf(side) { return split.slot(side); }
    readonly property Item activeSlot: split.slot(panes.activeSide)
    // the pinned tab whose name is typed in place (tab menu 重命名)
    property int renameSide: -1
    property int renameIndex: -1

    // --- what other areas ask of the window (agreed names; the side not merged yet binds to these) ---
    // the sidebar's menu (Sidebar.canOpenTabs / canOpenWindows / canSplit): where a place may open
    readonly property bool canOpenTabs: showTabs
    readonly property bool canOpenWindows: Picker.browsing
    readonly property bool canSplit: showTabs
    // the path bar's buttons and menu (win.splitToggleRequested / newTabRequested(path, activate) / previewToggleRequested)
    function toggleSplit() { panes.toggleSplit(); }
    function newTab(path, activate) { if (path) panes.openFolderTab(path, activate); else panes.newTab(); }
    // the strip's "+": a new tab as Settings › 打开新标签页时 says, when the window gives how (Main.newTabAsSet), else on
    // the side's folder (palette_overlay.rs:57-77: the "+" goes the way Ctrl+T does)
    property var newTabAsSet: null
    function newTabOn(side) { if (newTabAsSet) { panes.activateSide(side); newTabAsSet(); } else panes.newTabOn(side); }
    function togglePreview() { panes.previewOn = !panes.previewOn; }
    Connections {
        target: frame.Window.window
        ignoreUnknownSignals: true
        function onSplitToggleRequested() { frame.toggleSplit(); }
        function onNewTabRequested(path, activate) { frame.newTab(path, activate); }
        function onPreviewToggleRequested() { frame.togglePreview(); }
    }

    // the sidebar's rows (components/sidebar; Arke workspace/sidebar/actions.rs): 在新标签页中打开 at the end of the tabs,
    // in the background (MENU_NEW_TAB_IN_FRONT), 在新窗口中打开 (instance::open_new_window), 在拆分视图中打开
    // (open_in_split); the window says which of them it has
    Binding { target: Sidebar; property: "canOpenTabs"; value: frame.canOpenTabs }
    Binding { target: Sidebar; property: "canOpenWindows"; value: frame.canOpenWindows }
    Binding { target: Sidebar; property: "canSplit"; value: frame.canSplit }
    Connections {
        target: Sidebar
        function onOpenInNewTab(path) { frame.panes.openFolderTab(path, false); }
        function onOpenInNewWindow(path) { Picker.newWindow(path); }
        function onOpenInSplit(path) { frame.panes.openBeside([path]); }
    }

    // the context menu's rows that open elsewhere (FileActions.viewRequested; Arke explorer/menu/commands.rs
    // OpenInNewTab / OpenInSplit, workspace/events.rs open_child_tab / open_in_split): a tab after the one in use, in the
    // background as Arke's menu opens it (explorer.rs MENU_NEW_TAB_IN_FRONT = false); one folder on the other side
    Connections {
        target: FileActions
        function onViewRequested(id, list, arg) {
            if (id === "openNewTab") {
                list.forEach(p => frame.panes.openChildTab(p, false));
            } else if (id === "openFileLocationNewTab" && list.length > 0) {
                const cut = list[0].lastIndexOf("/");
                frame.panes.openChildTab(cut > 0 ? list[0].slice(0, cut) : "/", false);
            } else if (id === "openInSplit" && list.length > 0) {
                frame.panes.openBeside([list[0]]);
            }
        }
    }

    // --- the tab menu's rows (Arke sidebar/menu.rs tab_menu; names from crates/app/locales/workspace.yml) ---
    function openTabMenu(side, index, item, x, y) {
        const m = panes.tabMenu(side, index);
        tabMenu.side = side;
        tabMenu.index = index;
        tabMenu.model = [
            { id: "pin", text: m.pinned ? qsTr("取消固定标签页") : qsTr("固定标签页"), icon: "pin" },
        ].concat(m.rename ? [{ id: "rename", text: qsTr("重命名"), icon: "pencil" }] : []).concat([
            { id: "duplicate", text: qsTr("复制标签页"), icon: "copy" },
            { id: "close", text: qsTr("关闭标签页"), icon: "x", shortcut: "Ctrl+W" },
            { id: "closeOthers", text: qsTr("关闭其他标签页"), enabled: m.closeOthers },
            { id: "closeAfter", text: qsTr("关闭右侧标签页"), enabled: m.closeAfter },
            { id: "closeDuplicates", text: qsTr("关闭重复的标签页"), enabled: m.closeDuplicates },
            { id: "closeAll", text: qsTr("关闭所有标签页"), enabled: m.closeAll },
            // always there, grey with nothing to reopen, so it is found before it is needed (Arke #668)
            { id: "reopen", text: qsTr("重新打开关闭的标签页"), shortcut: "Ctrl+Shift+T", enabled: m.reopen },
            { separator: true },
            { id: "toOtherSide", text: qsTr("移到另一侧"), enabled: m.toOtherSide },
            { id: "copyToOtherSide", text: qsTr("在另一侧也打开"), enabled: m.copyToOtherSide },
        ]).concat(m.unsplit ? [{ id: "unsplit", text: qsTr("取消拆分") }] : []);
        const p = item.mapToItem(frame, x, y);
        tabMenu.popup(frame, p.x, p.y);
    }
    function runTabMenu(id, side, index) {
        switch (id) {
        case "pin": panes.togglePin(side, index); break;
        case "rename": renameSide = side; renameIndex = index; break;
        case "duplicate": panes.duplicateTab(side, index); break;
        case "close": panes.closeTab(side, index); break;
        case "closeOthers": panes.closeOtherTabs(side, index); break;
        case "closeAfter": panes.closeTabsAfter(side, index); break;
        case "closeDuplicates": panes.closeDuplicateTabs(); break;
        case "closeAll": panes.closeAllTabs(Picker.homePath); break;
        case "reopen": panes.reopenClosed(); break;
        case "toOtherSide": panes.moveToSide(side, index, 1 - side, -1); break;
        case "copyToOtherSide": panes.copyToOtherSide(side, index); break;
        case "unsplit": panes.unsplit(side); break;
        }
    }
    // a tab let go at a point of the window: on the other side's strip or content it moves there; with one side,
    // let go over the content's right half it opens a right side (panes.rs render_split_drop_zone, sides.rs
    // move_to_side); over its own strip the drag already moved it
    function dropSide(side, sceneX, sceneY) {
        const count = panes.left.count + panes.right.count;
        if (count < 2)
            return -1;
        const at = split.sideAt(sceneX, sceneY);
        if (at < 0)
            return -1;
        if (panes.split)
            return at !== side ? at : -1;
        const p = split.mapFromItem(null, sceneX, sceneY);
        return p.x > split.width / 2 ? 1 : -1;
    }
    // Alt+C / Alt+M (Arke explorer/ops.rs transfer_to_peer): the selection into the other side's folder
    function copyOrMoveToPeer(move) {
        const to = panes.peerFolder();
        if (to === "" || selectedPaths.length === 0)
            return false;
        // the menu's own CopyToPeer / MoveToPeer (FileActions.toPeer): both sides on one folder say so instead
        FileActions.toPeer(selectedPaths, to, Picker.folder, move);
        return true;
    }

    SplitPanes {
        id: split
        anchors.fill: parent
        split: frame.panes.split
        ratio: frame.panes.ratio
        activeSide: frame.panes.activeSide
        header: frame.showTabs && !frame.tabsInTitle ? strip : null
        subHeader: frame.sideRow
        // each side a paper on the frame (Look: Arke theme.rs:501-509, 1591-1680)
        paperColor: Look.paper
        paperGap: Look.paperGap
        paperRadius: Look.rPaper
        activeTint: Look.activePaperTint
        // the papers' gap is the divider; pointed at, a line (panes.rs:466-482)
        divider: "transparent"
        dividerHover: Look.lineStrong
        onRatioEdited: r => frame.panes.ratio = r
        onRatioReset: frame.panes.resetRatio()
        onSideActivated: s => frame.panes.activateSide(s)
    }

    Component {
        id: strip
        WindowTabBar {
            id: bar
            model: side === 1 ? frame.panes.right : frame.panes.left
            inUse: !frame.panes.split || frame.panes.activeSide === side
            renameIndex: frame.renameSide === side ? frame.renameIndex : -1
            onRenameCommitted: (i, text) => { (side === 1 ? frame.panes.right : frame.panes.left).rename(i, text); frame.renameSide = -1; }
            onRenameCancelled: frame.renameSide = -1
            onActivated: (i, clicks) => frame.panes.activateTab(side, i)
            onCloseRequested: i => frame.panes.closeTab(side, i)
            onPinClicked: i => frame.panes.togglePin(side, i)
            onNewTabRequested: frame.newTabOn(side)
            onMoveRequested: (from, to) => frame.panes.moveTab(side, from, to)
            onMenuRequested: (i, x, y) => frame.openTabMenu(side, i, bar, x, y)
            onDragMoved: (i, x, y) => {
                const m = side === 1 ? frame.panes.right : frame.panes.left;
                // an unpinned tab dragged: the zone that pins it shows under the start of its strip (tabdrag.rs pin_drop_zone)
                pinZone.side = frame.tabPinned(side, i) ? -1 : side;
                if (pinZone.side >= 0 && pinZone.hit(x, y)) {
                    pinZone.over = true;
                    split.dropZoneText = "";
                    return;
                }
                pinZone.over = false;
                const to = frame.dropSide(side, x, y);
                split.dropZoneSide = to;
                split.dropZoneText = to >= 0 ? qsTr("松开即可并排打开“%1”").arg(m.titleAt(i)) : "";
            }
            onDragReleased: (i, x, y) => {
                split.dropZoneText = "";
                const pin = pinZone.side >= 0 && pinZone.hit(x, y);
                pinZone.side = -1;
                pinZone.over = false;
                if (pin) { // drop_tab_to_pin: pinned, at the end of the pinned group
                    if (!frame.tabPinned(side, i)) frame.panes.togglePin(side, i);
                    return;
                }
                const to = frame.dropSide(side, x, y);
                if (to >= 0)
                    frame.panes.moveToSide(side, i, to, -1);
            }
            onFilesDropped: (i, urls, action) => {
                const m = side === 1 ? frame.panes.right : frame.panes.left;
                const folder = m.folderAt(i);
                const paths = urls.map(u => decodeURIComponent(u.toString().replace(/^file:\/\//, ""))).filter(p => p.startsWith("/"));
                if (folder && paths.length)
                    FileActions.transfer(paths, folder, action === Qt.MoveAction);
            }
            Connections {
                target: frame.panes
                function onTabFlash(s, i) { if (s === bar.side) { bar.flashIndex = -1; bar.flashIndex = i; } }
            }
        }
    }

    function tabPinned(side, i) { return frame.panes.tabMenu(side, i).pinned === true; }

    // "放到这里以固定" (tabdrag.rs pin_zone): while an unpinned tab is dragged, under the start of its strip
    Rectangle {
        id: pinZone
        objectName: "pinZone"
        property int side: -1
        property bool over: false
        readonly property Item slot: side >= 0 ? split.slot(side) : null
        function hit(sceneX, sceneY) {
            const p = pinZone.mapFromItem(null, sceneX, sceneY);
            return visible && p.x >= 0 && p.y >= -Theme.space2 && p.x <= width && p.y <= height;
        }
        visible: !!slot && slot.visible
        z: 5
        x: slot ? slot.mapToItem(frame, 0, 0).x + Theme.space2 : 0
        y: slot ? slot.mapToItem(frame, 0, 0).y + Theme.space1 : 0
        width: Math.min(220, slot ? slot.width - 2 * Theme.space2 : 0)
        height: 32
        radius: Theme.radiusMd
        color: Theme.brandSoft
        border.width: 1
        border.color: over ? Theme.brand : Qt.rgba(Theme.brand.r, Theme.brand.g, Theme.brand.b, 0.5)
        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: Theme.space2
            spacing: Theme.space2
            Icon { name: "pin"; size: 14; color: Theme.brand; anchors.verticalCenter: parent.verticalCenter }
            Text { text: qsTr("放到这里以固定"); color: Theme.foreground; font.pixelSize: Theme.fontSmall; anchors.verticalCenter: parent.verticalCenter }
        }
    }

    Menu {
        id: tabMenu
        property int side: 0
        property int index: -1
        onTriggered: id => frame.runTabMenu(id, side, index)
    }

    // --- keys (WORKSPACE context in Arke: anywhere in the window) ---
    // Ctrl+T is go_to_folder's (commands.rs:225; Main.qml CommandKeys → newTabAsSet, palette_overlay.rs:57-77)
    Shortcut { enabled: frame.keysEnabled; sequences: ["Ctrl+W", "Ctrl+F4"]; onActivated: frame.panes.closeActive() }
    Shortcut { enabled: frame.keysEnabled; sequence: "Ctrl+Shift+T"; onActivated: frame.panes.reopenClosed() }
    Shortcut { enabled: frame.keysEnabled; sequences: ["Ctrl+Tab", "Ctrl+PgDown"]; onActivated: frame.panes.nextTab() }
    Shortcut { enabled: frame.keysEnabled; sequences: ["Ctrl+Shift+Tab", "Ctrl+Backtab", "Ctrl+PgUp"]; onActivated: frame.panes.prevTab() }
    Shortcut { enabled: frame.keysEnabled; sequence: "Ctrl+Shift+S"; onActivated: frame.panes.synced = !frame.panes.synced }
    Shortcut { enabled: frame.keysEnabled; sequence: "Ctrl+N"; onActivated: Picker.newWindow() }
    // compare_folders (commands.rs:290-295): with two sides
    Shortcut { enabled: frame.keysEnabled && frame.panes.split; sequence: "Ctrl+Shift+D"; onActivated: Picker.toggleCompare() }
    Repeater {
        model: 9
        delegate: Item {
            required property int index
            Shortcut { enabled: frame.keysEnabled; sequence: "Ctrl+" + (index + 1); onActivated: frame.panes.selectTab(index + 1) }
        }
    }
    // LIST context: with the file list's keys; without a split they fall through (commands.rs:653-666)
    Shortcut { enabled: frame.keysEnabled && frame.listFocused && frame.panes.split; sequence: "Alt+C"; onActivated: frame.copyOrMoveToPeer(false) }
    Shortcut { enabled: frame.keysEnabled && frame.listFocused && frame.panes.split; sequence: "Alt+M"; onActivated: frame.copyOrMoveToPeer(true) }
}
