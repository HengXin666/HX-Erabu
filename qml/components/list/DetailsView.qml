// DetailsView: Arke's Details view (crates/app/src/explorer/details.rs, layout.rs, view/list.rs, view/shells.rs,
// marquee.rs, selection.rs): one row per item, Name first and then the columns the ListColumns give, left to right,
// each as wide as the user made it; past the last column the list is blank, and when the columns are wider than the
// pane it scrolls sideways with its header. Rows, header, groups and the marquee are components of their own
// (DetailsRow, DetailsHeader, GroupHeading, Marquee); the look is ListStyle's.
//   DetailsView { model: files; columnSet: columns; sortKey: files.sortKey; ascending: files.ascending
//                 onSortRequested: (key, asc) => ...; onActivated: i => open(i) }
// It answers to what DetailList answers to (selection, select(), kit, renameIndex, contextRequested ...), so the
// file manager around it (FileUi, KeepSelection) works with either. Nothing global: each pane makes its own.
import QtQuick
import QtQuick.Controls.Basic as B
import HxUi
import HxErabu

ListView {
    id: root
    // ---- what the host gives ----
    property var columnSet: null   // ListColumns: which columns, in what order, how wide
    property string sortKey: ""
    property bool ascending: true
    property bool grouped: false   // the rows carry a "group" role: a heading starts each group (groups.rs)
    property int rowHeight: ListStyle.rowHeight
    property bool multiSelect: true
    property var dragData: null
    property int dragActions: Qt.CopyAction | Qt.LinkAction
    property string keyRole: ""
    property string typeAheadRole: "name"
    property string folderRole: "isDir"
    property string nameRole: "name"
    property string iconRole: "icon"
    property string dimRole: "dim"
    property bool renamable: false
    property bool spaceSelects: true
    property int renameIndex: -1
    property bool acceptDrops: false
    property bool draggingOut: false
    readonly property int dropIndex: priv.dropIndex
    readonly property var selection: kit.list
    readonly property int selectionCount: kit.list.length
    readonly property alias kit: kit
    readonly property alias marquee: marquee
    readonly property var columns: columnSet ? columnSet.columns : []
    signal activated(int index)
    signal sortRequested(string key, bool ascending)
    signal contextRequested(int index, real x, real y)
    signal renameCommitted(int index, string text)
    signal dropOnIndex(int index, var urls, int action)
    // "分组依据" (menu/build.rs:667-713 group_submenu): off, or by the sort's column
    signal groupByRequested(bool grouped)

    // ---- layout (layout.rs:103-117 columns): Name takes what the others leave, between nameMin and nameMax ----
    readonly property real othersWidth: columns.reduce((s, c) => s + ListStyle.colGap + c.width, 0)
    readonly property real nameWidth: columnSet && columnSet.nameWidth > 0 ? columnSet.nameWidth
        : Math.max(ListStyle.nameMin, Math.min(ListStyle.nameMax, width - ListStyle.listInset - ListStyle.gutter
                                                - ListStyle.rowPadLeft - ListStyle.rowPadRight - othersWidth))
    readonly property real rowWidth: ListStyle.rowPadLeft + nameWidth + othersWidth + ListStyle.rowPadRight
    // what comes before the name text (details.rs:524-533 name_lead): the icon and its gap
    readonly property real nameLead: ListStyle.icon + ListStyle.colGap
    // where column k starts, from the row's left edge (the list's inset is before it)
    function columnX(k) {
        let x = ListStyle.rowPadLeft + nameWidth;
        for (let j = 0; j < k; ++j)
            x += ListStyle.colGap + columns[j].width;
        return x + ListStyle.colGap;
    }
    function columnWidth(k) { return columns[k] ? columns[k].width : 0; }
    // DetailList's way of sizing a column (the host's Ctrl+numpad plus used it): by index after Name
    function setColumnWidth(k, w) { if (columnSet && columns[k]) columnSet.setWidth(columns[k].key, w); }

    function isSelected(i) { return kit.map[i] === true; }
    function clearSelection() { kit.set([]); }
    function selectAll() { kit.selectAll(); }
    function select(i, modifiers) { kit.select(i, modifiers); }
    function setSelection(rows) {
        const n = count;
        kit.set(rows.filter(r => r >= 0 && r < n).sort((a, b) => a - b).filter((r, k, all) => k === 0 || r !== all[k - 1]));
    }
    function isFolder(i) { return !!folderRole && i >= 0 && !!kit.valueAt(i, folderRole); }
    function rowY(i) { const it = itemAtIndex(i); return it ? it.y : i * rowHeight; }
    function headerHeightNow() { return headerItem ? headerItem.height : 0; }
    // the row under a point of the view, -1 for none (the header, a group heading, below the rows)
    function rowAt(vx, vy) {
        if (vy < headerHeightNow())
            return -1;
        const i = indexAt(vx + contentX, vy + contentY);
        if (i < 0)
            return -1;
        const it = itemAtIndex(i);
        return it && vy + contentY >= it.y + it.headingHeight ? i : -1;
    }
    function placeEditor() {
        if (renameIndex < 0)
            return;
        const it = itemAtIndex(renameIndex);
        editor.y = (it ? it.y + it.headingHeight : rowY(renameIndex)) + 3;
    }
    function contextAt(px, py, fromKey) {
        let i = fromKey ? currentIndex : (py < headerHeightNow() ? -2 : rowAt(px, py));
        if (i === -2)
            return;
        if (i >= 0 && !fromKey && !isSelected(i))
            select(i, 0);
        if (fromKey) {
            if (i >= 0) {
                positionViewAtIndex(i, ListView.Contain);
                px = ListStyle.listInset + ListStyle.rowPadLeft + nameLead - contentX;
                py = rowY(i) - contentY + rowHeight;
            } else {
                px = 24;
                py = headerHeightNow() + 8;
            }
        }
        contextRequested(i, px, py);
    }

    // ---- fitting (header.rs:117-179 autofit_column, fit_all_columns, fitted_width): the header's label in the
    // strong weight with room for the sort arrow and its place, the widest text of the rows on screen, s_4 of air ----
    TextMetrics { id: metrics }
    function textWidth(text, size, bold) {
        metrics.font.pixelSize = size;
        metrics.font.weight = bold ? Font.DemiBold : Font.Normal;
        metrics.text = text;
        return metrics.advanceWidth;
    }
    function rowsOnScreen() {
        const first = Math.max(0, indexAt(ListStyle.listInset + 8, contentY + headerHeightNow() + 1));
        const last = Math.min(count - 1, first + Math.ceil(height / rowHeight) + 1);
        const out = [];
        for (let i = first; i <= last; ++i)
            out.push(i);
        return out;
    }
    function fittedWidth(key) {
        const rows = rowsOnScreen();
        if (rows.length === 0)
            return -1; // nothing to measure: as it is (header.rs:146)
        const c = key === "name" ? { title: qsTr("名称"), role: nameRole } : columns.find(x => x.key === key);
        if (!c)
            return -1;
        let w = textWidth(c.title, ListStyle.headerFont, true) + (4 + ListStyle.iconSmall) * 2;
        const values = kit.valuesAt(c.role, rows);
        values.forEach(v => {
            const t = v === undefined || v === null ? "" : String(v);
            w = Math.max(w, key === "name" ? nameLead + textWidth(t, ListStyle.nameFont, false)
                                           : textWidth(t, ListStyle.cellFont, false));
        });
        return Math.ceil(w + 4);
    }
    function fitColumn(key) {
        if (!columnSet)
            return;
        const w = fittedWidth(key);
        columnSet.setWidth(key, w); // nothing measured: back to its own width (header.rs:119-121)
    }
    function fitAll() {
        if (!columnSet || rowsOnScreen().length === 0)
            return false;
        const widths = { name: fittedWidth("name") };
        columns.forEach(c => widths[c.key] = fittedWidth(c.key));
        columnSet.setWidths(widths);
        return true;
    }

    // ---- groups (groups.rs): each row's group while grouped, folded groups, a heading's click ----
    property var foldedGroups: []  // cleared when the list shows another folder (groups.rs:20-23)
    property var groupValues: []
    function refreshGroups() {
        if (!grouped) {
            groupValues = [];
            return;
        }
        const all = [];
        for (let i = 0; i < count; ++i)
            all.push(i);
        groupValues = kit.valuesAt("group", all);
    }
    function groupCount(i) { return ListOps.groupRows(groupValues, i).length; }
    function toggleGroup(g) {
        const at = foldedGroups.indexOf(g);
        foldedGroups = at >= 0 ? foldedGroups.filter(x => x !== g) : foldedGroups.concat([g]);
    }
    function foldAll(fold) {
        foldedGroups = fold ? groupValues.filter((g, k, all) => all.indexOf(g) === k) : [];
    }
    // clicking a heading selects its group (groups.rs:18-19)
    function selectGroup(i) {
        const rows = ListOps.groupRows(groupValues, i);
        setSelection(rows);
        if (rows.length > 0)
            currentIndex = rows[0];
    }
    onGroupedChanged: { foldedGroups = []; refreshGroups(); }
    Connections {
        target: root.model
        ignoreUnknownSignals: true
        function onModelReset() { Qt.callLater(root.refreshGroups); }
        function onLayoutChanged() { Qt.callLater(root.refreshGroups); }
        function onRowsInserted() { Qt.callLater(root.refreshGroups); }
        function onRowsRemoved() { Qt.callLater(root.refreshGroups); }
        // only a change that can move a group: every role, or the group role (the model's groupRole; a model
        // without one reads them again on every change)
        function onDataChanged(topLeft, bottomRight, roles) {
            if (!root.grouped)
                return;
            const g = root.model && root.model.groupRole !== undefined ? root.model.groupRole : -1;
            if (g < 0 || !roles || roles.length === 0 || roles.indexOf(g) >= 0)
                Qt.callLater(root.refreshGroups);
        }
        function onFolderChanged() { root.foldedGroups = []; }
    }

    // ---- the header's menu (menu/build.rs:1181-1225 open_header_menu): fit the column clicked (greyed past the
    // last one) or all of them, every switchable column with a check, put the order back ----
    function openHeaderMenu(px, py, key) {
        const entries = [
            { id: "fit:" + key, text: qsTr("调整此列宽度以适应内容"), enabled: key !== "" },
            { id: "fitall", text: qsTr("调整所有列宽以适应内容") },
            { separator: true }
        ];
        (columnSet ? columnSet.switchable : []).forEach(c =>
            entries.push({ id: "col:" + c.key, text: c.title, checkable: true, checked: c.shown }));
        entries.push({ separator: true });
        entries.push({ id: "reset", text: qsTr("重置列顺序"), enabled: !!columnSet && !columnSet.orderIsDefault });
        listMenu.model = entries;
        listMenu.popup(root, px, py);
    }
    // ---- a group heading's menu (menu/build.rs:1226-1255 open_group_menu): fold or unfold them all, group by ----
    function openGroupMenu(px, py) {
        const distinct = groupValues.filter((g, k, all) => all.indexOf(g) === k);
        listMenu.model = [
            { id: "foldall", text: qsTr("折叠所有分组"), enabled: foldedGroups.length < distinct.length },
            { id: "unfoldall", text: qsTr("展开所有分组"), enabled: foldedGroups.length > 0 },
            { separator: true },
            { text: qsTr("分组依据"), children: [
                { id: "group:off", text: qsTr("不分组"), checkable: true, checked: !grouped },
                { id: "group:sort", text: qsTr("与排序相同"), checkable: true, checked: grouped } ] }
        ];
        listMenu.popup(root, px, py);
    }
    function runMenu(id) {
        const s = String(id);
        if (s.startsWith("fit:"))
            fitColumn(s.slice(4));
        else if (s === "fitall")
            fitAll();
        else if (s.startsWith("col:") && columnSet)
            columnSet.toggle(s.slice(4));
        else if (s === "reset" && columnSet)
            columnSet.resetOrder();
        else if (s === "foldall")
            foldAll(true);
        else if (s === "unfoldall")
            foldAll(false);
        else if (s === "group:off")
            groupByRequested(false);
        else if (s === "group:sort")
            groupByRequested(true);
    }
    Menu { id: listMenu; onTriggered: id => root.runMenu(id) }

    // ---- the marquee's rows (marquee.rs:328-351 marquee_rows): the box must reach into the rows' width ----
    function hitsIn(left, top, right, bottom) {
        if (right < ListStyle.listInset || left > ListStyle.listInset + rowWidth)
            return [];
        if (!grouped)
            return ListOps.linesBetween(top, bottom, rowHeight, count);
        return ListOps.rowsBetween(ListOps.rowTops(groupValues, rowHeight, rowHeight, foldedGroups), rowHeight, top, bottom);
    }

    // ---- folder sizes for the rows on screen and the selection (sizes.rs) ----
    function askSizes() {
        if (!model || typeof model.wantSizes !== "function")
            return;
        const rows = rowsOnScreen();
        kit.list.forEach(r => { if (rows.indexOf(r) < 0) rows.push(r); });
        model.wantSizes(rows);
    }
    onContentYChanged: sizesLater.restart()
    onHeightChanged: sizesLater.restart()
    onCountChanged: { kit.countChanged(); sizesLater.restart(); }
    onSelectionChanged: sizesLater.restart()
    Timer { id: sizesLater; interval: 60; onTriggered: root.askSizes() } // once scrolling rests, not per frame

    clip: true
    focus: true
    activeFocusOnTab: true
    keyNavigationEnabled: false
    highlightFollowsCurrentItem: false
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.AutoFlickIfNeeded
    contentWidth: Math.max(width, ListStyle.listInset + rowWidth + ListStyle.gutter)
    reuseItems: true
    currentIndex: -1
    cacheBuffer: rowHeight * 10
    headerPositioning: ListView.OverlayHeader
    B.ScrollBar.vertical: ScrollBar {}
    B.ScrollBar.horizontal: ScrollBar {}

    section.property: grouped ? "group" : ""
    section.criteria: ViewSection.FullString
    section.labelPositioning: ViewSection.InlineLabels

    ItemViewKit { id: kit; view: root; multiSelect: root.multiSelect; keyRole: root.keyRole; typeAheadRole: root.typeAheadRole }
    QtObject {
        id: priv
        property int dropIndex: -1
        property string original: ""
    }
    onModelChanged: kit.modelReplaced()
    onOriginYChanged: Qt.callLater(placeEditor)
    onRenameIndexChanged: {
        if (renameIndex < 0 || renameIndex >= count) {
            editor.finish(false);
            return;
        }
        positionViewAtIndex(renameIndex, ListView.Contain);
        placeEditor();
        priv.original = String(kit.valueAt(renameIndex, nameRole) ?? "");
        editor.begin(priv.original, !isFolder(renameIndex));
    }

    // selection.rs keys, as DetailList has them: arrows, Home / End, pages, Shift extends, Ctrl moves the cursor
    Keys.onPressed: event => {
        const last = count - 1;
        const plain = !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier));
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            contextAt(0, 0, true);
            event.accepted = true;
            return;
        }
        if (last < 0)
            return;
        const page = Math.max(1, Math.floor((height - headerHeightNow()) / rowHeight) - 1);
        const cur = Math.max(0, currentIndex);
        let to = -1;
        switch (event.key) {
        case Qt.Key_Up: to = cur - 1; break;
        case Qt.Key_Down: to = currentIndex < 0 ? 0 : cur + 1; break;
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
            if (plain && kit.typed !== "" && kit.typeAhead(" "))
                event.accepted = true;
            else if (spaceSelects || (event.modifiers & Qt.ControlModifier)) {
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
        case Qt.Key_F2:
            if (renamable && currentIndex >= 0) {
                renameIndex = currentIndex;
                event.accepted = true;
            }
            return;
        default:
            if (plain && kit.typeAhead(event.text))
                event.accepted = true;
            return;
        }
        event.accepted = true;
        to = Math.max(0, Math.min(last, to));
        // rows of a folded group have no line: the keys go past them (groups.rs ListOf), else stay
        if (grouped && foldedGroups.length > 0) {
            const dir = to >= cur ? 1 : -1;
            let at = to;
            while (at >= 0 && at <= last && foldedGroups.indexOf(groupValues[at]) >= 0)
                at += dir;
            if (at < 0 || at > last) {
                at = to;
                while (at >= 0 && at <= last && foldedGroups.indexOf(groupValues[at]) >= 0)
                    at -= dir;
            }
            if (at < 0 || at > last)
                return;
            to = at;
        }
        if (event.modifiers & Qt.ShiftModifier)
            select(to, Qt.ShiftModifier);
        else if (event.modifiers & Qt.ControlModifier)
            currentIndex = to;
        else
            select(to, 0);
        positionViewAtIndex(to, ListView.Contain);
    }

    header: DetailsHeader { view: root }
    delegate: DetailsRow { view: root }

    // the empty space: a press clears the selection (Ctrl keeps it) and may draw a marquee; a right press is the
    // folder's menu (marquee.rs:152-179, selection.rs)
    MouseArea {
        id: ground
        parent: root
        anchors.fill: parent
        z: -1
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        onPressed: mouse => {
            root.forceActiveFocus(Qt.MouseFocusReason);
            if (mouse.button === Qt.RightButton) {
                root.contextAt(mouse.x, mouse.y, false);
                return;
            }
            if (mouse.y < root.headerHeightNow())
                return;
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
        z: 5
    }

    InlineRename {
        id: editor
        parent: root.contentItem
        x: ListStyle.listInset + ListStyle.rowPadLeft + root.nameLead - 4
        width: root.nameWidth - root.nameLead
        height: root.rowHeight - 6
        onCommitted: text => {
            const i = root.renameIndex, changed = text.trim() !== "" && text !== priv.original;
            root.renameIndex = -1;
            if (hadFocus)
                root.forceActiveFocus(Qt.OtherFocusReason);
            if (changed)
                root.renameCommitted(i, text);
        }
        onCanceled: {
            root.renameIndex = -1;
            if (hadFocus)
                root.forceActiveFocus(Qt.OtherFocusReason);
        }
    }

    DropArea {
        parent: root
        anchors.fill: parent
        enabled: root.acceptDrops
        function target(d) {
            const i = root.rowAt(d.x, d.y);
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
