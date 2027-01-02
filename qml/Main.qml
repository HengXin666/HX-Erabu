// The picker window: places and folder tree on the left, the folder as a list or grid, an optional preview,
// and the name / filter / choices row with the accept button. Created once and kept hidden between requests.
// Browsing (hx-erabu without --portal) is the same window as a file manager: activating a file opens it with
// its default app (Picker.accept), the bottom row is a status line, Esc does not close
import QtQuick
import QtQuick.Layouts
import QtQml.Models
import HxUi
import HxErabu

AppWindow {
    id: win
    // the preview pane's switch is the window skeleton's (PanesController, kept in the session; WindowFrame answers
    // previewToggleRequested)
    readonly property bool previewOn: Picker.panes.previewOn
    // the sidebar's places for Home and the palette (#73: they are Sidebar's since #61, Picker's were undefined):
    // the tiles as the sidebar shows them, then the other favorites by folder name
    readonly property var favoritePlaces: {
        const tiles = Sidebar.tiles || [];
        const seen = tiles.map(t => t.path);
        const rest = (Sidebar.favoritePaths || []).filter(p => seen.indexOf(p) < 0)
            .map(p => ({ path: p, label: p.substring(p.lastIndexOf("/") + 1) || p, icon: "folder" }));
        return tiles.concat(rest);
    }
    // the pane row's toggles only ask; the window's controllers answer (docs/arke-parity/pathbar-toolbar.md T-signals):
    // WindowFrame (components/window) answers all three
    signal previewToggleRequested()
    signal splitToggleRequested()
    signal newTabRequested(string path, bool activate)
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
    // files let go on a side's view (SideView.filesDropped): into the folder row under them or its folder, by Arke's
    // drop policy (FileUi.dropInto reads the keys held)
    function dropFiles(target, paths, move) { fileUi.dropInto(paths, target); }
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
    readonly property bool viewKeys: !(view.item && view.item.renameIndex >= 0) && !searchTyping && !nameField.activeFocus && !pathBar.editing
    // --shot: the file list's own popups (FileUi.shot), or Home, Settings, the palette and the welcome page over it
    function shotUi(kind) {
        if (kind === "home-keys") kind = "home"; // then the arrow keys Shooter sends
        if (kind === "home" || kind === "settings") win.page = kind;
        else if (kind === "palette") palette.open(true);
        else if (kind === "welcome") welcome.open();
        else if (kind === "settings-use" || kind === "start") {} // Shooter clicks through the window itself (#69)
        else if (kind === "close") { win.page = ""; palette.close(); welcome.close(); fileUi.shot(kind); }
        else fileUi.shot(kind);
        return kind === "home" || kind === "settings" ? win.page === kind : kind === "palette" ? palette.visible
            : kind === "welcome" ? welcome.visible : true;
    }
    // "选择" on the comparison chip (saved.rs select_differences): the marked items on both sides
    function selectDifferences() { view.sides.forEach(v => { if (v) v.selectMarked(); }); }
    // keys a side's view leaves unhandled: Esc as Arke's escape (selection.rs:584-611; Quick Look closes itself, then the
    // filter is cleared, then the selection), Ctrl+numpad plus fits the columns, the rest are file keys (FileUi)
    function sideKey(e) {
        const v = view.item;
        if (e.key === Qt.Key_Escape && e.modifiers === Qt.NoModifier && v) {
            if (searchCtl.text !== "") searchCtl.reset();
            else v.clearSelection();
            return true;
        }
        // Arke's fit_columns "ctrl-+" (commands.rs:598-605): the numpad key and Ctrl+Shift+= both give "+"
        if (e.key === Qt.Key_Plus && (e.modifiers & Qt.ControlModifier) && !(e.modifiers & Qt.AltModifier))
            return win.fitColumns();
        return fileUi.key(e);
    }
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
    // the window draws its own title row on the frame's colour, as the sidebar's (TitleBar in `shell` below)
    showTitleBar: false

    // ---- each side's pane row (SideRow: its own path bar, search and buttons); the side in use's is `paneRow` ----
    readonly property int usedSide: Picker.panes.split && Picker.panes.activeSide === 1 ? 1 : 0
    readonly property Item paneRow: frame.rowOf(usedSide)
    readonly property var pathBar: paneRow ? paneRow.pathModel : idlePath
    readonly property var searchCtl: paneRow ? paneRow.search : idleSearch
    readonly property var paneBarState: paneRow ? paneRow.paneState : idleState
    // the search box: the side in use's path box with the tabs in the title bar, else the title row's
    readonly property Item searchBox: frame.tabsInTitle ? (paneRow ? paneRow.searchBox : null) : titleRow.searchBox
    readonly property bool searchTyping: !!searchBox && searchBox.typing
    readonly property Item listItem: view.item
    readonly property var sideViews: view.sides
    function focusSearchBox() {
        if (frame.tabsInTitle) { if (paneRow) paneRow.openSearch(); }
        else titleRow.searchBox.focusField();
    }
    // stand-ins before a side's row is made
    PathBarModel { id: idlePath }
    SearchController { id: idleSearch }
    PaneBarState { id: idleState }

    // a side's row (qml/SideRow.qml) with what its buttons do
    Component {
        id: sideRowComponent
        // (SideRow's own `view`, the view mode, hides Main's `view` in here: win.listItem / win.sideViews instead)
        SideRow {
            id: sideRowItem
            list: win.sideViews[side] ? win.sideViews[side].item : null
            previewShown: win.previewOn
            searchInPath: frame.tabsInTitle
            onUpClicked: Picker.up()
            onActionClicked: (id, mods) => {
                if (id === "paste") FileActions.paste(Picker.folder);
                else if (id === "newFolder") FileActions.create(Picker.folder, true);
                else if (id === "delete") fileUi.run(mods & Qt.ShiftModifier ? "delete" : "trash");
                else fileUi.run(id);
            }
            onSortPicked: (key, asc) => Picker.sortBy(key, asc)
            onViewPicked: (v, size) => { if (v === "grid") Picker.showIcons(size); else Picker.view = "list"; }
            onShowHiddenToggled: Prefs.show_hidden = !Picker.showHidden
            onPreviewToggleRequested: win.previewToggleRequested()
            onSplitToggleRequested: win.splitToggleRequested()
            // a folder (or two) let go on the split toggle opens beside (context_bar.rs:423-434 DropTarget::Split)
            onSplitDropped: paths => Picker.openBeside(paths)
            onMoreRequested: (x, y) => fileUi.popupPaths(fileUi.paths(), x, y)
            onEscaped: if (win.listItem) win.listItem.forceActiveFocus()
            onSearchClosed: if (win.listItem) win.listItem.forceActiveFocus()
            pathBox.onNewTabRequested: (p, activate) => win.newTabRequested(p, activate)
            pathBox.onFolderMenuRequested: (p, x, y) => fileUi.popupPaths([p], x, y)
            pathBox.onFilesDropped: (p, urls, action) => FileActions.transfer(urls.map(u => decodeURIComponent(u.toString().replace(/^file:\/\//, ""))), p, action === Qt.MoveAction)
            pathBox.onClearRecentRequested: Picker.clearRecentLocations()
            pathBox.onDone: if (win.listItem) win.listItem.forceActiveFocus()
            onNotice: (text, kind) => win.toast(text, kind)
            searchBox.onToList: win.searchToList()
            searchBox.onActivateFirst: if (!sideRowItem.searchCtl.showingResults && Picker.files.count > 0) win.activate(0)
            searchBox.onEscaped: if (win.listItem) win.listItem.forceActiveFocus()
            // the two sides' sync and compare toggles, the compare chip and HX-Erabu's own buttons: one set, on the
            // side in use's row (components/window/SplitTools.qml, components/toolbar/PaneExtras.qml)
            SplitTools { visible: sideRowItem.inUse; onSelectDifferencesRequested: win.selectDifferences() }
            PaneExtras {
                visible: sideRowItem.inUse
                onVaultRequested: win.openVault()
            }
        }
    }
    function searchToList() {
        if (view.item) {
            view.item.forceActiveFocus();
            if (view.item.currentIndex < 0 && Picker.files.count > 0) view.item.select(0, 0);
        }
    }

    // the title row: the navigation group, then the tabs (with the tabs in the title bar) or the search box
    // (components/toolbar/TitleRow.qml)
    Component {
        id: titleTabsComponent
        TitleTabs {
            strip: frame.tabStrip
            split: Picker.panes.split
            twoDrawn: frame.twoDrawn
            activeSide: Picker.panes.activeSide
            leftWidth: frame.leftWidth
        }
    }
    function refresh() { if (!Picker.archive.active) Picker.files.reload(); searchCtl.refresh(); }
    // the path bar, the search box and the pane row's state are each side's own (qml/SideRow.qml)
    shadow: true
    color: "transparent"
    // the mode, accent and type come from Look (qml/Look.qml), which hands HX-UI's Theme the same
    Component.onCompleted: Look.systemDark = Picker.systemDark
    // "" the files | "home" | "settings": Home and Settings are pages over the file list (home.rs, settings_panel.rs);
    // going to a folder leaves them
    property string page: ""
    // Settings › Appearance and the two view switches are the user's settings (settings.json via Prefs)
    Binding { target: Look; property: "themeMode"; value: win.forcedTheme !== "" ? win.forcedTheme : Prefs.theme }
    Binding { target: Look; property: "accent"; value: Prefs.accent }
    Binding { target: Look; property: "tint"; value: Prefs.tint }
    Binding { target: Look; property: "darkStyle"; value: Prefs.dark_shade }
    Binding { target: Look; property: "density"; value: Prefs.density }
    Binding { target: Look; property: "uiScale"; value: Prefs.ui_scale }
    Binding { target: Look; property: "textSize"; value: Prefs.text_size || 0 }
    Binding { target: Look; property: "fontFamily"; value: Prefs.font || "" }
    Binding { target: Look; property: "fontWeight"; value: Prefs.font_weight }
    Binding { target: Look; property: "backdrop"; value: Prefs.background_image || "" }
    Binding { target: Look; property: "backdropOpacity"; value: Prefs.background_opacity }
    Binding { target: Picker; property: "showHidden"; value: !!Prefs.show_hidden }
    // the preview pane's switch is the window's (PanesController, kept in the session); Settings' preview_pane row and
    // it follow each other
    Connections { target: Picker.panes; function onPreviewOnChanged() { Prefs.preview_pane = Picker.panes.previewOn; } }
    Connections { target: Prefs; function onAnyChanged() { if (Picker.panes.previewOn !== !!Prefs.preview_pane) Picker.panes.previewOn = !!Prefs.preview_pane; } }

    onClosing: close => { win.keepPlace(); if (Picker.active) Picker.reject(); }
    // window_place.rs: the browse window opens at the size (and, where the system lets it, the place) it had, never
    // larger than the screen, maximized again if it was; what it has now is kept for the session
    function keepPlace() {
        if (!Picker.browsing || !visible)
            return;
        const max = visibility === Window.Maximized;
        const old = Picker.windowPlace;
        Picker.windowPlace = max ? Object.assign({}, old, { maximized: true })
                                 : { x: x, y: y, width: width, height: height, maximized: false };
    }
    function applyPlace() {
        const p = Picker.windowPlace;
        if (!Picker.browsing || !p || !p.width)
            return;
        const sw = Screen.desktopAvailableWidth, sh = Screen.desktopAvailableHeight;
        width = Math.max(minimumWidth, Math.min(p.width, sw > 0 ? sw : p.width));
        height = Math.max(minimumHeight, Math.min(p.height, sh > 0 ? sh : p.height));
        if (p.x !== undefined && sw > 0 && p.x >= 0 && p.y >= 0 && p.x + 80 < sw && p.y + 80 < sh) {
            x = p.x;
            y = p.y;
        }
        if (p.maximized)
            showMaximized();
    }
    onWidthChanged: Qt.callLater(keepPlace)
    onHeightChanged: Qt.callLater(keepPlace)
    onVisibilityChanged: Qt.callLater(keepPlace)

    Shortcut { sequences: [StandardKey.Cancel]; enabled: Picker.active && !Picker.browsing && !pathBar.editing && !win.searchTyping; onActivated: Picker.reject() }
    // keys as Arke binds them (crates/app/src/commands.rs): focus_path_bar Ctrl+L / Alt+D, refresh F5 / Ctrl+R, the views
    // Ctrl+Shift+6 and Ctrl+Shift+1-4 (commands.rs:548-582; shifted digits arrive as their symbols on some layouts, so both
    // spellings; not while a name is being edited or a text field has the keys); the
    // Browser Back / Forward keys and the mouse side buttons are Picker's (fix/mouse-nav), not Shortcuts here
    // the commands' keys (Settings › Keyboard shortcuts can change them) with the conditions they had here; every key the
    // command list names is bound here and only here (Ctrl+L/Alt+D, F5/Ctrl+R, Ctrl+H, Ctrl+F, Ctrl+Shift+F, Alt+S, Ctrl+B,
    // F6/Shift+F6, Alt+Up/Left/Right, Ctrl+Shift+1-6 and their symbols)
    CommandKeys {
        id: commandKeys
        suspended: palette.visible
        handlers: ({
            command_palette: () => win.openPalette(true),
            // Ctrl+T: as "When you open a new tab" says (palette_overlay.rs:57-77 open_palette); the window's tabs
            // (components/window) keep their other keys
            go_to_folder: { run: () => win.newTabAsSet(), enabled: () => frame.keysEnabled || !Picker.browsing },
            new_tab: { run: () => Picker.panes.newTab(), enabled: () => frame.keysEnabled },
            open_settings: () => win.page = win.page === "settings" ? "" : "settings",
            go_home: () => win.page = "home",
            focus_path_bar: () => pathBar.edit(),
            refresh: () => win.refresh(),
            toggle_hidden: () => Prefs.show_hidden = !Prefs.show_hidden,
            // the search box (commands.rs:397-437): Ctrl+F this folder (back to it when already searching wider),
            // Ctrl+Shift+F the subfolders, Alt+S one or the other
            focus_filter: () => { searchCtl.focusFilter(win.searchTyping); win.focusSearchBox(); },
            focus_search: () => { searchCtl.focusSearch(); win.focusSearchBox(); },
            toggle_search_mode: { run: () => { searchCtl.toggleMode(); win.focusSearchBox(); }, enabled: () => Picker.browsing },
            // Ctrl+B the sidebar (commands.rs:297); F6 / Shift+F6: list, sidebar, path bar, the pane row, search
            // (commands.rs:303-312; components/toolbar/RegionFocus.qml)
            toggle_sidebar: () => places.toggleRail(),
            focus_next_region: () => regions.step(true, win.activeFocusItem),
            focus_prev_region: () => regions.step(false, win.activeFocusItem),
            go_up: { run: () => Picker.up(), enabled: () => !win.searchTyping && !nameField.activeFocus && !pathBar.editing },
            go_back: () => Picker.back(),
            go_forward: () => Picker.forward(),
            view_details: { run: () => Picker.view = "list", enabled: () => win.viewKeys },
            view_list: { run: () => Picker.view = "flow", enabled: () => win.viewKeys }, // the List view (commands.rs:584-589)
            view_icons_extra_large: { run: () => Picker.showIcons(192), enabled: () => win.viewKeys },
            view_icons: { run: () => Picker.showIcons(88), enabled: () => win.viewKeys },
            view_icons_medium: { run: () => Picker.showIcons(64), enabled: () => win.viewKeys },
            view_icons_small: { run: () => Picker.showIcons(48), enabled: () => win.viewKeys }
        })
    }
    // the shifted digits arrive as their symbols on some layouts: CommandKeys binds both spellings (Commands.bindings)
    RegionFocus { id: regions; paneState: paneBarState; list: view.item; sidebar: places; sidebarShown: !Sidebar.railed
                  paneRow: win.paneRow; pathModel: win.pathBar; searchBox: win.searchBox }
    // Backspace goes up only from the files, as Arke's FileList binding (go_up's "backspace" in FileList)
    Shortcut { sequence: "Backspace"; enabled: !!view.item && view.item.activeFocus && view.item.renameIndex < 0; onActivated: Picker.up() }
    Shortcut { sequence: "F3"; onActivated: win.previewToggleRequested() }

    Connections {
        target: Picker
        function onActiveChanged() {
            if (!Picker.active)
                return;
            win.applyPlace();
            [0, 1].forEach(s => { const r = frame.rowOf(s); if (r) r.search.reset(); });
            if (Picker.mode === "save") { nameField.forceActiveFocus(); nameField.selectBase(); }
            else if (view.item) view.item.forceActiveFocus();
            win.offerWelcome();
        }
        function onFolderChanged() { places.revealFolder(); if (!welcome.firstRun) win.page = ""; }
        function onReveal(name) { pendingReveal.name = name; pendingReveal.tryNow(); }
    }
    // each side's archive (qml/components/archive): each side's own ArchiveBrowser answers for its own archive
    Instantiator {
        model: 2
        delegate: ArchivePane {
            required property int index
            browser: Picker.paneAt(index).archive
            // an archived file taken out for Quick Look: show it while it is still the cursor's item
            onPreviewReady: (path, localFile) => {
                if (win.currentEntry && win.currentEntry.path === path)
                    peek.path = localFile;
            }
            onNotice: text => win.toast(text, "error")
            onTold: text => win.toast(text, "info", 6000)
            onChooseDestination: (archive, selected) => destDialog.ask(archive, selected)
        }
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
    // the file view of the side in use (each side keeps its own SideView below: its selection and scroll stay)
    QtObject {
        id: view
        property var sides: [null, null] // each SideView puts itself here
        readonly property var side: sides[Picker.panes.activeSide === 1 && Picker.panes.split ? 1 : 0]
        readonly property var item: side ? side.item : null
    }

    // the window on the frame's colour (Arke theme.rs:1591 frame(): the title row and the sidebar); each side's folder
    // is a paper on it (SplitPanes, WindowFrame), as is the preview pane
    Rectangle {
        id: shell
        anchors.fill: parent
        radius: Math.max(0, win.cornerRadius - 1)
        color: Look.frame
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TitleBar {
            id: titleBar
            Layout.fillWidth: true
            Layout.preferredHeight: Look.hBar
            window: win
            text: Picker.browsing ? "" : Picker.title
            leading: TitleRow {
                id: titleRow
                // the title bar's row (HX-UI TitleBar: leading, title text, window buttons) minus the three 32 px window
                // buttons and the row's 4 px gaps, so nothing pushes them off
                width: Math.max(0, (parent && parent.parent ? parent.parent.width : win.width) - 3 * 32 - 6 * 4)
                height: Look.hBar
                search: searchCtl
                // the tabs over the panes' left edge (Arke title_bar.rs:269-319): past the sidebar, less the title bar's inset
                tabs: frame.tabStrip ? titleTabsComponent : null
                tabsX: places.width - Theme.space4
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
                searchBox.onToList: win.searchToList()
                searchBox.onActivateFirst: if (!searchCtl.showingResults && Picker.files.count > 0) win.activate(0)
                searchBox.onEscaped: if (view.item) view.item.forceActiveFocus()
            }
        }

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
                // the 主页 row opens the Home page (Arke events.rs:263 OpenHome → home_page.rs:238 open_home); it is never
                // where the window starts (#69)
                onHomeRequested: win.page = "home"
                onLeaveRequested: if (view.item) view.item.forceActiveFocus()
                settingsOpen: win.page === "settings"
                // the sidebar's looks from the window's Look (qml/Look.qml, Arke theme.rs): the components keep their
                // own defaults in SidebarLook so they still load alone
                look: SidebarLook {
                    rowHeight: Look.hRowSide
                    driveRowHeight: Look.hRowSide + Look.s4
                    indent: Look.px(14)
                    padding: Look.s8
                    gap: Look.s8
                    chevronSize: Look.px(14)
                    iconSize: Look.icon
                    rowSpacing: Look.s2
                    radius: Look.rRow
                    fontSize: Look.fs14
                    smallFontSize: Look.fs12
                    tileRadius: Look.r8
                    footHeight: Look.hRowSide + Look.s4
                    background: Look.frame
                    ink: Look.text
                    muted: Look.textMuted
                    faint: Look.textSubtle
                    hover: Look.wash
                    pressed: Look.washStrong
                    marked: Look.selection
                    accent: Look.signal
                    danger: Look.danger
                    line: Look.line
                    dropWash: Look.signalWash
                }
                onSettingsClicked: win.page = win.page === "settings" ? "" : "settings"
            }
            // each side's tabs (in the title row, or on top of it) and its pane row (components/window); the file view
            // below is the side in use's
            WindowFrame {
                id: frame
                Layout.fillWidth: true
                Layout.fillHeight: true
                selectedPaths: win.selectedPaths
                listFocused: !!view.item && view.item.activeFocus
                sideRow: sideRowComponent
                // the tab strip's place (Arke TabStripPlace, settings.rs:243-252; the setting tab_strip_place, HX-Erabu's
                // default title_bar: src/core/SettingsStore.cpp)
                tabsInTitle: Prefs.tab_strip_place !== "own_row"
                newTabAsSet: () => win.newTabAsSet()
            }
            // each side its own full file view on its own Pane (Arke's one Explorer per side, sides.rs)
            // Instantiator, not Repeater: a Repeater puts its items in its own parent, each side goes into its slot
            Instantiator {
                id: sides
                model: 2
                delegate: SideView {
                    id: sv
                    required property int index
                    sideIndex: index
                    parent: frame.slotOf(index)
                    anchors.fill: parent
                    enabled: index === 0 || Picker.panes.split
                    // a subfolder search's results take the side in use's place (SearchResults below)
                    visible: !(searchCtl.showingResults && Picker.panes.activeSide === sideIndex)
                    pane: Picker.paneAt(sideIndex)
                    browsing: Picker.browsing
                    multiSelect: Picker.multiple
                    showHidden: Picker.showHidden
                    comparing: Picker.comparing
                    // the side's own query (SideRow.search), for the empty state's words
                    filterText: frame.rowOf(sideIndex) ? frame.rowOf(sideIndex).search.text : ""
                    tileWidth: px => win.tileWidth(px)
                    keyHandler: e => win.sideKey(e)
                    function inUse() { if (Picker.panes.activeSide !== sideIndex) Picker.panes.activateSide(sideIndex); }
                    onActivated: i => { inUse(); win.activate(i); }
                    onContextRequested: (i, x, y) => { inUse(); fileUi.popup(i, x, y); }
                    onRenameCommitted: (i, text) => FileActions.rename(files.get(i).path, text)
                    // the header already picked the direction (DetailsHeader.startsAscending, sort.rs:53-57)
                    onSortRequested: (key, asc) => { inUse(); Picker.sortBy(key, asc); }
                    onGroupByRequested: on => { inUse(); Picker.grouped = on; }
                    statusShown: Picker.browsing && !!Prefs.status_chip // Settings › 浏览 › 在列表下方显示状态栏
                    onFilesDropped: (target, paths, move) => win.dropFiles(target, paths, move)
                    onFolderDropped: p => { inUse(); if (p !== "") Picker.navigate(p); }
                    onZoomRequested: n => { inUse(); win.zoomBy(n); }
                    onPeekRequested: win.peekCurrent()
                    onCurrentFileChanged: name => { if (Picker.mode === "save" && Picker.panes.activeSide === sideIndex) Picker.currentName = name; }
                    onItemChanged: if (Picker.panes.activeSide === sideIndex) pendingReveal.tryNow()
                    moving: keepSide.moving
                    Component.onCompleted: { const a = view.sides.slice(); a[index] = sv; view.sides = a; }
                    // each side keeps its own selection on its files while its rows move
                    KeepSelection { id: keepSide; view: sv.item; model: sv.files }
                }
            }
            // the background image under both sides (theme.rs set_backdrop, look.rs:81-86)
            Image {
                parent: frame
                z: -1
                anchors.fill: parent
                visible: Look.backdrop !== ""
                source: Look.backdrop !== "" ? "file://" + Look.backdrop : ""
                fillMode: Image.PreserveAspectCrop
                opacity: Look.backdropOpacity / 100
                asynchronous: true
                cache: false
            }
            // Home and Settings over the side in use's files (home.rs, settings_panel.rs)
            HomePage {
                parent: frame.activeSlot
                anchors.fill: parent
                visible: win.page === "home"
                z: 2
                favorites: win.favoritePlaces
                drives: Sidebar.thisPc || []
                network: Sidebar.network || []
                onOpenPath: p => Picker.navigate(p)
                onOpenFile: p => Qt.openUrlExternally("file://" + p)
                onOpenSettings: win.page = "settings"
                Rectangle { anchors.fill: parent; z: -1; color: Look.paper }
            }
            SettingsPanel {
                id: settingsPanel
                parent: frame.activeSlot
                anchors.fill: parent
                visible: win.page === "settings"
                z: 2
                onCloseRequested: { win.page = ""; if (view.item) view.item.forceActiveFocus(); }
                onActionRequested: what => win.settingsAction(what)
            }
            SearchResults {
                // a subfolder search's results in place of the side in use's folder (components/toolbar/SearchResults.qml)
                parent: frame.activeSlot
                anchors.fill: parent
                visible: searchCtl.showingResults
                search: searchCtl
                onActivated: (p, isDir) => { if (isDir) Picker.navigate(p); else Picker.accept([p]); }
                onContextRequested: (p, x, y) => fileUi.popupPaths([p], x, y)
            }
            FileUi {
                id: fileUi
                parent: frame
                anchors.fill: parent
                view: view.item
                activate: i => win.activate(i)
                // the other side's folder for 复制/移到另一个窗格 (MenuContext.peerFolder), none while one side shows
                peerFolder: Picker.panes.split ? Picker.paneAt(1 - Picker.panes.activeSide).folder : ""
                canSplit: frame.canSplit
                hasTabs: frame.canOpenTabs
            }

            PreviewPane {
                visible: win.previewOn
                // a paper of its own beside the sides' (Arke explorer/view.rs:650-668)
                paper: Look.paper
                bordered: false
                radius: Look.rPaper
                Layout.rightMargin: Look.paperGap
                Layout.bottomMargin: Look.paperGap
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

        // picking: the name, filters and buttons; browsing it has only an archive's password line to show, else the
        // files reach the window's foot as Arke's paper does (its status row is the list's own, StatusBar)
        Rectangle { visible: bottom.visible; Layout.fillWidth: true; height: 1; color: Theme.border }
        BottomBar {
            id: bottom
            visible: !Picker.browsing || (Picker.archive.active && (Picker.archive.status !== "" || Picker.archive.description !== ""))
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

    // Ctrl+T / Ctrl+Shift+P (palette.rs): folders, tabs and places, or the commands after ">"
    CommandPalette {
        id: palette
        anchors.fill: parent
        visible: false
        z: 50
        // a choice (palette_overlay.rs:280-339 on_palette_event): another tab is switched to; anything else opens beside
        // with the split key, else in a new tab at the end (the picker, which has no tabs, goes there)
        onChosen: (source, target, split) => {
            if (!frame.showTabs) { Picker.navigate(target); return; }
            let path = target;
            if (source === "tab") {
                const i = Number(target);
                if (!split) { Picker.panes.activateTab(Picker.panes.activeSide, i); return; }
                path = Picker.panes.activeTabs.folderAt(i);
            }
            if (split) Picker.panes.openBeside([path]);
            else Picker.panes.openFolderTab(path, true);
        }
        onDismissed: if (view.item) view.item.forceActiveFocus()
    }
    Connections { target: Picker; function onFolderChanged() { PaletteModel.current = Picker.folder; PaletteModel.visited(Picker.folder); } }
    Binding { target: PaletteModel; property: "places"; value: win.favoritePlaces.concat(Sidebar.thisPc || []).concat(Sidebar.network || []) }
    // a Settings button: the welcome page, the settings file, a backup (settings_panel/*.rs)
    function settingsAction(what) {
        if (what === "settingsFile") Qt.openUrlExternally("file://" + Prefs.settingsFile());
        else if (what === "welcome") welcome.open();
        else if (what === "resetAll") Prefs.resetAll();
        else if (what === "backup") win.toast(qsTr("设置已导出到 %1").arg(Prefs.exportTo(Picker.homePath)), "info");
        else if (what === "ownCommands") fileUi.editCommands(); // 右键菜单 › 自定义命令 (registry.rs:1476)
        else if (what === "report") Qt.openUrlExternally("https://github.com/HengXin666/HX-Erabu/issues/new"); // about.rs report
    }
    // the palette lists the side's other tabs (palette_overlay.rs:132-139)
    function openPalette(commands) {
        const t = Picker.panes.activeTabs, tabs = [];
        if (frame.showTabs)
            for (let i = 0; i < t.count; ++i)
                if (i !== t.current) tabs.push({ index: i, path: t.folderAt(i) });
        PaletteModel.tabs = tabs;
        palette.open(commands);
    }
    // Ctrl+T and the New tab buttons (palette_overlay.rs:57-77): the Go to folder box, or straight to a new tab on the
    // chosen folder, with Home, or on the current folder (settings.rs:257-267 NewTabAction, Prefs.new_tab). The owner's
    // default is "folder" with none chosen: the home folder (#69)
    function newTabAsSet() {
        const how = Prefs.new_tab, folder = Prefs.new_tab_folder || "";
        if (!frame.showTabs || how === "go_to_folder") openPalette(false);
        else if (how === "folder") Picker.panes.openFolderTab(folder !== "" ? folder : Picker.homePath, true);
        else if (how === "home") { Picker.panes.newTab(); win.page = "home"; }
        else Picker.panes.newTab();
    }
    // the welcome page (workspace/welcome.rs:5-12): on the very first run (no settings file) it opens by itself over
    // the first tab; when it is done that tab shows its folder, the home folder (the owner's own, #69: Arke turns it
    // into Home); opened again from Settings › About or the palette, closing it goes back to where it was
    WelcomeDialog {
        id: welcome
        property bool firstRun: false
        onClosed: if (firstRun) { firstRun = false; Prefs.onboarding_done = true; win.page = ""; }
    }
    property bool welcomeOffered: false
    function offerWelcome() {
        if (welcomeOffered || !Picker.browsing || !Prefs.firstRun || Prefs.onboarding_done)
            return;
        welcomeOffered = true;
        welcome.firstRun = true;
        welcome.open();
    }
    Connections { target: FileActions; function onBackgroundRequested(path) { Prefs.background_image = path; } }
    // a place chosen in the sidebar leaves Home and Settings, the folder shown already too (Arke: a place opens in the tab)
    Connections { target: Sidebar; function onOpenRequested(path) { win.page = ""; } }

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
