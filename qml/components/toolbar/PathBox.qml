// The path bar as Arke draws it (crates/app/src/explorer/path_bar.rs; docs/arke-parity/pathbar-toolbar.md, section P):
// one field with the leading › (Documents, the drives with their free space, the network places), the crumbs with a ›
// before each that lists the folders beside it, the levels that do not fit folded into "…", the trailing › with the
// subfolders, a blank end that starts typing (Ctrl+L, Alt+D), and the ⌄ at its end with the recent locations (Alt+↓,
// F4). Typing shows the matching folders under it: ↑↓ choose, Tab completes, Enter goes. Right click: copy address,
// copy as path, edit address, clear history. A crumb opens its folder; Ctrl or the middle button a new tab; it takes
// files dropped on it, and a drag resting on it for springDelay opens it (spring.rs, a thin bar fills meanwhile;
// path_bar.rs:1968 `spring_bar`). All state is `model` (a PathBarModel); this file only draws it and passes events back.
// Standalone: PathBox { model: PathBarModel { folder: "/home" } } (tst_toolbar loads it so)
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

Item {
    id: box
    // ── what it shows and does: a PathBarModel, and the places for the leading › ──
    property var model: null
    property var thisPc: []
    property var network: []
    property string resultsTag: "" // "“x”的搜索结果" in place of the trailing › while search results show (#562)
    // the tabs in the title bar (Arke explorer/path_bar.rs:1358-1360, top_bar.rs:817 `path_search_magnifier`): a
    // magnifier ends the bar; it (or Ctrl+F) turns the same box into the search box (searchRequested)
    property bool searchButton: false
    readonly property bool editing: !!model && model.editing
    // ── looks (Arke theme.rs: h_ctl 32, s_4 padding, r_8, fs_14 / fs_15 semibold for the current folder) ──
    property int barHeight: 32
    property int crumbPad: 6
    property int chevronWidth: 20
    property int blankMin: 40
    property int blankTight: 8
    property int crumbFont: Theme.fontBody
    property int currentFont: Theme.fontBody + 1
    property color fill: Theme.dark ? Theme.muted : Theme.card
    property color line: editing ? Theme.ring : Theme.input
    // a drag held over a crumb opens it after this long (drop_policy.rs:244 SPRING_DELAY)
    property int springDelay: 800

    signal newTabRequested(string path, bool activate)
    signal folderMenuRequested(string path, real x, real y)
    signal filesDropped(string path, var urls, int action)
    signal done() // the keyboard leaves the bar: back to the list (path_bar.rs:727)
    signal tabOut() // Tab with nothing to complete: the next stop (path_bar.rs:981)
    signal clearRecentRequested() // "清除历史记录" (menu/commands.rs:232): Picker.clearRecentLocations()
    signal searchRequested() // the magnifier at the bar's end (searchButton)

    function parentOf(p) { const i = p.lastIndexOf("/"); return i <= 0 ? "/" : p.slice(0, i); }
    function edit() { if (model) model.edit(); }
    function leave() { if (model) model.leave(); menu.close(); done(); }
    function showRecent(keys) {
        if (model && model.editing) model.leave(); // the list takes the keyboard (path_bar.rs:804)
        menu.show("recent", recentButton, (model ? model.recentRows : []).map(r => ({ id: r.path, text: r.text, icon: "folder", tip: r.tip }))
                  .concat(model && model.recentRows.length ? [{ separator: true }, { id: "-clear", text: qsTr("清除历史记录"), icon: "trash" }] : []),
                  keys, "");
    }

    implicitHeight: barHeight
    implicitWidth: 360

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusMd
        color: box.fill
        border.width: 1
        border.color: hover.hovered && !box.editing ? Theme.borderStrong : box.line
    }
    HoverHandler { id: hover }

    // ── at rest: the crumbs ──
    Item {
        id: rest
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        visible: !box.editing

        // measuring: each crumb's width with its leading ›, and the "…" piece (path_bar.rs:1015 `crumb_widths`)
        TextMetrics { id: tm; font.pixelSize: box.crumbFont }
        TextMetrics { id: tmCurrent; font.pixelSize: box.currentFont; font.weight: Font.DemiBold }
        readonly property var widths: {
            const labels = box.model ? box.model.labels : [];
            return labels.map((label, i) => {
                const m = i === labels.length - 1 ? tmCurrent : tm;
                m.text = label;
                return (i > 0 ? box.chevronWidth : 0) + Math.ceil(m.advanceWidth) + box.crumbPad * 2;
            });
        }
        readonly property real room: width - lead.width - tail.width - recentButton.width - (searchIcon.visible ? searchIcon.width : 0)
                                     - tag.width - box.blankTight
        // the levels that fold into "…" (path_bar.rs:1151 `crumbs_to_hide`), from the middle outwards
        readonly property var fit: box.model ? box.model.fit(widths, room - (box.blankMin - box.blankTight), box.chevronWidth + 24,
                                                             box.blankMin - box.blankTight) : ({ from: -1, to: -1 })
        function hidden(i) { return fit.from >= 0 && i >= fit.from && i < fit.to; }

        MouseArea {
            // the blank end and anything the crumbs leave: a click types (path_bar.rs:1366); right click, the bar's menu
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.IBeamCursor
            hoverEnabled: true
            onClicked: e => {
                if (e.button === Qt.RightButton) { if (box.model && box.model.lone === "") barMenu.popup(); }
                else box.edit();
            }
            B.ToolTip.visible: containsMouse && mouseX > row.x + row.width
            B.ToolTip.text: qsTr("单击以输入路径（Ctrl+L）")
            B.ToolTip.delay: 600
        }

        Row {
            id: row
            height: parent.height
            Chevron {
                id: lead
                // the › before the first crumb: Documents, the drives, the network places (path_bar.rs:1220 `roots_chevron`)
                visible: !!box.model && (box.model.count > 0 || box.model.lone !== "")
                open: menu.kind === "roots" && menu.opened
                onClicked: menu.show("roots", lead, box.model.roots(box.thisPc, box.network).map(r => ({
                                id: r.path, text: r.text, icon: r.icon, shortcut: r.detail || "",
                                checkable: !!r.current, checked: !!r.current })), false, "")
            }
            Crumb {
                // what is no folder (the recent files): one crumb that is no link (path_bar.rs:1933 `lone_crumb`)
                visible: !!box.model && box.model.lone !== ""
                label: box.model ? box.model.lone : ""
                current: true
                fontSize: box.currentFont
                onLeftClicked: box.edit()
            }
            Repeater {
                id: crumbs
                model: box.model
                delegate: Row {
                    id: piece
                    required property string label
                    required property string path
                    required property bool last
                    required property int index
                    readonly property bool moreHere: rest.fit.from >= 0 && index === rest.fit.to
                    readonly property string firstHidden: moreHere ? box.model.levels(rest.fit.from, rest.fit.from + 1)[0].path : ""
                    height: row.height
                    visible: !rest.hidden(index)
                    Chevron {
                        // before the "…": the folders beside the first folded level
                        id: moreChevron
                        visible: piece.moreHere && rest.fit.from > 0
                        open: menu.kind === "level" && menu.opened && menu.current === piece.firstHidden
                        onClicked: menu.list("level", moreChevron, box.parentOf(piece.firstHidden), piece.firstHidden)
                    }
                    Crumb {
                        // the collapsed levels: listed for a jump (path_bar.rs:1800 `more_piece`)
                        id: more
                        visible: piece.moreHere
                        label: "…"
                        muted: true
                        onLeftClicked: menu.show("more", more, box.model.levels(rest.fit.from, rest.fit.to)
                                                 .map(r => ({ id: r.path, text: r.text, icon: r.icon })), false, "")
                    }
                    Chevron {
                        // the › before a crumb lists the folders of the level to its left, this one in bold (path_bar.rs:1462)
                        id: chevron
                        visible: piece.index > 0
                        open: menu.kind === "level" && menu.opened && menu.current === piece.path
                        onClicked: menu.list("level", chevron, box.parentOf(piece.path), piece.path)
                    }
                    Crumb {
                        label: piece.label
                        path: piece.path
                        current: piece.last
                        fontSize: piece.last ? box.currentFont : box.crumbFont
                        maxWidth: Math.max(48, rest.room - 80)
                        // Ctrl: a new tab, in front with Shift too, as a link in a browser (path_bar.rs:2011)
                        onLeftClicked: mods => {
                            if (mods & Qt.ControlModifier) box.newTabRequested(piece.path, !!(mods & Qt.ShiftModifier));
                            else if (!piece.last) { box.model.open(piece.path); box.done(); }
                        }
                        // the middle button: a new tab, in front with Ctrl (path_bar.rs:2021)
                        onMiddleClicked: mods => box.newTabRequested(piece.path, !!(mods & Qt.ControlModifier))
                        // the folder's own menu, not the bar's (path_bar.rs:1990)
                        onMenuRequested: (x, y) => box.folderMenuRequested(piece.path, x, y)
                        onDropped: (urls, action) => box.filesDropped(piece.path, urls, action)
                        onSprung: box.model.open(piece.path)
                    }
                }
            }
            Rectangle {
                id: tag
                // search results in place of the folder say so (path_bar.rs:1044 `path_tag`)
                visible: box.resultsTag !== ""
                width: visible ? tagText.implicitWidth + 16 : 0
                height: 22
                anchors.verticalCenter: parent.verticalCenter
                radius: Theme.radiusSm
                color: Theme.brandSoft
                Text { id: tagText; anchors.centerIn: parent; text: box.resultsTag; color: Theme.foreground; font.pixelSize: Theme.fontSmall }
            }
            Chevron {
                id: tail
                // the subfolders of the folder shown (path_bar.rs:1235 `tail_chevron`)
                visible: !!box.model && box.model.count > 0 && box.resultsTag === "" && box.model.lone === ""
                open: menu.kind === "tail" && menu.opened
                onClicked: menu.list("tail", tail, box.model.folder, "")
            }
        }

        IconButton {
            id: recentButton
            objectName: "recentLocations"
            anchors.right: searchIcon.visible ? searchIcon.left : parent.right
            anchors.verticalCenter: parent.verticalCenter
            size: 24
            iconSize: 14
            iconName: menu.kind === "recent" && menu.opened ? "chevron-up" : "chevron-down"
            tip: qsTr("最近的位置（Alt+↓）")
            focusPolicy: Qt.NoFocus
            onClicked: box.showRecent(false)
        }
        IconButton {
            // after the recent locations, the bar's last control (path_bar.rs:1407-1410)
            id: searchIcon
            objectName: "pathSearch"
            visible: box.searchButton
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            size: 24
            iconSize: 14
            iconName: "search"
            tip: qsTr("搜索（Ctrl+F）")
            focusPolicy: Qt.NoFocus
            onClicked: box.searchRequested()
        }
    }

    // ── typing a path ──
    B.TextField {
        id: field
        objectName: "pathField"
        anchors.fill: parent
        anchors.rightMargin: 28
        visible: box.editing
        leftPadding: 10
        verticalAlignment: TextInput.AlignVCenter
        font.pixelSize: Theme.fontBody
        color: Theme.foreground
        selectionColor: Theme.brandSoft
        selectedTextColor: Theme.foreground
        placeholderText: qsTr("输入路径，例如 /usr/share 或 ~/下载")
        placeholderTextColor: Theme.textFaint
        background: Item {}
        text: box.model ? box.model.text : ""
        onTextEdited: if (box.model) box.model.text = text
        onVisibleChanged: if (visible) { forceActiveFocus(); selectAll(); }
        onActiveFocusChanged: if (!activeFocus && box.editing && !menu.opened) Qt.callLater(() => { if (!field.activeFocus) box.model.leave(); })
        Keys.onPressed: e => {
            const m = box.model;
            if (e.key === Qt.Key_Escape) { box.leave(); e.accepted = true; }
            else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { m.accept(); box.done(); e.accepted = true; }
            else if (e.key === Qt.Key_Up) { m.move(false); e.accepted = true; }
            else if (e.key === Qt.Key_Down && !(e.modifiers & Qt.AltModifier)) { m.move(true); e.accepted = true; }
            else if ((e.key === Qt.Key_Down && (e.modifiers & Qt.AltModifier)) || e.key === Qt.Key_F4) { box.showRecent(true); e.accepted = true; }
            else if (e.key === Qt.Key_Tab) {
                if (!m.tab()) { box.leave(); box.tabOut(); }
                else field.cursorPosition = field.text.length;
                e.accepted = true;
            }
        }
    }
    IconButton {
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        visible: box.editing
        size: 24
        iconSize: 14
        iconName: "chevron-down"
        tip: qsTr("最近的位置（Alt+↓）")
        focusPolicy: Qt.NoFocus
        onClicked: box.showRecent(false)
    }
    // the folders offered while typing (path_bar.rs:1754 `render_suggestions`)
    B.Popup {
        id: suggest
        y: box.height + 4
        width: box.width
        padding: 4
        visible: box.editing && !!box.model && box.model.suggestions.length > 0 && field.activeFocus
        closePolicy: B.Popup.NoAutoClose
        background: Rectangle { radius: Theme.radiusMd; color: Theme.popover; border.color: Theme.border }
        contentItem: Column {
            spacing: 0
            Repeater {
                model: box.model ? box.model.suggestions : []
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: suggest.width - 8
                    height: 28
                    radius: Theme.radiusSm
                    color: index === box.model.highlighted ? Theme.popoverHover : ma.containsMouse ? Theme.hover : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        spacing: 8
                        Icon { name: "folder"; size: 14; color: Theme.mutedForeground }
                        Text { Layout.fillWidth: true; text: modelData.name; elide: Text.ElideRight; color: Theme.popoverForeground; font.pixelSize: Theme.fontBody }
                    }
                    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; onClicked: { box.model.open(modelData.path); box.done(); } }
                }
            }
            Text {
                text: qsTr("↑↓ 选择 · Tab 补全 · Enter 前往")
                color: Theme.textFaint
                font.pixelSize: Theme.fontCaption
                leftPadding: 8
                topPadding: 4
                bottomPadding: 2
            }
        }
    }

    // the › / "…" / drive / recent menus (one at a time; path_bar.rs:528 `open_path_popup`)
    Menu {
        id: menu
        property string kind: ""
        property string current: ""
        property int request: -1
        function show(k, under, rows, keys, cur) {
            kind = k;
            current = cur;
            model = rows.length ? rows : [{ id: "", text: k === "recent" ? qsTr("没有最近的位置") : qsTr("没有文件夹"), enabled: false }];
            popup(under, 0, under.height);
            if (keys) currentIndex = 0;
        }
        function list(k, under, dir, cur) {
            kind = k;
            current = cur;
            request = box.model.listFolders(dir, cur);
            pendingUnder = under;
        }
        property Item pendingUnder: null
        onTriggered: id => {
            if (id === "-clear") box.clearRecentRequested();
            else if (id !== "") { box.model.open(id); box.done(); }
        }
    }
    Connections {
        target: box.model
        function onFoldersListed(request, dir, rows, currentRow) {
            if (request !== menu.request || !menu.pendingUnder) return;
            menu.show(menu.kind, menu.pendingUnder, rows.map(r => ({ id: r.path, text: r.text, icon: "folder", checkable: r.current, checked: r.current })),
                      false, menu.current);
            if (currentRow >= 0) menu.currentIndex = currentRow;
            menu.pendingUnder = null;
        }
    }
    // right click on the bar (menu/build.rs:1091): 复制地址 / 复制为路径 / 编辑地址 / 清除历史记录
    Menu {
        id: barMenu
        model: [{ id: "copyAddress", text: qsTr("复制地址"), icon: "copy" },
                { id: "copyAsPath", text: qsTr("复制为路径"), icon: "clipboard", shortcut: "Ctrl+Shift+C" },
                { id: "edit", text: qsTr("编辑地址"), icon: "pencil", shortcut: "Ctrl+L" },
                { separator: true },
                { id: "clear", text: qsTr("清除历史记录"), icon: "trash" }]
        onTriggered: id => {
            if (id === "copyAddress") box.model.copyAddress();
            else if (id === "copyAsPath") box.model.copyAsPath();
            else if (id === "edit") box.edit();
            else if (id === "clear") box.clearRecentRequested();
        }
    }

    // a › of the bar: turns to ⌄ while its menu is open (path_bar.rs:2116 `chevron`)
    component Chevron: B.AbstractButton {
        id: chev
        property bool open: false
        width: visible ? box.chevronWidth : 0
        height: 24
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        background: Rectangle { radius: Theme.radiusSm; color: chev.hovered || chev.open ? Theme.hover : "transparent" }
        contentItem: Item {
            Icon {
                anchors.centerIn: parent
                name: "chevron-right"
                size: 14
                rotation: chev.open ? 90 : 0
                color: Theme.textFaint
                Behavior on rotation { NumberAnimation { duration: Theme.durFast } }
            }
        }
    }
    // a crumb: opens its folder; the current one larger and semibold (path_bar.rs:1954 `crumb_piece`)
    component Crumb: Rectangle {
        id: crumb
        property string label
        property string path: ""
        property bool current: false
        property bool muted: false
        property int fontSize: box.crumbFont
        property real maxWidth: 100000
        signal leftClicked(int mods)
        signal middleClicked(int mods)
        signal menuRequested(real x, real y)
        signal dropped(var urls, int action)
        signal sprung() // a drag rested on it for springDelay (spring.rs `fire`, Action::Open)
        height: 26
        width: visible ? Math.min(text.implicitWidth + box.crumbPad * 2, maxWidth) : 0
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        radius: Theme.radiusSm
        color: drop.containsDrag ? Theme.brandSoft : area.containsMouse ? Theme.hover : "transparent"
        Text {
            id: text
            anchors.fill: parent
            anchors.leftMargin: box.crumbPad
            anchors.rightMargin: box.crumbPad
            text: crumb.label
            elide: Text.ElideMiddle
            color: crumb.current || area.containsMouse ? Theme.foreground : (crumb.muted ? Theme.textFaint : Theme.mutedForeground)
            font.pixelSize: crumb.fontSize
            font.weight: crumb.current ? Font.DemiBold : Font.Normal
            verticalAlignment: Text.AlignVCenter
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
            onClicked: e => {
                if (e.button === Qt.MiddleButton) crumb.middleClicked(e.modifiers);
                else if (e.button === Qt.RightButton) { if (crumb.path !== "") { const p = mapToItem(null, e.x, e.y); crumb.menuRequested(p.x, p.y); } }
                else crumb.leftClicked(e.modifiers);
            }
        }
        DropArea {
            // a folder of the path takes what is dropped on it (path_bar.rs:1963)
            id: drop
            anchors.fill: parent
            enabled: crumb.path !== "" && !crumb.current
            keys: ["text/uri-list"]
            onDropped: d => { if (d.hasUrls) { crumb.dropped(d.urls, d.proposedAction); d.accept(d.proposedAction); } }
        }
        // the countdown: moving away before it fills cancels, so a brush-past does not jump in (spring.rs:9-11)
        Timer {
            objectName: "springTimer"
            interval: box.springDelay
            running: drop.containsDrag
            onTriggered: crumb.sprung()
        }
        Rectangle {
            // the thin bar along the bottom that fills over the delay (spring.rs:337 `bar`)
            objectName: "springBar"
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            height: 2
            radius: 1
            color: Theme.brand
            visible: drop.containsDrag
            width: 0
            NumberAnimation on width {
                running: drop.containsDrag
                from: 0
                to: crumb.width
                duration: box.springDelay
            }
        }
    }
}
