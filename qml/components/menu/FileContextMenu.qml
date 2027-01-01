// The file manager's context menu (Arke crates/app/src/explorer/menu/build.rs, render.rs, access.rs): the rows
// FileActions.menu() gives, drawn by HX-UI's Menu, and Arke's icon row 剪切 复制 重命名 删除 at the bottom (build.rs:
// 1069-1085; render.rs:575 icon above label). Shift+click on 删除 deletes for good. A letter typed while it is open
// runs or opens the row whose access key it is (access.rs access_hit, asked of the host through `accessHit`).
// The host gives the entries and runs what comes back: triggered(id, shift)
import QtQuick
import QtQuick.Layouts
import HxUi

Menu {
    id: menu
    property var entries: []
    // (path, letter, highlighted, shift) → { kind: nothing | run | open | move, row, id }; unset: no access keys
    property var accessHit: null
    signal run(string id, bool shift)
    // look
    property int iconButtonSize: 44
    property int iconSize: 16

    readonly property var iconRow: (entries || []).find(e => e && e.actions) || null
    // the rows with their access key written after the text, as Chinese writes it (access.rs writes_key_after)
    function labelled(list) {
        return (list || []).filter(e => e && !e.actions).map(e => {
            if (e.separator) return e;
            const o = Object.assign({}, e);
            if (o.access && !(o.accessAt >= 0))
                o.text = o.text + "(" + o.access + ")";
            if (o.children) o.children = labelled(o.children);
            return o;
        });
    }
    model: labelled(entries)
    onTriggered: id => menu.run(id, false)

    // the icon row, made again after each model: the last item
    property Item rowItem: null
    onEntriesChanged: Qt.callLater(placeRow)
    function placeRow() {
        if (rowItem) { menu.removeItem(rowItem); rowItem = null; }
        if (!iconRow) return;
        rowItem = rowComponent.createObject(menu, { buttons: iconRow.buttons || [] });
        menu.addItem(rowItem);
    }
    Component {
        id: rowComponent
        Item {
            id: row
            property var buttons: []
            implicitWidth: buttonsRow.implicitWidth + Theme.space2 * 2
            implicitHeight: menu.iconButtonSize + Theme.space1 * 2
            RowLayout {
                id: buttonsRow
                anchors.centerIn: parent
                spacing: Theme.space1
                Repeater {
                    model: row.buttons
                    delegate: Rectangle {
                        id: b
                        required property var modelData
                        readonly property bool on: modelData.enabled !== false
                        implicitWidth: menu.iconButtonSize
                        implicitHeight: menu.iconButtonSize
                        Layout.preferredWidth: implicitWidth
                        Layout.preferredHeight: implicitHeight
                        radius: Theme.radiusMd
                        color: tap.pressed ? Theme.pressed : hover.hovered && on ? Theme.popoverHover : "transparent"
                        Icon {
                            anchors.centerIn: parent
                            name: b.modelData.icon
                            size: menu.iconSize
                            color: !b.on ? Theme.textFaint : b.modelData.danger ? Theme.destructive : Theme.popoverForeground
                        }
                        HoverHandler { id: hover }
                        Tooltip { text: b.modelData.text + (b.modelData.shortcut ? "  " + b.modelData.shortcut : ""); shown: hover.hovered }
                        TapHandler {
                            id: tap
                            enabled: b.on
                            // Shift+click on 删除: 永久删除 (FileActions.trigger's shift)
                            onTapped: { menu.run(b.modelData.id, (tap.point.modifiers & Qt.ShiftModifier) !== 0); menu.dismiss(); }
                        }
                    }
                }
            }
        }
    }

    // access keys: A-Z and 0-9 while open, Shift+ the same backwards (menu/keys.rs:225-259, access.rs access_hit,
    // shift_hit). The level typed in is the open submenu, else the menu: Open opens a submenu on its first row
    // (enter_submenu), Move highlights, Run runs. Each submenu gets its own keys (a submenu is a popup of its own)
    readonly property string letters: "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
    function openSubmenu() {
        for (let i = 0; i < menu.count; ++i) {
            const m = menu.menuAt(i);
            if (m && m.opened)
                return { menu: m, row: i };
        }
        return null;
    }
    function enterSubmenu(row) {
        const sub = menu.menuAt(row), it = menu.itemAt(row);
        if (!sub || !it)
            return;
        menu.currentIndex = row;
        sub.popup(it, it.width, 0);
        sub.currentIndex = 0;
    }
    function pressAccess(letter, shift) {
        if (!menu.accessHit)
            return;
        const open = openSubmenu();
        const level = open ? (menu.model[open.row] || {}) : null;
        const hit = menu.accessHit(level ? level.id || "" : "", letter, open ? open.menu.currentIndex : menu.currentIndex, shift);
        if (hit.kind === "run") { menu.run(hit.id, false); menu.dismiss(); }
        else if (hit.kind === "open" && !open) enterSubmenu(hit.row);
        else if (hit.kind === "move" || hit.kind === "open") (open ? open.menu : menu).currentIndex = hit.row;
    }
    Component {
        id: keysComponent
        Instantiator {
            id: keys
            property var host: null // the popup these keys are for: the menu or one of its submenus
            model: menu.accessHit ? menu.letters.length * 2 : 0
            delegate: Shortcut {
                required property int index
                readonly property string letter: menu.letters.charAt(index % menu.letters.length)
                readonly property bool shift: index >= menu.letters.length
                enabled: !!keys.host && keys.host.opened && (keys.host !== menu || !menu.openSubmenu())
                sequence: (shift ? "Shift+" : "") + letter
                onActivated: menu.pressAccess(letter, shift)
            }
        }
    }
    Component.onCompleted: keysComponent.createObject(menu, { host: menu })
    // after each model the submenus are new: keys for each
    onModelChanged: Qt.callLater(keySubmenus)
    property var keyed: [] // the submenus that have their keys (they go with their submenu)
    function keySubmenus() {
        const now = [];
        for (let i = 0; i < menu.count; ++i) {
            const m = menu.menuAt(i);
            if (!m)
                continue;
            if (keyed.indexOf(m) < 0)
                keysComponent.createObject(m, { host: m });
            now.push(m);
        }
        keyed = now;
    }
}
