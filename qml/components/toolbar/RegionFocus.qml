// F6 / Shift+F6 between the parts of the window, as Arke's workspace/sidebar_keys.rs:5-9 and :569 `step_region` have it:
// the file list, the sidebar (when shown), the path bar (typing, as Ctrl+L), the pane row's buttons, the search box and
// round again. Which part comes next is PaneBarState.nextRegion (C++, tested); this only finds where the keyboard is
// and hands it on. Leaving the path bar cancels the typing (sidebar_keys.rs:593). The sidebar's own arrow keys are the
// sidebar's. Standalone: RegionFocus { paneState: PaneBarState {}; list: someItem } with the other parts left null
import QtQuick

QtObject {
    id: regions
    property var paneState: null
    property Item list: null
    property Item sidebar: null
    property bool sidebarShown: true   // false while the sidebar is its column of icons: it takes no keys then (sidebar_keys.rs:354)
    property Item paneRow: null      // a PaneRow: its pathBox and focusButtons()
    property var pathModel: null     // the PathBarModel: edit() / leave()
    property Item searchBox: null    // a SearchBox: focusField()

    // the part `item` (the item with the keyboard) is in
    function regionOf(item) {
        const pathBox = paneRow ? paneRow.pathBox : null;
        for (let it = item; it; it = it.parent) {
            if (pathBox && it === pathBox) return "pathBar";
            // the search box may be the pane row's own (the search in the path box): asked before the row
            if (searchBox && it === searchBox) return "search";
            if (paneRow && it === paneRow) return "toolbar";
            if (sidebar && it === sidebar) return "sidebar";
        }
        return pathModel && pathModel.editing ? "pathBar" : "list";
    }
    function focus(region) {
        // a SidebarPane puts the keyboard on its marked row (focusSidebar); Esc there hands it back (leaveRequested)
        if (region === "sidebar" && sidebar) {
            if (typeof sidebar.focusSidebar === "function") sidebar.focusSidebar();
            else sidebar.forceActiveFocus(Qt.TabFocusReason);
        }
        else if (region === "pathBar" && pathModel) pathModel.edit();
        else if (region === "toolbar" && paneRow) paneRow.focusButtons();
        else if (region === "search" && searchBox && !searchBox.visible && paneRow && typeof paneRow.openSearch === "function")
            paneRow.openSearch(); // the search in the path box shows with the keyboard
        else if (region === "search" && searchBox) searchBox.focusField();
        else if (list) list.forceActiveFocus(Qt.TabFocusReason);
    }
    function step(forward, activeItem) {
        if (!paneState)
            return "";
        const now = regionOf(activeItem);
        const next = paneState.nextRegion(now, forward, sidebarShown && !!sidebar && sidebar.visible);
        if (now === "pathBar" && pathModel && pathModel.editing)
            pathModel.leave();
        focus(next);
        return next;
    }
}
