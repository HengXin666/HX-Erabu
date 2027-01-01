// One side's pane row on that side's own Pane, as Arke gives each pane its own first row (crates/app/src/explorer/
// top_bar.rs:601 `render_pane_row`; workspace/panes.rs one Explorer per side): Up, its own path bar (PathBarModel), its
// own search (SearchController, the search in its path box with the tabs in the title bar: each side keeps its own
// query, top_bar.rs:5-25, tests/title_bar_tabs.rs `each_pane_searches_in_its_own_path_box`) and its buttons' state
// (PaneBarState). The window has one per side (WindowFrame.sideRow) instead of one row for the whole window.
// What the row's buttons do is the window's (Main.qml answers the signals); a press anywhere in a side makes it the
// side in use first (SplitPanes), so what they do goes to this side.
import QtQuick
import HxUi
import HxErabu

PaneRow {
    id: row

    property int side: 0
    property Item list: null            // this side's file view (its selection), the owner's
    readonly property var pane: Picker.paneAt(side)
    readonly property bool inUse: !Picker.panes.split || Picker.panes.activeSide === side
    readonly property alias searchCtl: sideSearch
    signal notice(string text, string kind) // the path bar's word (PathBarModel.notice)

    implicitHeight: Look.hCtx // h_ctx (top_bar.rs:676)
    pathModel: sidePath
    paneState: sideState
    search: sideSearch
    resultsTag: sideSearch.resultsTag
    thisPc: Sidebar.thisPc
    network: Sidebar.network
    sortKey: pane ? pane.files.sortKey : "name"
    ascending: pane ? pane.files.ascending : true
    view: pane ? pane.view : "list"
    iconSize: pane ? pane.iconSize : 88
    showHidden: Picker.showHidden
    split: Picker.panes.split

    PathBarModel {
        id: sidePath
        folder: row.pane ? row.pane.folder : ""
        showHidden: Picker.showHidden
        recent: Picker.recentLocations
        // typed with a trailing "/": Picker.navigateTyped goes into an archive by that name (path_edit.rs:224-229)
        onNavigateRequested: p => {
            if (!row.inUse) Picker.panes.activateSide(row.side);
            if (p.length > 1 && p.endsWith("/")) Picker.navigateTyped(p); else Picker.navigate(p);
        }
        onNotice: (text, kind) => row.notice(text, kind)
    }
    SearchController { id: sideSearch; folder: row.pane ? row.pane.folder : ""; showHidden: Picker.showHidden }
    // this side's files filtered by its own query
    Binding { target: row.pane ? row.pane.files : null; property: "filterText"; value: sideSearch.filterText; when: !!row.pane }
    PaneBarState {
        id: sideState
        folder: row.pane ? row.pane.folder : ""
        selectionCount: row.list ? row.list.selectionCount : 0
        searching: sideSearch.showingResults
        inArchive: !!row.pane && !!row.pane.archive && row.pane.archive.active
        clipboardHasFiles: FileActions.clipboardHasFiles
    }
}
