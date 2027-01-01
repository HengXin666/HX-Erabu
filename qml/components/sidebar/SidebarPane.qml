// The left column, drawn from the Sidebar model (src/app/SidebarModel.cpp) as Arke lays out its sidebar
// (crates/app/src/workspace/sidebar/layout.rs): the places scroll on their own over a bottom row that stays; every row
// kind is its own component here (SectionHeading, FavoriteTiles, GroupTitle, PlaceRow, SidebarFoot), sized and coloured
// by one SidebarLook. What a row does is the model's; this file wires clicks, menus, drops, renames and the keyboard
// to it (Arke sidebar_keys.rs: Up / Down, Home / End, Right opens or steps in, Left closes or goes up, Enter opens and
// gives the keyboard back to the list, Space opens or closes, Shift+F10 or the Menu key opens the menu, F2 renames,
// Delete takes a favorite off, Shift+Alt with Up / Down moves it, Esc goes back to the list). The right edge drags
// to resize the column and double-clicks back to its default width (sidebar_edge.rs).
// It takes the window's pieces as properties (`sidebar`, `picker`, `actions`), so it loads on its own for tests and
// previews: tst_sidebar instantiates it on a model of its own
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Dialogs
import QtQuick.Layouts
import HxUi

Rectangle {
    id: pane
    property var sidebar: null      // SidebarModel
    property var picker: null       // navigate(path), folder, showHidden
    property var actions: null      // FileActions
    property var folderIcon: null   // (name, expanded) => url of the folder's theme icon
    property SidebarLook look: SidebarLook {}
    property string current: picker ? picker.folder : ""
    property int cursor: -1         // the row the keyboard is on
    property int tileCursor: 0
    property string dropKey: ""
    property string menuKey: ""
    property string renameKey: ""
    property string draggedKey: ""
    // the window's drop policy (FileActions: dropDecision, keyboardModifiers) and what carries a drop out
    // (fileUi.dropInto(paths, target, kind)); left null the model's own keys rule applies (tests, previews)
    property var dropPolicy: null
    property var dropInto: null
    signal trashRequested()                // the 回收站 row: the window's Recycle Bin page (Arke's recycle row)
    signal leaveRequested()                // Esc, or a place opened from the keyboard: back to the file list
    signal homeRequested()
    signal settingsClicked()               // the foot's Settings button (foot.rs:5-6): the window opens or closes Settings
    property bool settingsOpen: false      // Settings are open: the foot's button is raised

    readonly property bool railed: !!sidebar && sidebar.railed
    property int springDelay: 800   // Arke explorer/drop_policy.rs:244 SPRING_DELAY

    // the drag left the rows without a drop: what resting on them opened closes again (Arke spring.rs:292 `settle`)
    Timer {
        id: springLeft
        interval: 300
        onTriggered: if (pane.sidebar) pane.sidebar.springSettle(false)
    }
    implicitWidth: railed ? railView.implicitWidth : sidebar ? sidebar.width : look.defaultWidth
    color: look.background
    // the collapsed sidebar opened over the content while the pointer rests on its column (Arke rail.rs:455
    // `rail_hovered`: PEEK_OPEN 250 ms still; past its edge it closes after PEEK_CLOSE 200 ms, rail.rs:175-182)
    property bool peeking: false
    z: peeking ? 10 : 0
    onRailedChanged: peeking = false
    // Ctrl+B and the title row's button: to the column of icons or back (Arke rail.rs:242 `toggle_sidebar`).
    // Collapsing with the keyboard in the sidebar hands it to the folder (rail.rs:322-336 `had_keys`, #795): asked
    // before the change, since the hidden list has lost the keyboard by the time railed is seen changed
    function setRailed(on) {
        if (!sidebar || sidebar.railed === on) return;
        let hadKeys = false;
        for (let it = on && pane.Window.window ? pane.Window.window.activeFocusItem : null; it; it = it.parent)
            if (it === pane) { hadKeys = true; break; }
        sidebar.railed = on;
        if (hadKeys) leaveRequested();
    }
    function toggleRail() { if (sidebar) setRailed(!sidebar.railed); }
    Timer {
        id: peekOpen
        interval: 250
        onTriggered: if (pane.railed && pane.sidebar && pane.sidebar.peek && railView.hovered) pane.peeking = true
    }
    Timer {
        id: peekClose
        interval: 200
        onTriggered: if (!peekHover.hovered && pane.draggedKey === "" && pane.renameKey === "") pane.peeking = false
    }
    Connections {
        target: railView
        function onHoveredChanged() { if (railView.hovered) peekOpen.restart(); else peekOpen.stop(); }
    }

    function revealFolder() {
        const i = markedRow();
        if (i >= 0) list.positionViewAtIndex(i, ListView.Contain);
    }
    function markedRow() {
        for (let i = 0; i < list.count; ++i) {
            const it = list.itemAtIndex(i);
            if (it && it.marked) return i;
        }
        return -1;
    }
    function focusSidebar() {
        list.forceActiveFocus();
        if (cursor < 0 || cursor >= list.count) cursor = Math.max(0, markedRow());
    }
    function openMenu(key, item, x, y) {
        if (!sidebar) return;
        const entries = sidebar.menu(key);
        if (!entries.length) return;
        menuKey = key;
        menu.model = entries;
        menu.popup(item, x, y);
    }
    function localPaths(drop) {
        const out = [];
        for (const u of drop.urls || []) {
            const s = u.toString();
            if (s.startsWith("file://")) out.push(decodeURIComponent(s.slice(7)));
        }
        return out;
    }
    // what letting go on `key` does: "add" (a favorite, the model's), else the window's drop policy when it gave one
    // (Arke explorer/drop_policy.rs decide through FileActions.dropDecision: move / copy / link / ask / recycle /
    // delete), else the model's own keys rule; "" takes nothing
    function dropActionFor(key, drag) {
        if (!sidebar) return "";
        const t = sidebar.dropTarget(key);
        if (t.kind === "add" || t.kind === "") return t.kind;
        if (dropPolicy && dropInto) {
            const d = dropPolicy.dropDecision(localPaths(drag), t.path, { target: t.kind, modifiers: dropPolicy.keyboardModifiers() });
            if (!d.accepts || d.op === "nothing") return "";
            return d.op === "transfer" ? d.transfer : d.op;
        }
        const ctrl = drag.proposedAction === Qt.CopyAction, shift = drag.proposedAction === Qt.MoveAction;
        return sidebar.dropAction(key, shift, ctrl);
    }
    function dragActionOf(a) {
        return a === "copy" ? Qt.CopyAction : a === "link" ? Qt.LinkAction
             : (a === "move" || a === "trash" || a === "recycle" || a === "delete") ? Qt.MoveAction : Qt.CopyAction;
    }
    // lets go on `key`: through the window's drop policy (it asks, moves, copies, links or recycles), favorites here
    function dropNow(key, drop, at) {
        const a = dropActionFor(key, drop);
        if (a === "") return false;
        const paths = localPaths(drop);
        if (a !== "add" && dropPolicy && dropInto) {
            const t = sidebar.dropTarget(key);
            return dropInto(paths, t.path, t.kind);
        }
        sidebar.drop(key, paths, a, at);
        return true;
    }
    function state(paths, folder) {
        return { folder: folder, paths: paths, showHidden: picker ? picker.showHidden : false, sortKey: "name",
                 ascending: true, rowCount: 0, hasTabs: false, picking: false };
    }
    // a file operation the model asked for, done by the file list's actions
    function runFile(id, paths, target, arg) {
        if (!actions) return;
        switch (id) {
        case "copy": actions.copy(paths, false); break;
        case "cut": actions.copy(paths, true); break;
        case "paste": actions.paste(target); break;
        case "terminal": actions.openTerminal(target); break;
        case "properties": actions.run("properties", state(paths, target)); break;
        case "trash": actions.trash(paths); break;
        case "delete": actions.run("delete", state(paths, target)); break;
        case "rename": actions.rename(paths[0], arg); break;
        case "transfer": actions.transfer(paths, target, arg === "move"); break;
        }
    }
    function rowItem(key) {
        const i = sidebar ? sidebar.indexOfKey(key) : -1;
        return i >= 0 ? list.itemAtIndex(i) : null;
    }
    function startRename(key) {
        let target = null;
        if (key.startsWith("tile:")) {
            const t = rowItem("tiles");
            if (t && t.body) {
                const i = t.body.indexOfPath(key.slice(5));
                target = i >= 0 ? t.body.tileAt(i) : null;
            }
        } else {
            const i = sidebar.indexOfKey(key);
            if (i < 0) return;
            list.positionViewAtIndex(i, ListView.Contain);
            target = list.itemAtIndex(i);
        }
        if (!target) return;
        renameKey = key;
        const p = target.mapToItem(pane, 0, 0);
        editor.x = p.x + 4;
        editor.y = p.y + 2;
        editor.width = target.width - 8;
        editor.height = Math.min(target.height - 4, look.rowHeight - 4);
        editor.begin(sidebar.renameText(key), false);
    }

    Binding { target: pane.sidebar; property: "current"; value: pane.current; when: !!pane.sidebar }
    Binding { target: pane.sidebar; property: "showHidden"; value: pane.picker ? pane.picker.showHidden : false; when: !!pane.sidebar && !!pane.picker }
    Binding { target: pane.sidebar; property: "canPaste"; value: pane.actions ? pane.actions.clipboardHasFiles : false; when: !!pane.sidebar && !!pane.actions }

    Connections {
        target: pane.sidebar
        function onOpenRequested(path) { if (pane.picker) pane.picker.navigate(path); }
        function onHomeRequested() { pane.homeRequested(); }
        function onTrashRequested() { pane.trashRequested(); }
        function onFileAction(id, paths, target, arg) { pane.runFile(id, paths, target, arg); }
        function onRenameRequested(key) { Qt.callLater(pane.startRename, key); }
        function onChooseIconRequested(path) { iconPicker.path = path; iconPicker.open(); }
        function onSignInRequested(url, user, reason) { net.signIn(url, user, reason); }
        function onConfirmRequested(key, id, title, text, ok) {
            confirm.key = key; confirm.action = id; confirm.title = title; confirm.text = text; confirm.confirmText = ok;
            confirm.open();
        }
        function onNotice(text, kind, undo) {
            if (undo) toaster.show(text, kind, 6000, qsTr("撤销"), () => pane.sidebar.undoTakeOff());
            else toaster.show(text, kind, kind === "error" ? 6000 : 2500);
        }
    }


    SidebarRail {
        id: railView
        anchors.fill: parent
        visible: pane.railed
        sidebar: pane.sidebar
        look: pane.look
        current: pane.current
        onOpened: key => pane.sidebar.activate(key)
        onMenuRequested: (key, item, x, y) => pane.openMenu(key, item, x, y)
        onRecycleClicked: pane.trashRequested()
        onRecycleMenu: (item, x, y) => pane.openMenu("foot:recycle", item, x, y)
        onExpandRequested: pane.sidebar.railed = false
    }

    Rectangle {
        visible: pane.peeking
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: full.width
        color: pane.look.background
        border.width: 1
        border.color: pane.look.line
    }
    ColumnLayout {
        id: full
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: pane.peeking && pane.sidebar ? pane.sidebar.width : parent.width
        visible: !pane.railed || pane.peeking
        spacing: 0
        HoverHandler {
            id: peekHover
            onHoveredChanged: if (pane.peeking) { if (hovered) peekClose.stop(); else peekClose.restart(); }
        }

        ListView {
            id: list
            objectName: "sidebar-list"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: pane.look.padding
            Layout.bottomMargin: 0
            model: pane.sidebar
            spacing: pane.look.rowSpacing
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            activeFocusOnTab: true
            reuseItems: false
            B.ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.Tree
            Accessible.name: qsTr("侧边栏")

            // the empty space under the rows: its own menu (sections.rs:324)
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: (ev, button) => {
                    if (!list.itemAt(ev.position.x, ev.position.y + list.contentY))
                        pane.openMenu("", list, ev.position.x, ev.position.y);
                }
            }

            delegate: Item {
                id: wrap
                required property int index
                required property var model
                readonly property string key: model.key
                readonly property string kind: model.kind
                readonly property bool marked: model.marked
                readonly property bool isCursor: list.activeFocus && pane.cursor === index
                readonly property var body: loader.item
                width: ListView.view ? ListView.view.width : 0
                height: kind === "groupEmpty" || kind === "loading" || !loader.item ? pane.look.rowHeight : loader.item.implicitHeight

                Loader {
                    id: loader
                    width: parent.width
                    sourceComponent: wrap.kind === "heading" ? headingC : wrap.kind === "tiles" ? tilesC
                                     : wrap.kind === "group" ? groupC : wrap.kind === "groupEmpty" || wrap.kind === "loading" ? hintC
                                     : rowC
                }
                // files let go on a row go into its folder, on a heading or a group join the favorites, on the Recycle
                // Bin into the trash (Arke explorer/drop_policy.rs, pindrop.rs)
                DropArea {
                    anchors.fill: parent
                    enabled: wrap.kind !== "tiles" && wrap.kind !== "loading"
                    keys: ["text/uri-list"]
                    onEntered: drag => {
                        springLeft.stop();
                        // a drag resting on a closed folder opens it (Arke spring.rs, drop_policy.rs:244 SPRING_DELAY)
                        if (wrap.model.expandable && !wrap.model.expanded) spring.restart();
                        const a = pane.dropActionFor(wrap.key, drag);
                        drag.accepted = a !== "" || spring.running;
                        pane.dropKey = a !== "" ? wrap.key : "";
                        if (a !== "" && a !== "add") drag.action = pane.dragActionOf(a);
                    }
                    onExited: {
                        spring.stop();
                        springLeft.restart();
                        if (pane.dropKey === wrap.key) pane.dropKey = "";
                    }
                    onDropped: drop => {
                        spring.stop();
                        pane.sidebar.springSettle(true);
                        pane.dropKey = "";
                        if (pane.dropNow(wrap.key, drop, -1)) drop.accept();
                    }
                }

                Timer {
                    id: spring
                    interval: pane.springDelay
                    onTriggered: pane.sidebar.springExpand(wrap.key)
                }

                Component {
                    id: headingC
                    SectionHeading {
                        look: pane.look
                        objectName: "heading-" + wrap.model.section
                        text: wrap.model.label
                        iconName: wrap.model.icon
                        collapsed: wrap.model.collapsed
                        addButton: wrap.model.addButton
                        cursor: wrap.isCursor
                        dropping: pane.dropKey === wrap.key
                        onClicked: { pane.cursor = wrap.index; pane.sidebar.activate(wrap.key); }
                        onAddClicked: net.show()
                        onMenuRequested: (x, y) => pane.openMenu(wrap.key, this, x, y)
                    }
                }
                Component {
                    id: tilesC
                    FavoriteTiles {
                        look: pane.look
                        width: wrap.width
                        model: pane.sidebar ? pane.sidebar.tiles : []
                        current: pane.current
                        cursor: wrap.isCursor ? pane.tileCursor : -1
                        dropKey: pane.dropKey
                        onOpened: key => pane.sidebar.activate(key)
                        onMenuRequested: (key, item, x, y) => pane.openMenu(key, item, x, y)
                        onMoved: (path, to) => pane.sidebar.moveTile(path, to)
                        onTakenOff: key => pane.sidebar.takeOff(key)
                        onDragOver: (key, drag) => {
                            springLeft.stop();
                            const a = pane.dropActionFor(key, drag);
                            drag.accepted = a !== "";
                            pane.dropKey = a !== "" ? key : "";
                        }
                        onDragLeft: pane.dropKey = ""
                        onDropped: (key, drop) => {
                            pane.dropKey = "";
                            if (pane.dropNow(key, drop, key === "tiles:gap" ? pane.sidebar.tiles.length : -1)) drop.accept();
                        }
                    }
                }
                Component {
                    id: groupC
                    GroupTitle {
                        look: pane.look
                        text: wrap.model.label
                        folded: wrap.model.collapsed
                        count: wrap.model.count
                        cursor: wrap.isCursor
                        dropping: pane.dropKey === wrap.key
                        onClicked: { pane.cursor = wrap.index; pane.sidebar.activate(wrap.key); }
                        onMenuRequested: (x, y) => pane.openMenu(wrap.key, this, x, y)
                        // a group drags by its title onto another group and takes its place (Arke groups.rs:459)
                        DragHandler {
                            target: null
                            onActiveChanged: {
                                if (active) { pane.draggedKey = wrap.key; return; }
                                pane.draggedKey = "";
                                const p = parent.mapToItem(list, centroid.position.x, centroid.position.y);
                                const over = list.itemAt(p.x, p.y + list.contentY);
                                if (over && over !== wrap) pane.sidebar.moveGroupOnto(wrap.key, over.key);
                            }
                        }
                    }
                }
                Component {
                    id: hintC
                    Text {
                        height: pane.look.rowHeight
                        leftPadding: pane.look.padding + (wrap.model.depth + 1) * pane.look.indent + pane.look.gap
                        verticalAlignment: Text.AlignVCenter
                        text: wrap.model.label
                        color: pane.dropKey === wrap.key ? pane.look.accent : pane.look.faint
                        font.pixelSize: pane.look.smallFontSize
                        font.italic: wrap.kind === "groupEmpty"
                    }
                }
                Component {
                    id: rowC
                    PlaceRow {
                        look: pane.look
                        objectName: wrap.key
                        text: wrap.model.label
                        depth: wrap.model.depth
                        iconName: wrap.model.icon
                        imageSource: wrap.kind === "folder" && pane.folderIcon ? pane.folderIcon(wrap.model.label, wrap.model.expanded)
                                     : !wrap.model.themeIcon ? "" : wrap.model.themeIcon.startsWith("/") ? "file://" + wrap.model.themeIcon
                                     : "image://erabu-icon/" + wrap.model.themeIcon
                        chevron: wrap.kind !== "home" && wrap.kind !== "recycle"
                        expandable: wrap.model.expandable
                        expanded: wrap.model.expanded
                        freeText: wrap.model.freeText
                        used: wrap.model.used
                        marked: wrap.model.marked
                        cursor: wrap.isCursor
                        busy: wrap.model.busy
                        dimmed: !wrap.model.mounted
                        dropping: pane.dropKey === wrap.key
                        tip: wrap.model.tooltip
                        onClicked: { pane.cursor = wrap.index; pane.sidebar.activate(wrap.key); }
                        onChevronClicked: pane.sidebar.toggle(wrap.key)
                        onDoubleClicked: if (wrap.model.expandable) pane.sidebar.toggle(wrap.key)
                        onMiddleClicked: if (pane.sidebar.canOpenTabs) pane.sidebar.trigger(wrap.key, "newTab")
                        onMenuRequested: (x, y) => pane.openMenu(wrap.key, this, x, y)
                        // a favorite of the list drags among the others, onto a group, or out of the sidebar
                        DragHandler {
                            target: null
                            enabled: wrap.model.favorite && wrap.model.depth === 0
                            onActiveChanged: {
                                if (active) { pane.draggedKey = wrap.key; return; }
                                pane.draggedKey = "";
                                const p = parent.mapToItem(list, centroid.position.x, centroid.position.y);
                                if (p.x < -40 || p.x > list.width + 40) { pane.sidebar.takeOff(wrap.key); return; }
                                const over = list.itemAt(p.x, p.y + list.contentY);
                                if (!over || over === wrap) return;
                                if (over.kind === "group" || over.kind === "groupEmpty")
                                    pane.sidebar.drop(over.key, [wrap.model.path], "add", -1);
                                else if (over.kind === "tiles")
                                    pane.sidebar.trigger(wrap.key, "toTiles");
                                else
                                    pane.sidebar.moveListRow(wrap.key, over.index);
                            }
                        }
                    }
                }
            }

            Keys.onPressed: e => {
                if (!pane.sidebar || list.count === 0) return;
                const shiftAlt = (e.modifiers & Qt.ShiftModifier) && (e.modifiers & Qt.AltModifier);
                const here = list.itemAtIndex(pane.cursor);
                const key = here ? here.key : "";
                const kind = here ? here.kind : "";
                const step = d => {
                    let i = pane.cursor;
                    do { i += d; } while (i >= 0 && i < list.count && list.itemAtIndex(i)
                                          && (list.itemAtIndex(i).kind === "loading" || list.itemAtIndex(i).kind === "groupEmpty"));
                    if (i >= 0 && i < list.count) { pane.cursor = i; pane.tileCursor = 0; list.positionViewAtIndex(i, ListView.Contain); }
                };
                const tileKey = () => {
                    const t = pane.sidebar.tiles[pane.tileCursor];
                    return t ? t.key : "";
                };
                if (shiftAlt && (e.key === Qt.Key_Up || e.key === Qt.Key_Down)) {
                    const k = kind === "tiles" ? tileKey() : key;
                    if (pane.sidebar.moveByKey(k, e.key === Qt.Key_Up ? -1 : 1)) {
                        if (kind === "tiles") pane.tileCursor += e.key === Qt.Key_Up ? -1 : 1;
                        else Qt.callLater(() => { pane.cursor = pane.sidebar.indexOfKey(key); });
                    }
                    e.accepted = true;
                    return;
                }
                switch (e.key) {
                case Qt.Key_Down: step(1); break;
                case Qt.Key_Up: step(-1); break;
                case Qt.Key_Home: pane.cursor = -1; step(1); break;
                case Qt.Key_End: pane.cursor = list.count; step(-1); break;
                case Qt.Key_Right:
                    if (kind === "tiles") pane.tileCursor = Math.min(pane.sidebar.tiles.length - 1, pane.tileCursor + 1);
                    else if (here && here.body && here.body.expandable !== undefined && here.body.expandable && !here.body.expanded)
                        pane.sidebar.setExpanded(key, true);
                    else if (kind === "heading" || kind === "group") pane.sidebar.setExpanded(key, true);
                    else if (here && here.body && here.body.expanded) step(1);
                    break;
                case Qt.Key_Left:
                    if (kind === "tiles") pane.tileCursor = Math.max(0, pane.tileCursor - 1);
                    else if (kind === "heading" || kind === "group") pane.sidebar.setExpanded(key, false);
                    else if (here && here.body && here.body.expanded) pane.sidebar.setExpanded(key, false);
                    else if (here && here.model.depth > 0) {
                        for (let i = pane.cursor - 1; i >= 0; --i) {
                            const it = list.itemAtIndex(i);
                            if (it && it.model.depth < here.model.depth) { pane.cursor = i; break; }
                        }
                    }
                    break;
                case Qt.Key_Return:
                case Qt.Key_Enter:
                    pane.sidebar.activate(kind === "tiles" ? tileKey() : key);
                    if (kind !== "heading" && kind !== "group") pane.leaveRequested();
                    break;
                case Qt.Key_Space: pane.sidebar.toggle(key); break;
                case Qt.Key_Menu:
                case Qt.Key_F10:
                    if (e.key === Qt.Key_F10 && !(e.modifiers & Qt.ShiftModifier)) return;
                    if (here) pane.openMenu(kind === "tiles" ? tileKey() : key, here, 24, here.height / 2);
                    break;
                case Qt.Key_F2: pane.startRename(kind === "tiles" ? tileKey() : key); break;
                case Qt.Key_Delete: pane.sidebar.takeOff(kind === "tiles" ? tileKey() : key); break;
                case Qt.Key_Escape: pane.leaveRequested(); break;
                default: return;
                }
                e.accepted = true;
            }
        }

        SidebarFoot {
            Layout.fillWidth: true
            look: pane.look
            settingsOpen: pane.settingsOpen
            onSettingsClicked: pane.settingsClicked()
            recycle: !!pane.sidebar && pane.sidebar.recycleInFoot
            dropping: pane.dropKey === "foot:recycle"
            onRecycleClicked: pane.trashRequested()
            onRecycleMenu: (item, x, y) => pane.openMenu("foot:recycle", item, x, y)
            onDragOver: drag => {
                const a = pane.dropActionFor("foot:recycle", drag);
                drag.accepted = a !== "";
                pane.dropKey = a !== "" ? "foot:recycle" : "";
                if (a !== "") drag.action = pane.dragActionOf(a);
            }
            onDragLeft: pane.dropKey = ""
            onDropped: drop => {
                pane.dropKey = "";
                if (pane.dropNow("foot:recycle", drop, -1)) drop.accept();
            }
        }
    }

    // the right edge: dragged, the column takes that width; double-clicked, its default (sidebar_edge.rs)
    MouseArea {
        objectName: "sidebar-edge"
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: pane.look.edgeGrip
        cursorShape: Qt.SizeHorCursor
        property real startX: 0
        property int startWidth: 0
        onPressed: mouse => { startX = mapToItem(null, mouse.x, 0).x; startWidth = pane.width; }
        onPositionChanged: mouse => {
            if (!pressed || !pane.sidebar)
                return;
            const w = Math.round(startWidth + mapToItem(null, mouse.x, 0).x - startX);
            // dragged narrower than it goes, it collapses to its icons; dragged out of them, it opens (Arke #772)
            if (!pane.railed && w < pane.look.minWidth - 60) pane.setRailed(true);
            else if (pane.railed && w > pane.look.minWidth) pane.sidebar.railed = false;
            else if (!pane.railed) pane.sidebar.width = w;
        }
        onDoubleClicked: if (pane.sidebar) { pane.sidebar.railed = false; pane.sidebar.width = pane.look.defaultWidth; }
    }

    Menu {
        id: menu
        onTriggered: id => { if (id && pane.sidebar) pane.sidebar.trigger(pane.menuKey, id); }
    }
    InlineRename {
        id: editor
        onCommitted: text => { pane.sidebar.rename(pane.renameKey, text); pane.renameKey = ""; if (hadFocus) list.forceActiveFocus(); }
        onCanceled: { pane.renameKey = ""; if (hadFocus) list.forceActiveFocus(); }
    }
    AddNetworkDialog { id: net; sidebar: pane.sidebar }
    ConfirmDialog {
        id: confirm
        property string key: ""
        property string action: ""
        danger: action === "emptyTrash"
        onAccepted: pane.sidebar.trigger(key, action + ":yes")
    }
    FileDialog {
        id: iconPicker
        property string path: ""
        title: qsTr("选择图标")
        nameFilters: [qsTr("图标和图片") + " (*.png *.svg *.svgz *.jpg *.jpeg *.ico *.xpm *.webp)"]
        onAccepted: pane.sidebar.setFavoriteIcon(path, selectedFile.toString())
    }
    Toaster { id: toaster }
}
