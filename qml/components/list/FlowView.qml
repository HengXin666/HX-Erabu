// FlowView: Arke's List view (crates/app/src/explorer/flow.rs, view/flow.rs; Ctrl+Shift+5, commands.rs:586): each
// item a small icon and its name, running down a column and on into the next, the columns side by side and the list
// scrolling sideways (the mouse wheel too). Keys (flow.rs:20-23): Up / Down the previous and next item (on into the
// next column), Left / Right the item beside in the column before or after, Page Up / Page Down a screen of columns,
// Home / End; Shift extends, Ctrl moves the cursor. The marquee selects the cells it reaches (Flow::hits).
// Columns here are one width (the longest name on screen, between min_cell and the list's width) where Arke measures
// each column on its own. Answers to what DetailsView answers to (selection, select(), kit, renameIndex ...).
// Drag and drop as the Details view does them (DetailsRow / DetailsView): a press on a selected item keeps the
// selection so a drag carries all of it (dragData(rows) gives the mime data); files dropped on a folder go into it,
// elsewhere into the folder shown (dropOnIndex(index or -1, urls, action)).
//   FlowView { model: files; onActivated: i => open(i) }
import QtQuick
import QtQuick.Controls.Basic as B
import HxUi
import HxErabu

GridView {
    id: root
    property bool multiSelect: true
    property string keyRole: ""
    property string typeAheadRole: "name"
    property string nameRole: "name"
    property string iconRole: "icon"
    property string dimRole: "dim"
    property string folderRole: "isDir"
    property bool spaceSelects: true
    property int renameIndex: -1   // rename stays with the Details and Icons views
    property bool acceptDrops: false
    property var dragData: null
    property int dragActions: Qt.CopyAction | Qt.LinkAction
    property bool draggingOut: false
    readonly property int dropIndex: priv.dropIndex
    property int rowHeight: ListStyle.rowHeightTight
    readonly property var selection: kit.list
    readonly property int selectionCount: kit.list.length
    readonly property alias kit: kit
    readonly property alias marquee: marquee
    readonly property int rowsPerColumn: Math.max(1, Math.floor(height / cellHeight))
    signal activated(int index)
    signal contextRequested(int index, real x, real y)
    signal renameCommitted(int index, string text)
    signal dropOnIndex(int index, var urls, int action)

    function isSelected(i) { return kit.map[i] === true; }
    function clearSelection() { kit.set([]); }
    function selectAll() { kit.selectAll(); }
    function select(i, modifiers) { kit.select(i, modifiers); }
    function setSelection(rows) {
        const n = count;
        kit.set(rows.filter(r => r >= 0 && r < n).sort((a, b) => a - b).filter((r, k, all) => k === 0 || r !== all[k - 1]));
    }
    function isFolder(i) { return !!folderRole && i >= 0 && !!kit.valueAt(i, folderRole); }
    // the cells a box (content coordinates) reaches: columns left to right, the rows of each
    function hitsIn(left, top, right, bottom) {
        const out = [];
        const c0 = Math.max(0, Math.floor(left / cellWidth)), c1 = Math.floor(right / cellWidth);
        const r0 = Math.max(0, Math.floor(top / cellHeight)), r1 = Math.min(rowsPerColumn - 1, Math.floor(bottom / cellHeight));
        for (let c = c0; c <= c1; ++c)
            for (let r = r0; r <= r1; ++r) {
                const i = c * rowsPerColumn + r;
                if (i < count)
                    out.push(i);
            }
        return out.sort((a, b) => a - b);
    }

    // flow.rs min_cell / max_cell: as wide as the longest name on screen needs, 140 px up to the list's width
    TextMetrics { id: metrics; font.pixelSize: ListStyle.nameFont }
    property real longest: 0
    function measure() {
        const first = Math.max(0, indexAt(contentX + 1, 1));
        const rows = [];
        for (let i = first; i < Math.min(count, first + rowsPerColumn * 6); ++i)
            rows.push(i);
        let w = 0;
        kit.valuesAt(nameRole, rows).forEach(v => { metrics.text = String(v ?? ""); w = Math.max(w, metrics.advanceWidth); });
        longest = w;
    }
    onCountChanged: { kit.countChanged(); Qt.callLater(measure); sizesLater.restart(); }
    QtObject { id: priv; property int dropIndex: -1 }

    // the selected folders' sizes for the status row (sizes.rs: the selected ones; all of them when sorted by size)
    function askSizes() {
        if (model && typeof model.wantSizes === "function")
            model.wantSizes(selection.slice());
    }
    onSelectionChanged: sizesLater.restart()
    Timer { id: sizesLater; interval: 60; onTriggered: root.askSizes() }
    onModelChanged: kit.modelReplaced()

    flow: GridView.FlowTopToBottom
    flickableDirection: Flickable.HorizontalFlick
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    focus: true
    activeFocusOnTab: true
    keyNavigationEnabled: false
    currentIndex: -1
    leftMargin: ListStyle.listInset
    cellHeight: rowHeight
    cellWidth: Math.max(140, Math.min(Math.max(140, width - ListStyle.listInset),
                                      Math.ceil(longest + ListStyle.icon + ListStyle.colGap + ListStyle.rowPadLeft + ListStyle.rowPadRight)))
    B.ScrollBar.horizontal: ScrollBar {}
    // the wheel scrolls sideways (flow.rs: "the mouse wheel too")
    WheelHandler {
        acceptedModifiers: Qt.NoModifier
        target: null
        onWheel: ev => {
            const d = ev.angleDelta.y !== 0 ? -ev.angleDelta.y / 120 * root.cellWidth / 2 : -ev.pixelDelta.x;
            root.contentX = Math.max(root.originX - root.leftMargin, Math.min(root.originX + root.contentWidth - root.width, root.contentX + d));
        }
    }

    ItemViewKit { id: kit; view: root; multiSelect: root.multiSelect; keyRole: root.keyRole; typeAheadRole: root.typeAheadRole }

    Keys.onPressed: event => {
        const last = count - 1;
        const plain = !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier));
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            const i = currentIndex;
            const it = itemAtIndex(i);
            contextRequested(i, it ? it.x - contentX + 24 : 24, it ? it.y - contentY + cellHeight : 8);
            event.accepted = true;
            return;
        }
        if (last < 0)
            return;
        const cur = Math.max(0, currentIndex), page = rowsPerColumn * Math.max(1, Math.floor(width / cellWidth));
        let to = -1;
        switch (event.key) {
        case Qt.Key_Up: to = cur - 1; break;
        case Qt.Key_Down: to = currentIndex < 0 ? 0 : cur + 1; break;
        case Qt.Key_Left: to = cur - rowsPerColumn; break;
        case Qt.Key_Right: to = currentIndex < 0 ? 0 : cur + rowsPerColumn; break;
        case Qt.Key_Home: to = 0; break;
        case Qt.Key_End: to = last; break;
        case Qt.Key_PageUp: to = cur - page; break;
        case Qt.Key_PageDown: to = cur + page; break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (currentIndex >= 0)
                activated(currentIndex);
            event.accepted = true;
            return;
        case Qt.Key_Space:
            if (spaceSelects || (event.modifiers & Qt.ControlModifier)) {
                select(cur, event.modifiers | Qt.ControlModifier);
                event.accepted = true;
            }
            return;
        case Qt.Key_A:
            if (event.modifiers & Qt.ControlModifier) {
                selectAll();
                event.accepted = true;
                return;
            }
            if (plain && kit.typeAhead(event.text))
                event.accepted = true;
            return;
        default:
            if (plain && kit.typeAhead(event.text))
                event.accepted = true;
            return;
        }
        event.accepted = true;
        // Left / Right past the first or last column stay where they are (flow.rs Step)
        if ((event.key === Qt.Key_Left || event.key === Qt.Key_Right) && (to < 0 || to > last))
            to = event.key === Qt.Key_Left ? cur : Math.min(last, cur);
        to = Math.max(0, Math.min(last, to));
        if (event.modifiers & Qt.ShiftModifier)
            select(to, Qt.ShiftModifier);
        else if (event.modifiers & Qt.ControlModifier)
            currentIndex = to;
        else
            select(to, 0);
        positionViewAtIndex(to, GridView.Contain);
    }

    delegate: Item {
        id: cell
        required property int index
        required property var model
        width: root.cellWidth
        height: root.cellHeight
        readonly property bool selected: root.kit.map[index] === true
        readonly property bool dropTarget: root.dropIndex === index
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: ListStyle.rowWashInset
            anchors.bottomMargin: ListStyle.rowWashInset
            anchors.rightMargin: 4
            radius: ListStyle.rowRadius
            color: cell.dropTarget ? ListStyle.dropWash
                 : cell.selected ? ListStyle.selection(root.activeFocus) : hover.hovered ? ListStyle.wash : "transparent"
            border.width: cell.dropTarget || (root.currentIndex === cell.index && root.activeFocus) ? 1 : 0
            border.color: ListStyle.signalLine
        }
        Row {
            anchors.left: parent.left
            anchors.leftMargin: ListStyle.rowPadLeft
            anchors.right: parent.right
            anchors.rightMargin: ListStyle.rowPadRight
            anchors.verticalCenter: parent.verticalCenter
            spacing: ListStyle.colGap
            opacity: cell.model[root.dimRole] ? ListStyle.hiddenOpacity : 1
            Image {
                width: ListStyle.icon
                height: ListStyle.icon
                anchors.verticalCenter: parent.verticalCenter
                sourceSize: Qt.size(ListStyle.icon * 2, ListStyle.icon * 2)
                source: cell.model[root.iconRole] || ""
                asynchronous: true
            }
            Text {
                width: parent.width - ListStyle.icon - ListStyle.colGap
                anchors.verticalCenter: parent.verticalCenter
                text: cell.model[root.nameRole] ?? ""
                font.pixelSize: ListStyle.nameFont
                color: ListStyle.text
                elide: Text.ElideRight
            }
        }
        HoverHandler { id: hover }
        Tooltip { shown: hover.hovered && nameWidth.truncated; text: cell.model[root.nameRole] ?? "" }
        Text { id: nameWidth; visible: false; text: cell.model[root.nameRole] ?? ""; width: cell.width - ListStyle.rowPadLeft - ListStyle.rowPadRight - ListStyle.icon - ListStyle.colGap; elide: Text.ElideRight; font.pixelSize: ListStyle.nameFont }
        MouseArea {
            id: area
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            drag.target: root.dragData ? dragProxy : null
            onPressed: mouse => {
                root.forceActiveFocus(Qt.MouseFocusReason);
                if (mouse.button === Qt.RightButton) {
                    if (!cell.selected)
                        root.select(cell.index, 0);
                    const p = mapToItem(root, mouse.x, mouse.y);
                    root.contextRequested(cell.index, p.x, p.y);
                    return;
                }
                // a press on a selected item keeps the selection, so a drag takes all of it (DetailsRow)
                if (!cell.selected || mouse.modifiers !== Qt.NoModifier)
                    root.select(cell.index, mouse.modifiers);
                else
                    root.currentIndex = cell.index;
            }
            onReleased: mouse => {
                if (mouse.button === Qt.LeftButton && !drag.active && cell.selected && mouse.modifiers === Qt.NoModifier
                        && root.selectionCount > 1)
                    root.select(cell.index, 0);
                dragProxy.Drag.drop();
                dragProxy.x = 0;
                dragProxy.y = 0;
            }
            onDoubleClicked: root.activated(cell.index)
        }
        Item {
            id: dragProxy
            width: 1
            height: 1
            Drag.active: area.drag.active
            Drag.dragType: Drag.Automatic
            Drag.supportedActions: root.dragActions
            Drag.mimeData: root.dragData && area.drag.active ? root.dragData(root.selection) : ({})
            Drag.onActiveChanged: root.draggingOut = Drag.active
        }
    }

    // the empty space: a press clears the selection (Ctrl keeps it) and draws a marquee; a right press the folder's menu
    MouseArea {
        parent: root
        anchors.fill: parent
        z: -1
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        onPressed: mouse => {
            root.forceActiveFocus(Qt.MouseFocusReason);
            if (mouse.button === Qt.RightButton) {
                root.contextRequested(-1, mouse.x, mouse.y);
                return;
            }
            const ctrl = !!(mouse.modifiers & Qt.ControlModifier);
            if (!ctrl) {
                root.clearSelection();
                root.currentIndex = -1;
            }
            marquee.begin(mouse.x, mouse.y, ctrl ? root.selection.slice() : [], ctrl, -1);
        }
        onPositionChanged: mouse => marquee.moveTo(mouse.x, mouse.y)
        onReleased: marquee.end()
        onCanceled: marquee.end()
    }
    Marquee {
        id: marquee
        view: root
        sideways: true
        z: 5
    }

    // files dropped on a folder go into it, elsewhere into the folder shown (DetailsView's DropArea)
    DropArea {
        parent: root
        anchors.fill: parent
        enabled: root.acceptDrops
        function target(d) {
            const i = root.indexAt(d.x + root.contentX, d.y + root.contentY);
            return i >= 0 && root.isFolder(i) && !(root.draggingOut && root.isSelected(i)) ? i : -1;
        }
        onEntered: drag => { drag.accepted = drag.hasUrls; priv.dropIndex = drag.accepted ? target(drag) : -1; }
        onPositionChanged: drag => priv.dropIndex = target(drag)
        onExited: priv.dropIndex = -1
        onDropped: drop => {
            const i = target(drop);
            priv.dropIndex = -1;
            drop.accept(drop.proposedAction);
            root.dropOnIndex(i, drop.urls, drop.proposedAction);
        }
    }
}
