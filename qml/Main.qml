// The picker window: places and folder tree on the left, the folder as a list or grid, an optional preview,
// and the name / filter / choices row with the accept button. Created once and kept hidden between requests.
// Browsing (hx-erabu without --portal) is the same window as a file manager: activating a file opens it with
// its default app (Picker.accept), the bottom row is a status line, Esc does not close
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

AppWindow {
    id: win
    property bool previewOn: false
    // the pane row's toggles only ask; the window's controllers answer (docs/arke-parity/pathbar-toolbar.md T-signals)
    signal previewToggleRequested()
    signal splitToggleRequested()
    signal newTabRequested(string path, bool activate)
    onPreviewToggleRequested: previewOn = !previewOn
    property string forcedTheme: ""
    readonly property var selectedPaths: {
        const v = view.item;
        if (!v)
            return [];
        return v.selection.map(i => Picker.files.get(i).path);
    }
    readonly property var currentEntry: view.item && view.item.currentIndex >= 0 ? Picker.files.get(view.item.currentIndex) : null

    function acceptNow() {
        if (Picker.mode === "save") {
            const target = Picker.savePath(Picker.currentName);
            if (target !== "" && Picker.exists(target) && !overwrite.visible) {
                overwrite.text = qsTr("“%1” 已经存在, 替换它吗?").arg(target.slice(target.lastIndexOf("/") + 1));
                overwrite.open();
                return;
            }
        }
        const r = Picker.accept(selectedPaths);
        if (r === "navigated" && view.item)
            view.item.forceActiveFocus();
    }
    // files let go on the view: into the folder row under them (i >= 0) or this folder
    function dropFiles(i, urls, action) {
        const paths = urls.map(u => decodeURIComponent(u.toString().replace(/^file:\/\//, ""))).filter(p => p.startsWith("/"));
        if (i < 0 && view.item && view.item.draggingOut)
            return; // our own files let go beside themselves
        const target = i >= 0 ? Picker.files.get(i).path : Picker.folder;
        fileUi.dropInto(paths, target); // Arke's drop policy (FileUi.qml)
    }
    function selectForShot(i) { if (view.item) view.item.select(i, 0); }
    // Space: Quick Look on the cursor's item (components/preview/QuickLookWindow.qml); inside an archive the file is
    // taken out to the cache first (Picker.archive.previewReady)
    function peekCurrent() {
        const e = currentEntry;
        if (!e)
            return;
        peek.focusBack = view.item;
        lookFollow();
        peek.open();
    }
    // Quick Look follows the cursor (preview.rs:446-477, follow_cursor)
    function lookFollow() {
        const e = currentEntry;
        if (!e) { peek.path = ""; return; }
        peek.fallback = e;
        if (Picker.archive.active && !e.isDir) Picker.archive.preview(e.path);
        else peek.path = e.path;
    }
    // what the preview pane and Quick Look ask of the window
    function previewAction(kind, path, isDir) {
        if (kind === "open") { if (isDir) Picker.navigate(path); else Picker.accept([path]); }
        else if (kind === "reveal") { Picker.navigate(path.slice(0, path.lastIndexOf("/")) || "/"); Picker.reveal(path.slice(path.lastIndexOf("/") + 1)); }
        else if (kind === "password") Picker.navigate(path);
        else FileActions.run(kind, fileUi.state([path]));
    }
    function openVault() { vaultDialog.open(); }
    // Arke's icon sizes (crates/app/src/explorer/icons.rs): Ctrl+wheel and pinch stops (LADDER, 170-184) and the tile
    // width of each named size (ANCHORS, 116-123, and crates/ui/src/theme.rs:662-695), widths between them interpolated
    // as IconSize::tile does (icons.rs:210-217)
    readonly property var iconLadder: [48, 56, 64, 76, 88, 104, 124, 144, 168, 192, 224, 256]
    readonly property var tileAnchors: [[48, 84], [64, 96], [88, 116], [192, 220], [256, 284]]
    function tileWidth(px) {
        let k = tileAnchors.findIndex(a => px <= a[0]);
        if (k <= 0)
            return k === 0 ? tileAnchors[0][1] : tileAnchors[tileAnchors.length - 1][1];
        const [a, wa] = tileAnchors[k - 1], [b, wb] = tileAnchors[k];
        const t = (px - a) / (b - a);
        return Math.round(wa * (1 - t) + wb * t);
    }
    // ZoomTarget::order (icons.rs:95-114): Details, List, then the icon ladder
    function zoomStep(larger) {
        const at = Picker.iconSize;
        if (Picker.view === "grid") {
            if (larger) {
                const next = iconLadder.find(s => s > at);
                if (next !== undefined) Picker.showIcons(next);
            } else {
                const prev = iconLadder.slice().reverse().find(s => s < at);
                if (prev !== undefined) Picker.showIcons(prev);
                else Picker.view = "flow";
            }
        } else if (Picker.view === "flow") {
            if (larger) Picker.showIcons(iconLadder[0]);
            else Picker.view = "list";
        } else if (larger) {
            Picker.view = "flow";
        }
    }
    // take_steps (icons.rs:62-71): whole steps out of the movement carried over, at most 16 at a time
    property real zoomCarry: 0
    function zoomBy(notches) {
        zoomCarry += notches;
        const whole = Math.max(-16, Math.min(16, Math.trunc(zoomCarry)));
        zoomCarry -= whole;
        for (let k = 0; k < Math.abs(whole); ++k)
            zoomStep(whole > 0);
    }
    // Ctrl+numpad plus (crates/app/src/explorer/header.rs:131-161): each column as wide as its label and the rows on screen
    // need; false where there are no columns to fit (the Icons view), so the key passes on as Arke's cx.propagate()
    function fitColumns() {
        const v = view.item;
        if (!v || Picker.view === "grid" || typeof v.fitAll !== "function")
            return false;
        v.fitAll(); // DetailsView (components/list): without rows on screen the columns stay as they are
        return true;
    }
    // the view keys are not for a name being edited or a text field (rename editor, filter, file name, path bar)
    readonly property bool viewKeys: !(view.item && view.item.renameIndex >= 0) && !titleRow.searchBox.typing && !nameField.activeFocus && !pathBar.editing
    function shotUi(kind) { fileUi.shot(kind); }
    function activate(index) {
        const e = Picker.files.get(index);
        if (e.isDir)
            Picker.navigate(e.path);
        else if (Picker.mode === "save") {
            Picker.currentName = e.name;
            acceptNow();
        } else if (view.item && view.item.isSelected(index))
            acceptNow();
        else
            Picker.accept([e.path]);
    }

    width: 1040
    height: 660
    minimumWidth: 640
    minimumHeight: 420
    visible: false
    readonly property string browseTitle: Picker.folder.startsWith("recent:") ? qsTr("最近")
        : Picker.folder === "/" ? "/" : Picker.folder.slice(Picker.folder.lastIndexOf("/") + 1)
    title: Picker.browsing ? browseTitle + " — HX-Erabu" : Picker.title
    // the title row holds the navigation and the search box (components/toolbar/TitleRow.qml); picking keeps its title
    titleText: Picker.browsing ? "" : Picker.title
    titleLeading: TitleRow {
        id: titleRow
        // the title bar's row (HX-UI TitleBar: leading, title text, window buttons) minus the three 32 px window
        // buttons and the row's 4 px gaps, so the search box never pushes them off
        width: Math.max(0, (parent && parent.parent ? parent.parent.width : win.width) - 3 * 32 - 6 * 4)
        height: 44
        search: searchCtl
        canBack: Picker.canBack
        canForward: Picker.canForward
        canRefresh: Picker.folder !== ""
        backHistory: (Picker.folder, Picker.history(true))
        forwardHistory: (Picker.folder, Picker.history(false))
        // the sidebar's button and Ctrl+B are one toggle: the sidebar to its column of icons and back (Arke rail.rs:242
        // `toggle_sidebar`, the button :438); the state is SidebarModel.railed, remembered
        sidebarShown: !Sidebar.railed
        onBackClicked: Picker.back()
        onForwardClicked: Picker.forward()
        onRefreshClicked: win.refresh()
        onHistoryPicked: (back, steps) => Picker.goHistory(back, steps)
        onSidebarToggled: places.toggleRail()
        searchBox.onToList: if (view.item) { view.item.forceActiveFocus(); if (view.item.currentIndex < 0 && Picker.files.count > 0) view.item.select(0, 0); }
        searchBox.onActivateFirst: if (!searchCtl.showingResults && Picker.files.count > 0) win.activate(0)
        searchBox.onEscaped: if (view.item) view.item.forceActiveFocus()
    }
    function refresh() { if (!Picker.archive.active) Picker.files.reload(); searchCtl.refresh(); }
    // the path bar, the search box and the pane row's state (C++; the components only draw them)
    PathBarModel {
        id: pathBar
        folder: Picker.folder
        showHidden: Picker.showHidden
        recent: Picker.recentLocations
        // typed with a trailing "/": Picker.navigateTyped goes into an archive by that name (path_edit.rs:224-229)
        onNavigateRequested: p => p.length > 1 && p.endsWith("/") ? Picker.navigateTyped(p) : Picker.navigate(p)
        onNotice: (text, kind) => win.toast(text, kind)
    }
    SearchController { id: searchCtl; folder: Picker.folder; showHidden: Picker.showHidden }
    Binding { target: Picker.files; property: "filterText"; value: searchCtl.filterText }
    PaneBarState {
        id: paneBarState
        folder: Picker.folder
        selectionCount: view.item ? view.item.selectionCount : 0
        searching: searchCtl.showingResults
        inArchive: Picker.archive.active
        clipboardHasFiles: FileActions.clipboardHasFiles
    }
    shadow: true
    color: "transparent"
    // the mode, accent and type come from Look (qml/Look.qml), which hands HX-UI's Theme the same
    Component.onCompleted: Look.systemDark = Picker.systemDark
    onForcedThemeChanged: Look.themeMode = forcedTheme

    onClosing: close => { if (Picker.active) Picker.reject(); }

    Shortcut { sequences: [StandardKey.Cancel]; enabled: Picker.active && !Picker.browsing && !pathBar.editing && !titleRow.searchBox.typing; onActivated: Picker.reject() }
    // keys as Arke binds them (crates/app/src/commands.rs): focus_path_bar Ctrl+L / Alt+D, refresh F5 / Ctrl+R, the views
    // Ctrl+Shift+6 and Ctrl+Shift+1-4 (commands.rs:548-582; shifted digits arrive as their symbols on some layouts, so both
    // spellings; not while a name is being edited or a text field has the keys); the
    // Browser Back / Forward keys and the mouse side buttons are Picker's (fix/mouse-nav), not Shortcuts here
    Shortcut { sequences: ["Ctrl+L", "Alt+D"]; onActivated: pathBar.edit() }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: win.refresh() }
    Shortcut { sequence: "Ctrl+H"; onActivated: Picker.showHidden = !Picker.showHidden }
    // the search box (commands.rs:397-437): Ctrl+F this folder (back to it when already searching wider), Ctrl+Shift+F
    // the subfolders, Alt+S one or the other. Ctrl+B (commands.rs:297) is SidebarPane's own Shortcut on Sidebar.railed
    Shortcut { sequence: "Ctrl+F"; onActivated: { searchCtl.focusFilter(titleRow.searchBox.typing); titleRow.searchBox.focusField(); } }
    Shortcut { sequence: "Ctrl+Shift+F"; onActivated: { searchCtl.focusSearch(); titleRow.searchBox.focusField(); } }
    Shortcut { sequence: "Alt+S"; enabled: Picker.browsing; onActivated: { searchCtl.toggleMode(); titleRow.searchBox.focusField(); } }
    // F6 / Shift+F6: list, sidebar, path bar, the pane row, search (commands.rs:303-312; components/toolbar/RegionFocus.qml)
    RegionFocus { id: regions; paneState: paneBarState; list: view.item; sidebar: places; sidebarShown: !Sidebar.railed
                  paneRow: paneRow; pathModel: pathBar; searchBox: titleRow.searchBox }
    Shortcut { sequence: "F6"; onActivated: regions.step(true, win.activeFocusItem) }
    Shortcut { sequence: "Shift+F6"; onActivated: regions.step(false, win.activeFocusItem) }
    Shortcut { sequence: "Alt+Up"; enabled: !titleRow.searchBox.typing && !nameField.activeFocus && !pathBar.editing; onActivated: Picker.up() }
    // Backspace goes up only from the files, as Arke's FileList binding
    Shortcut { sequence: "Backspace"; enabled: !!view.item && view.item.activeFocus && view.item.renameIndex < 0; onActivated: Picker.up() }
    Shortcut { sequence: "Alt+Left"; onActivated: Picker.back() }
    Shortcut { sequence: "Alt+Right"; onActivated: Picker.forward() }
    Shortcut { sequences: ["Ctrl+Shift+6", "Ctrl+^"]; enabled: win.viewKeys; onActivated: Picker.view = "list" }
    // the List view (commands.rs:584-589 view_list)
    Shortcut { sequences: ["Ctrl+Shift+5", "Ctrl+%"]; enabled: win.viewKeys; onActivated: Picker.view = "flow" }
    Shortcut { sequences: ["Ctrl+Shift+1", "Ctrl+!"]; enabled: win.viewKeys; onActivated: Picker.showIcons(192) }
    Shortcut { sequences: ["Ctrl+Shift+2", "Ctrl+@"]; enabled: win.viewKeys; onActivated: Picker.showIcons(88) }
    Shortcut { sequences: ["Ctrl+Shift+3", "Ctrl+#"]; enabled: win.viewKeys; onActivated: Picker.showIcons(64) }
    Shortcut { sequences: ["Ctrl+Shift+4", "Ctrl+$"]; enabled: win.viewKeys; onActivated: Picker.showIcons(48) }
    Shortcut { sequence: "F3"; onActivated: win.previewToggleRequested() }

    Connections {
        target: Picker
        function onActiveChanged() {
            if (!Picker.active)
                return;
            searchCtl.reset();
            if (Picker.mode === "save") { nameField.forceActiveFocus(); nameField.selectBase(); }
            else if (view.item) view.item.forceActiveFocus();
        }
        function onFolderChanged() { places.revealFolder(); }
        function onReveal(name) { pendingReveal.name = name; pendingReveal.tryNow(); }
    }
    // the pane's archive (qml/components/archive)
    ArchivePane {
        browser: Picker.archive
        // an archived file taken out for Quick Look: show it while it is still the cursor's item
        onPreviewReady: (path, localFile) => {
            if (win.currentEntry && win.currentEntry.path === path)
                peek.path = localFile;
        }
        onNotice: text => win.toast(text, "error")
        onTold: text => win.toast(text, "info", 6000)
        onChooseDestination: (archive, selected) => destDialog.ask(archive, selected)
    }
    QtObject {
        id: pendingReveal
        property string name: ""
        function tryNow() {
            if (name === "" || !view.item) return;
            const i = Picker.files.indexOfName(name);
            if (i < 0) return;
            view.item.select(i, 0);
            view.item.positionViewAtIndex(i, ListView.Contain);
            name = "";
        }
    }
    Connections { target: Picker.files; function onListed() { pendingReveal.tryNow(); } }
    KeepSelection { id: keep; view: view.item; model: Picker.files }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PaneRow {
            id: paneRow
            Layout.fillWidth: true
            paneState: paneBarState
            pathModel: pathBar
            thisPc: Sidebar.thisPc
            network: Sidebar.network
            resultsTag: searchCtl.resultsTag
            sortKey: Picker.files.sortKey
            ascending: Picker.files.ascending
            view: Picker.view
            iconSize: Picker.iconSize
            showHidden: Picker.showHidden
            previewShown: win.previewOn
            onUpClicked: Picker.up()
            onActionClicked: (id, mods) => {
                if (id === "paste") FileActions.paste(Picker.folder);
                else if (id === "newFolder") FileActions.create(Picker.folder, true);
                else if (id === "delete") fileUi.run(mods & Qt.ShiftModifier ? "delete" : "trash");
                else fileUi.run(id);
            }
            onSortPicked: (key, asc) => Picker.sortBy(key, asc)
            onViewPicked: (v, size) => { if (v === "grid") Picker.showIcons(size); else Picker.view = "list"; }
            onShowHiddenToggled: Picker.showHidden = !Picker.showHidden
            onPreviewToggleRequested: win.previewToggleRequested()
            onSplitToggleRequested: win.splitToggleRequested()
            onMoreRequested: (x, y) => fileUi.popupPaths(fileUi.paths(), x, y)
            onEscaped: if (view.item) view.item.forceActiveFocus()
            pathBox.onNewTabRequested: (p, activate) => win.newTabRequested(p, activate)
            pathBox.onFolderMenuRequested: (p, x, y) => fileUi.popupPaths([p], x, y)
            pathBox.onFilesDropped: (p, urls, action) => FileActions.transfer(urls.map(u => decodeURIComponent(u.toString().replace(/^file:\/\//, ""))), p, action === Qt.MoveAction)
            pathBox.onClearRecentRequested: Picker.clearRecentLocations()
            pathBox.onDone: if (view.item) view.item.forceActiveFocus()
            PaneExtras {
                onVaultRequested: win.openVault()
                onSettingsRequested: fileUi.editCommands()
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // the left column (qml/components/sidebar, docs/arke-parity/sidebar.md)
            SidebarPane {
                id: places
                onTrashRequested: fileUi.openTrash()
                Layout.preferredWidth: implicitWidth
                Layout.fillHeight: true
                sidebar: Sidebar
                picker: Picker
                actions: FileActions
                // drops go through Arke's drop policy as on the file list (FileUi.dropInto, FileActions.dropDecision)
                dropPolicy: FileActions
                dropInto: (list, target, kind) => fileUi.dropInto(list, target, kind)
                folderIcon: (name, expanded) => Picker.folderIcon(name, expanded)
                onHomeRequested: Picker.navigate("recent:///")
                onLeaveRequested: if (view.item) view.item.forceActiveFocus()
            }
            Rectangle { Layout.fillHeight: true; width: 1; color: Theme.border }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Loader {
                    id: view
                    anchors.fill: parent
                    anchors.bottomMargin: statusBar.visible ? statusBar.height : 0
                    visible: !searchCtl.showingResults
                    anchors.margins: Picker.view === "grid" ? Theme.space2 : 0
                    sourceComponent: Picker.view === "grid" ? gridView : Picker.view === "flow" ? flowView : listView
                    onLoaded: pendingReveal.tryNow()
                    // file keys the view leaves unhandled (Ctrl+C / X / V, Delete, Alt+Enter ...); Esc as Arke's escape
                    // (selection.rs:584-611): Quick Look closes itself, then the filter is cleared, then the selection
                    Keys.onPressed: e => {
                        // the keys the rename editor leaves are not file keys: Ctrl+D must not trash the file being renamed
                        if (item && item.renameIndex >= 0) {
                            e.accepted = false;
                            return;
                        }
                        if (e.key === Qt.Key_Escape && e.modifiers === Qt.NoModifier && item) {
                            if (searchCtl.text !== "") searchCtl.reset();
                            else item.clearSelection();
                            e.accepted = true;
                        } else if (e.key === Qt.Key_Plus && (e.modifiers & Qt.ControlModifier) && !(e.modifiers & Qt.AltModifier)) {
                            // Arke's fit_columns "ctrl-+" (commands.rs:598-605): the numpad key and Ctrl+Shift+= both give "+"
                            e.accepted = win.fitColumns();
                        } else {
                            e.accepted = fileUi.key(e);
                        }
                    }
                }
                EmptyFolder {
                    anchors.centerIn: view
                    visible: Picker.files.count === 0 && !Picker.files.loading && !searchCtl.showingResults
                    fillable: Picker.browsing && Picker.files.error === "" && searchCtl.text === "" && !Picker.folder.startsWith("recent:") && !Picker.archive.active
                    iconName: Picker.files.error !== "" ? "circle-alert" : (searchCtl.text !== "" ? "search" : "folder-open")
                    title: Picker.files.error === "denied" ? qsTr("没有权限读取这个文件夹")
                         : Picker.files.error === "not-found" ? qsTr("文件夹不存在")
                         : Picker.files.error === "not-archive" ? qsTr("这不是能打开的压缩包")
                         : Picker.files.error !== "" ? Picker.files.error
                         : searchCtl.text !== "" ? qsTr("没有匹配 “%1” 的文件").arg(searchCtl.text)
                         : Picker.archive.emptyText !== "" ? Picker.archive.emptyText : qsTr("此文件夹为空")
                    text: Picker.files.hiddenCount > 0 && !Picker.showHidden ? qsTr("%1 个隐藏项, Ctrl+H 显示").arg(Picker.files.hiddenCount) : ""
                }
                StatusBar {
                    id: statusBar
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    visible: Picker.browsing
                    status: ListStatus {
                        model: Picker.files
                        rows: view.item ? view.item.selection : []
                    }
                }
                FileUi {
                    id: fileUi
                    anchors.fill: parent
                    view: view.item
                    activate: i => win.activate(i)
                }
                SearchResults {
                    // a subfolder search's results in place of the folder (components/toolbar/SearchResults.qml)
                    anchors.fill: parent
                    visible: searchCtl.showingResults
                    search: searchCtl
                    onActivated: (p, isDir) => { if (isDir) Picker.navigate(p); else Picker.accept([p]); }
                    onContextRequested: (p, x, y) => fileUi.popupPaths([p], x, y)
                }
                FixedArchiveDrop { anchors.fill: parent; enabled: Picker.archive.active && !Picker.archive.changeable }
                DropArea {
                    anchors.fill: parent
                    enabled: (!view.item || !view.item.acceptDrops) && !(Picker.archive.active && !Picker.archive.changeable)
                    keys: ["text/uri-list"]
                    onDropped: drop => {
                        if (!drop.hasUrls) return;
                        const p = decodeURIComponent(drop.urls[0].toString().replace(/^file:\/\//, ""));
                        Picker.navigate(p);
                        drop.accept(Qt.CopyAction);
                    }
                }
            }

            PreviewPane {
                visible: win.previewOn
                Layout.preferredWidth: 280
                Layout.fillHeight: true
                // preview.rs:446-477 preview_target: the cursor's item while it is selected, else the only selected one
                path: {
                    const v = view.item, e = win.currentEntry, sel = win.selectedPaths;
                    if (e && v && sel.includes(e.path))
                        return e.path;
                    return sel.length === 1 ? sel[0] : "";
                }
                selection: win.selectedPaths
                fallback: win.currentEntry || ({})
                showHidden: Picker.showHidden
                onOpenRequested: (p, isDir) => win.previewAction("open", p, isDir)
                onOpenWithRequested: p => win.previewAction("openWith/other", p)
                onCopyPathRequested: p => win.previewAction("copyPath", p)
                onPropertiesRequested: p => win.previewAction("properties", p)
                onRevealRequested: p => win.previewAction("reveal", p)
                onPasswordRequested: p => win.previewAction("password", p)
            }
        }

        Rectangle { visible: tasks.visible; Layout.fillWidth: true; height: 1; color: Theme.border }
        TaskPanel {
            id: tasks
            visible: Picker.browsing && ArchiveTasks.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space2
            Layout.rightMargin: Theme.space2
            model: ArchiveTasks
            summary: ArchiveTasks.summary
            overallProgress: ArchiveTasks.running > 0 ? ArchiveTasks.overallProgress : -1
            maxListHeight: 180
            onPauseRequested: i => ArchiveTasks.pause(i)
            onResumeRequested: i => ArchiveTasks.resume(i)
            onCancelRequested: i => ArchiveTasks.cancel(i)
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

        BottomBar {
            id: bottom
            Layout.fillWidth: true
            nameField: nameField
            selectionCount: view.item ? view.item.selectionCount : 0
            onAccepted: win.acceptNow()
            TextField {
                id: nameField
                visible: Picker.mode === "save"
                Layout.fillWidth: true
                size: "sm"
                placeholderText: qsTr("文件名")
                text: Picker.currentName
                onTextEdited: Picker.currentName = text
                Keys.onReturnPressed: win.acceptNow()
                Keys.onEnterPressed: win.acceptNow()
                function selectBase() {
                    const dot = text.lastIndexOf(".");
                    select(0, dot > 0 ? dot : text.length);
                }
            }
        }
    }

    Component {
        id: listView
        DetailsView {
            model: Picker.files
            columnSet: Picker.columns
            iconRole: "icon"
            nameRole: "name"
            dimRole: "dim"
            sortKey: Picker.files.sortKey
            ascending: Picker.files.ascending
            grouped: Picker.grouped
            onGroupByRequested: on => Picker.grouped = on
            multiSelect: Picker.multiple
            spaceSelects: !Picker.browsing
            Keys.onSpacePressed: event => { if (Picker.browsing) win.peekCurrent(); else event.accepted = false; }
            dragData: rows => ({ "text/uri-list": rows.map(i => Picker.files.get(i).url.toString()).join("\r\n") })
            // the header already picked the direction (DetailsHeader.startsAscending, sort.rs:53-57; a click on the
            // sorted column flips it)
            onSortRequested: (key, asc) => Picker.sortBy(key, asc)
            onActivated: i => win.activate(i)
            renamable: !Picker.folder.startsWith("recent:") && (!Picker.archive.active || Picker.archive.changeable)
            folderRole: "isDir"
            typeAheadRole: "name"
            onContextRequested: (i, x, y) => fileUi.popup(i, x, y)
            onRenameCommitted: (i, text) => FileActions.rename(Picker.files.get(i).path, text)
            acceptDrops: !Picker.folder.startsWith("recent:") && (!Picker.archive.active || Picker.archive.changeable)
            onDropOnIndex: (i, urls, action) => win.dropFiles(i, urls, action)
            onCurrentIndexChanged: if (!keep.moving && Picker.mode === "save" && currentIndex >= 0 && !Picker.files.get(currentIndex).isDir) Picker.currentName = Picker.files.get(currentIndex).name
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                target: null
                // wheel_notches (icons.rs:46-51): a notch is 120 eighths of a degree, a touchpad's 48 px one step
                onWheel: ev => win.zoomBy(ev.pixelDelta.y !== 0 && ev.angleDelta.y === 0 ? ev.pixelDelta.y / 48 : ev.angleDelta.y / 120)
            }
            PinchHandler {
                target: null
                property real last: 1
                onActiveChanged: last = 1
                // PINCH_PER_STEP (icons.rs:36-38): 20 % of scale is one step
                onActiveScaleChanged: { win.zoomBy((activeScale - last) / 0.2); last = activeScale; }
            }
        }
    }
    Component {
        id: gridView
        IconView {
            model: Picker.files
            sourceRole: "source"
            titleRole: "name"
            compactRole: "compact"
            // the tile's width at this folder's icon size, as Arke's grid lays out its columns
            cellSize: win.tileWidth(Picker.iconSize) - spacing
            aspect: 1
            fillMode: Image.PreserveAspectFit
            multiSelect: Picker.multiple
            spaceSelects: !Picker.browsing
            Keys.onSpacePressed: event => { if (Picker.browsing) win.peekCurrent(); else event.accepted = false; }
            onActivated: i => win.activate(i)
            renamable: !Picker.folder.startsWith("recent:") && (!Picker.archive.active || Picker.archive.changeable)
            folderRole: "isDir"
            typeAheadRole: "name"
            onContextRequested: (i, x, y) => fileUi.popup(i, x, y)
            onRenameCommitted: (i, text) => FileActions.rename(Picker.files.get(i).path, text)
            acceptDrops: !Picker.folder.startsWith("recent:") && (!Picker.archive.active || Picker.archive.changeable)
            onDropOnIndex: (i, urls, action) => win.dropFiles(i, urls, action)
            onCurrentIndexChanged: if (!keep.moving && Picker.mode === "save" && currentIndex >= 0 && !Picker.files.get(currentIndex).isDir) Picker.currentName = Picker.files.get(currentIndex).name
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                target: null
                // wheel_notches (icons.rs:46-51): a notch is 120 eighths of a degree, a touchpad's 48 px one step
                onWheel: ev => win.zoomBy(ev.pixelDelta.y !== 0 && ev.angleDelta.y === 0 ? ev.pixelDelta.y / 48 : ev.angleDelta.y / 120)
            }
            PinchHandler {
                target: null
                property real last: 1
                onActiveChanged: last = 1
                // PINCH_PER_STEP (icons.rs:36-38): 20 % of scale is one step
                onActiveScaleChanged: { win.zoomBy((activeScale - last) / 0.2); last = activeScale; }
            }
        }
    }

    Component {
        id: flowView
        FlowView {
            model: Picker.files
            iconRole: "icon"
            nameRole: "name"
            dimRole: "dim"
            multiSelect: Picker.multiple
            spaceSelects: !Picker.browsing
            Keys.onSpacePressed: event => { if (Picker.browsing) win.peekCurrent(); else event.accepted = false; }
            onActivated: i => win.activate(i)
            onContextRequested: (i, x, y) => fileUi.popup(i, x, y)
            dragData: rows => ({ "text/uri-list": rows.map(i => Picker.files.get(i).url.toString()).join("\r\n") })
            acceptDrops: !Picker.folder.startsWith("recent:") && !Picker.archive.active
            onDropOnIndex: (i, urls, action) => win.dropFiles(i, urls, action)
            onCurrentIndexChanged: if (!keep.moving && Picker.mode === "save" && currentIndex >= 0 && !Picker.files.get(currentIndex).isDir) Picker.currentName = Picker.files.get(currentIndex).name
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                target: null
                onWheel: ev => win.zoomBy(ev.pixelDelta.y !== 0 && ev.angleDelta.y === 0 ? ev.pixelDelta.y / 48 : ev.angleDelta.y / 120)
            }
        }
    }

    ConfirmDialog {
        id: overwrite
        title: qsTr("替换文件?")
        confirmText: qsTr("替换")
        danger: true
        onAccepted: Picker.accept([])
    }

    QuickLookWindow {
        id: peek
        index: view.item ? view.item.currentIndex : -1
        count: Picker.files.count
        sideBySide: Picker.view === "grid"
        onStepRequested: d => {
            const v = view.item;
            if (!v) return;
            const i = Math.max(0, Math.min(Picker.files.count - 1, v.currentIndex + d));
            v.select(i, 0);
            v.positionViewAtIndex(i, ListView.Contain);
        }
        onJumpRequested: where => {
            const v = view.item;
            if (!v || Picker.files.count === 0) return;
            const page = Math.max(1, Math.floor(v.height / (v.rowHeight || 28)) - 1);
            const i = where === "home" ? 0 : where === "end" ? Picker.files.count - 1
                    : Math.max(0, Math.min(Picker.files.count - 1, v.currentIndex + (where === "pageDown" ? page : -page)));
            v.select(i, 0);
            v.positionViewAtIndex(i, ListView.Contain);
        }
        onOpenRequested: (p, isDir) => { const e = win.currentEntry; win.previewAction("open", e ? e.path : p, isDir); }
        onOpenWithRequested: p => { const e = win.currentEntry; win.previewAction("openWith/other", e ? e.path : p); }
        onRevealRequested: p => win.previewAction("reveal", p)
        onPasswordRequested: p => win.previewAction("password", p)
    }
    Connections {
        target: view.item
        ignoreUnknownSignals: true
        function onCurrentIndexChanged() { if (peek.opened) win.lookFollow(); }
    }

    ArchiveAskDialog { id: askDialog; browser: Picker.archive; tasks: ArchiveTasks }
    ExtractToDialog { id: destDialog; browser: Picker.archive; folder: Picker.folder }

    VaultDialog { id: vaultDialog }
}
