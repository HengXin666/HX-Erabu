// The favorite tiles' grid as Arke lays it out (crates/app/src/workspace/sidebar/tiles.rs:617 `split_tiles`):
// never more a row than leave each name 56 px, four at most, two at least; where both four and three fit, the one
// whose last row is fuller (six go three and three). A tile is its icon over its name, 56 px tall with the larger
// icon at three or fewer a row (48 px otherwise), no fill at rest; the current place and the hovered one are filled
import QtQuick
import QtQuick.Controls.Basic as B
import HxUi
import HxErabu

Grid {
    id: grid
    property var model: []
    property string current: ""
    signal opened(string path)

    readonly property int gap: 4
    function textWidth(n) { return (width - gap * (n - 1)) / n - gap * 2; }
    function lastRowFill(count, n) { const r = count % n; return r === 0 ? 12 : r * 12 / n; }
    readonly property int perRow: {
        const count = model.length;
        if (textWidth(4) >= 56)
            return lastRowFill(count, 3) > lastRowFill(count, 4) ? 3 : 4;
        return textWidth(3) >= 56 ? 3 : 2;
    }
    readonly property bool large: perRow <= 3

    columns: perRow
    spacing: gap
    Repeater {
        model: grid.model
        delegate: B.AbstractButton {
            id: tile
            required property var modelData
            readonly property bool here: grid.current === modelData.path
            width: (grid.width - grid.gap * (grid.perRow - 1)) / grid.perRow
            height: grid.large ? 56 : 48
            hoverEnabled: true
            text: modelData.label
            Accessible.role: Accessible.ListItem
            Accessible.name: text
            onClicked: grid.opened(modelData.path)
            background: Rectangle {
                radius: 8
                color: tile.here ? Theme.brandSoft : tile.hovered ? Theme.hover : "transparent"
                FocusRing { shown: tile.visualFocus; radius: 11 }
            }
            contentItem: Column {
                spacing: grid.large ? 4 : 2
                topPadding: (tile.height - (grid.large ? 20 : 18) - label.height - spacing) / 2
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: tile.modelData.icon
                    size: grid.large ? 20 : 18
                    color: tile.here || tile.hovered ? Theme.foreground : Theme.mutedForeground
                }
                Text {
                    id: label
                    width: tile.width - grid.gap * 2
                    x: grid.gap
                    horizontalAlignment: Text.AlignHCenter
                    text: tile.text
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontSmall
                    color: tile.here || tile.hovered ? Theme.foreground : Theme.mutedForeground
                }
            }
            Tooltip { text: tile.modelData.path; shown: tile.hovered }
        }
    }
}
