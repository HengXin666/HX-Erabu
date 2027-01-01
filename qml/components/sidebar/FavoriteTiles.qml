// The favorite tiles' grid as Arke lays it out (crates/app/src/workspace/sidebar/tiles.rs:617 `split_tiles`):
// never more a row than leave each name 56 px, four at most, two at least; where both four and three fit, the one
// whose last row is fuller (six go three and three). A tile is its icon over its name, 56 px tall with the larger
// icon at three or fewer a row (48 px otherwise), no fill at rest; the current place and the hovered one are filled.
// A tile drags among the others to reorder (Arke sidebar/pin_drag.rs), and dropped outside the sidebar it leaves the
// favorites (`takenOff`, with Undo); files dropped on a tile go into its folder. While files are dragged over the
// tiles, an "添加到收藏夹" slot shows after the last one (Arke tiles.rs:487 `render_add_favorite_slot`); let go there,
// the folders join the tiles at the end (`tiles:gap`, tiles.rs:476)
import QtQuick
import QtQuick.Controls.Basic as B
import HxUi

Column {
    id: grid
    property SidebarLook look: SidebarLook {}
    property var model: []          // {key, path, label, icon, themeIcon, tooltip, gone}
    property string current: ""
    property int cursor: -1         // the tile the keyboard is on
    property string dropKey: ""     // the tile a drag would drop into
    signal opened(string key)
    signal middleOpened(string key)
    signal menuRequested(string key, var item, real x, real y)
    signal moved(string path, int to)
    signal takenOff(string key)
    // files dragged over a tile, let go on one: the sidebar says what the drop does
    signal dragOver(string key, var drag)
    signal dropped(string key, var drop)
    signal dragLeft()
    property bool offering: false   // files are over the tiles: the add slot shows
    readonly property string gapKey: "tiles:gap"

    readonly property int gap: look.tileGap
    function textWidth(n) { return (width - gap * (n - 1)) / n - gap * 2; }
    function lastRowFill(count, n) { const r = count % n; return r === 0 ? 12 : r * 12 / n; }
    readonly property int perRow: {
        const count = model.length;
        if (textWidth(look.tilesMostPerRow) >= look.tileTextMin)
            return lastRowFill(count, 3) > lastRowFill(count, 4) ? 3 : 4;
        return textWidth(3) >= look.tileTextMin ? 3 : 2;
    }
    readonly property bool large: perRow <= 3
    function tileAt(i) { return tiles.itemAt(i); }
    function indexOfPath(path) {
        for (let i = 0; i < model.length; ++i)
            if (model[i].path === path) return i;
        return -1;
    }

    spacing: gap
    function over() { offering = true; unoffer.stop(); }
    Timer { id: unoffer; interval: 250; onTriggered: grid.offering = false }
    Grid {
      id: cells
      width: grid.width
      columns: grid.perRow
      spacing: grid.gap
      Repeater {
        id: tiles
        model: grid.model
        delegate: B.AbstractButton {
            id: tile
            required property var modelData
            required property int index
            readonly property bool here: grid.current === modelData.path
            width: (grid.width - grid.gap * (grid.perRow - 1)) / grid.perRow
            height: grid.large ? grid.look.tileHeightLarge : grid.look.tileHeightSmall
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            text: modelData.label
            opacity: modelData.gone ? 0.55 : 1
            Accessible.role: Accessible.ListItem
            Accessible.name: text
            onClicked: grid.opened(modelData.key)
            background: Rectangle {
                radius: grid.look.tileRadius
                color: grid.dropKey === tile.modelData.key ? grid.look.dropWash
                       : tile.here ? grid.look.marked : tile.hovered ? grid.look.hover : "transparent"
                border.width: grid.dropKey === tile.modelData.key ? 1 : 0
                border.color: grid.look.accent
                FocusRing { shown: grid.cursor === tile.index; radius: grid.look.tileRadius + 3 }
            }
            contentItem: Column {
                spacing: grid.large ? 4 : 2
                topPadding: (tile.height - (grid.large ? grid.look.tileIconLarge : grid.look.tileIconSmall) - label.height - spacing) / 2
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: grid.large ? grid.look.tileIconLarge : grid.look.tileIconSmall
                    height: width
                    Icon {
                        anchors.centerIn: parent
                        visible: own.status !== Image.Ready
                        name: tile.modelData.icon
                        size: parent.width
                        color: tile.here || tile.hovered ? grid.look.ink : grid.look.muted
                    }
                    Image {
                        id: own
                        anchors.fill: parent
                        visible: status === Image.Ready
                        source: !tile.modelData.themeIcon ? "" : tile.modelData.themeIcon.startsWith("/")
                                ? "file://" + tile.modelData.themeIcon : "image://erabu-icon/" + tile.modelData.themeIcon
                        sourceSize: Qt.size(width * 2, height * 2)
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                    }
                }
                Text {
                    id: label
                    width: tile.width - grid.gap * 2
                    x: grid.gap
                    horizontalAlignment: Text.AlignHCenter
                    text: tile.text
                    elide: Text.ElideRight
                    font.pixelSize: grid.look.smallFontSize
                    color: tile.here || tile.hovered ? grid.look.ink : grid.look.muted
                }
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: (ev, button) => grid.menuRequested(tile.modelData.key, tile, ev.position.x, ev.position.y)
            }
            TapHandler {
                acceptedButtons: Qt.MiddleButton
                onTapped: grid.middleOpened(tile.modelData.key)
            }
            Tooltip { text: tile.modelData.tooltip || tile.modelData.path; shown: tile.hovered && !drag.active }

            // reordering: the tile follows the pointer; let go over another tile it takes that one's place, let go
            // outside the sidebar it leaves the favorites
            DragHandler {
                id: drag
                target: null
                onActiveChanged: {
                    if (active)
                        return;
                    const p = tile.mapToItem(cells, centroid.position.x, centroid.position.y);
                    const over = cells.childAt(p.x, p.y);
                    const outside = p.x > grid.width + 40 || p.x < -40;
                    if (over && over !== tile && over.index !== undefined)
                        grid.moved(tile.modelData.path, over.index);
                    else if (outside)
                        grid.takenOff(tile.modelData.key);
                }
            }
            DropArea {
                anchors.fill: parent
                keys: ["text/uri-list"]
                onEntered: drag => { grid.over(); grid.dragOver(tile.modelData.key, drag); }
                onPositionChanged: drag => grid.dragOver(tile.modelData.key, drag)
                onExited: { unoffer.restart(); grid.dragLeft(); }
                onDropped: drop => { grid.offering = false; grid.dropped(tile.modelData.key, drop); }
            }
        }
      }
    }
    // the add slot: its own row under the tiles, so its name is never cut (tiles.rs:534)
    Rectangle {
        id: slot
        objectName: "tiles-add-slot"
        visible: grid.offering
        width: grid.width
        height: grid.look.rowHeight
        radius: grid.look.tileRadius
        color: grid.dropKey === grid.gapKey ? grid.look.dropWash : "transparent"
        border.width: 1
        border.color: grid.dropKey === grid.gapKey ? grid.look.accent : grid.look.line
        Row {
            anchors.centerIn: parent
            spacing: grid.look.gap
            Icon { name: "plus"; size: grid.look.iconSize; color: grid.look.muted; anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: qsTr("添加到收藏夹")
                color: grid.look.muted
                font.pixelSize: grid.look.smallFontSize
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        DropArea {
            anchors.fill: parent
            keys: ["text/uri-list"]
            onEntered: drag => { grid.over(); grid.dragOver(grid.gapKey, drag); }
            onPositionChanged: drag => grid.dragOver(grid.gapKey, drag)
            onExited: { unoffer.restart(); grid.dragLeft(); }
            onDropped: drop => { grid.offering = false; grid.dropped(grid.gapKey, drop); }
        }
    }
}
