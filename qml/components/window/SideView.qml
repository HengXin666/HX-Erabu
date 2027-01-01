// One side's folder as the full file view: its listing as Details (DetailsView), List (FlowView) or Icons (IconView)
// of the file list's components (components/list) per that folder's view, with its status row (StatusBar), with its own selection, current row and scroll, kept while the other side is in use. The window
// has one per side, as Arke has one Explorer per side (crates/app/src/workspace/sides.rs: each Side owns its
// Explorer, so selection and scroll stay with it), instead of one view handed back and forth.
// UI only: everything it lists comes from `pane` (a Pane, Picker.paneAt(side), or anything with files / archive /
// folder / view / iconSize), never from the Picker singleton; what the rows do is asked through the signals and
// the owner (Main.qml) answers them for the side. Each side makes its own views, on its pane's files and columns.
import QtQuick
import HxUi
import HxErabu

FocusScope {
    id: side

    property var pane: null
    property int sideIndex: 0
    // --- behaviour, from the owner ---
    property bool browsing: true        // Space peeks (browsing) or selects (picking)
    property bool multiSelect: true
    property string filterText: ""      // the filter field, for the empty state's words
    property bool showHidden: false
    property bool comparing: false      // a folder comparison is on: each row's mark shows (Picker.comparing)
    // function(event) -> bool: keys the view leaves (file keys, Esc, Ctrl+numpad plus); false passes them on
    property var keyHandler: null
    // function(iconSize) -> tile width (Main.qml's Arke icon ladder)
    property var tileWidth: px => px + 32

    // --- how it looks ---

    signal activated(int index)
    signal contextRequested(int index, real x, real y)
    signal renameCommitted(int index, string text)
    signal sortRequested(string key, bool ascending)
    signal filesDropped(string target, var paths, bool move) // onto a folder row, or this folder
    signal folderDropped(string path)                        // a folder let go where the view takes no drops: go there
    signal zoomRequested(real notches)
    signal groupByRequested(bool grouped) // the header's 分组依据
    signal peekRequested()
    signal currentFileChanged(string name) // the current row moved to a file by the user (not a re-sort)

    readonly property Item item: loader.item
    readonly property var files: pane ? pane.files : null
    readonly property bool inArchive: !!pane && !!pane.archive && pane.archive.active
    readonly property string folder: pane ? pane.folder : ""
    readonly property bool grid: !!pane && pane.view === "grid"
    readonly property bool flow: !!pane && pane.view === "flow"
    property bool statusShown: true    // the status row under the list (browsing)
    // an archive that can't be changed (anything but a zip of one part, ArchiveBrowser.changeable) takes nothing
    readonly property bool fixedArchive: inArchive && !pane.archive.changeable
    readonly property bool writable: !folder.startsWith("recent:") && !fixedArchive
    // true while the rows move under the view (the owner's KeepSelection.moving): the current row changing then is
    // not the user's choice
    property bool moving: false

    function urlPaths(urls) {
        return urls.map(u => decodeURIComponent(u.toString().replace(/^file:\/\//, ""))).filter(p => p.startsWith("/"));
    }
    function dropOn(i, urls, action) {
        if (i < 0 && item && item.draggingOut)
            return; // our own files let go beside themselves
        side.filesDropped(i >= 0 ? files.get(i).path : folder, urlPaths(urls), action === Qt.MoveAction);
    }
    // select every item the comparison marked, the first one current (explorer/compare.rs select_compared)
    function selectMarked() {
        if (!item || !files)
            return;
        const rows = files.markedRows();
        item.setSelection(rows);
        if (rows.length > 0) {
            item.currentIndex = rows[0];
            item.positionViewAtIndex(rows[0], ListView.Contain);
        }
    }
    function currentMoved(i) {
        if (!side.moving && i >= 0 && files && !files.get(i).isDir)
            side.currentFileChanged(files.get(i).name);
    }

    Loader {
        id: loader
        anchors.fill: parent
        anchors.bottomMargin: status.visible ? status.height : 0
        anchors.margins: side.grid ? Theme.space2 : 0
        focus: true
        sourceComponent: side.grid ? gridView : side.flow ? flowView : listView
        Keys.onPressed: e => {
            // the keys the rename editor leaves are not file keys: Ctrl+D must not trash the file being renamed
            if (!item || item.renameIndex >= 0 || !side.keyHandler) {
                e.accepted = false;
                return;
            }
            e.accepted = side.keyHandler(e);
        }
    }
    EmptyFolder {
        anchors.centerIn: loader
        visible: !!side.files && side.files.count === 0 && !side.files.loading
        fillable: side.browsing && !!side.files && side.files.error === "" && side.filterText === "" && side.writable && !side.inArchive
        iconName: side.files && side.files.error !== "" ? "circle-alert" : (side.filterText !== "" ? "search" : "folder-open")
        title: !side.files ? "" : side.files.error === "denied" ? qsTr("没有权限读取这个文件夹")
             : side.files.error === "not-found" ? qsTr("文件夹不存在")
             : side.files.error === "not-archive" ? qsTr("这不是能打开的压缩包")
             : side.files.error !== "" ? side.files.error
             : side.filterText !== "" ? qsTr("没有匹配 “%1” 的文件").arg(side.filterText)
             : side.inArchive && side.pane.archive.emptyText !== "" ? side.pane.archive.emptyText : qsTr("此文件夹为空")
        text: side.files && side.files.hiddenCount > 0 && !side.showHidden ? qsTr("%1 个隐藏项, Ctrl+H 显示").arg(side.files.hiddenCount) : ""
    }
    StatusBar {
        id: status
        objectName: "status"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        visible: side.statusShown
        status: ListStatus {
            model: side.files
            rows: side.item ? side.item.selection : []
        }
    }
    // this side's archive can't be changed: whatever is dragged over it is refused with the card (components/archive)
    FixedArchiveDrop { anchors.fill: loader; enabled: side.fixedArchive }
    DropArea {
        anchors.fill: loader
        enabled: (!loader.item || !loader.item.acceptDrops) && !side.fixedArchive
        keys: ["text/uri-list"]
        onDropped: drop => {
            if (!drop.hasUrls) return;
            side.folderDropped(side.urlPaths([drop.urls[0]])[0] || "");
            drop.accept(Qt.CopyAction);
        }
    }

    component Zoom: WheelHandler {
        acceptedModifiers: Qt.ControlModifier
        target: null
        // wheel_notches (icons.rs:46-51): a notch is 120 eighths of a degree, a touchpad's 48 px one step
        onWheel: ev => side.zoomRequested(ev.pixelDelta.y !== 0 && ev.angleDelta.y === 0 ? ev.pixelDelta.y / 48 : ev.angleDelta.y / 120)
    }
    component Pinch: PinchHandler {
        target: null
        property real last: 1
        onActiveChanged: last = 1
        // PINCH_PER_STEP (icons.rs:36-38): 20 % of scale is one step
        onActiveScaleChanged: { side.zoomRequested((activeScale - last) / 0.2); last = activeScale; }
    }

    Component {
        id: listView
        DetailsView {
            model: side.files
            columnSet: side.pane ? side.pane.columns : null
            iconRole: "icon"
            nameRole: "name"
            dimRole: "dim"
            sortKey: side.files ? side.files.sortKey : ""
            ascending: side.files ? side.files.ascending : true
            grouped: !!side.pane && !!side.pane.grouped
            onGroupByRequested: on => side.groupByRequested(on)
            multiSelect: side.multiSelect
            spaceSelects: !side.browsing
            Keys.onSpacePressed: event => { if (side.browsing) side.peekRequested(); else event.accepted = false; }
            dragData: rows => ({ "text/uri-list": rows.map(i => side.files.get(i).url.toString()).join("\r\n") })
            // the header already picked the direction (DetailsHeader.startsAscending, sort.rs:53-57)
            onSortRequested: (key, asc) => side.sortRequested(key, asc)
            onActivated: i => side.activated(i)
            renamable: side.writable
            folderRole: "isDir"
            typeAheadRole: "name"
            onContextRequested: (i, x, y) => side.contextRequested(i, x, y)
            onRenameCommitted: (i, text) => side.renameCommitted(i, text)
            acceptDrops: side.writable
            onDropOnIndex: (i, urls, action) => side.dropOn(i, urls, action)
            onCurrentIndexChanged: side.currentMoved(currentIndex)
            Zoom {}
            Pinch {}
        }
    }
    Component {
        id: gridView
        IconView {
            model: side.files
            sourceRole: "source"
            titleRole: "name"
            compactRole: "compact"
            // the tile's width at this folder's icon size, as Arke's grid lays out its columns
            cellSize: side.tileWidth(side.pane ? side.pane.iconSize : 64) - spacing
            aspect: 1
            fillMode: Image.PreserveAspectFit
            multiSelect: side.multiSelect
            spaceSelects: !side.browsing
            Keys.onSpacePressed: event => { if (side.browsing) side.peekRequested(); else event.accepted = false; }
            onActivated: i => side.activated(i)
            renamable: side.writable
            folderRole: "isDir"
            typeAheadRole: "name"
            onContextRequested: (i, x, y) => side.contextRequested(i, x, y)
            onRenameCommitted: (i, text) => side.renameCommitted(i, text)
            acceptDrops: side.writable
            onDropOnIndex: (i, urls, action) => side.dropOn(i, urls, action)
            onCurrentIndexChanged: side.currentMoved(currentIndex)
            Zoom {}
            Pinch {}
        }
    }
    Component {
        id: flowView
        FlowView {
            model: side.files
            iconRole: "icon"
            nameRole: "name"
            dimRole: "dim"
            multiSelect: side.multiSelect
            spaceSelects: !side.browsing
            Keys.onSpacePressed: event => { if (side.browsing) side.peekRequested(); else event.accepted = false; }
            onActivated: i => side.activated(i)
            onContextRequested: (i, x, y) => side.contextRequested(i, x, y)
            dragData: rows => ({ "text/uri-list": rows.map(i => side.files.get(i).url.toString()).join("\r\n") })
            acceptDrops: side.writable && !side.inArchive
            onDropOnIndex: (i, urls, action) => side.dropOn(i, urls, action)
            onCurrentIndexChanged: side.currentMoved(currentIndex)
            Zoom {}
        }
    }
}
