// The sidebar's looks in one place, for changing them without reading the rest: sizes from Arke's sidebar
// (crates/ui/src/theme.rs h_row_side, s_8; workspace/sidebar/tree.rs:41-58 the indent, the usage bar and a drive
// row's extra height; tiles.rs:617 the tiles' grid), colours from HX-UI's Theme. Every sidebar component takes one as
// `look`; SidebarPane makes the default
import QtQuick
import HxUi

QtObject {
    // rows
    property int rowHeight: 30          // a place, a folder, a heading (h_row_side)
    property int driveRowHeight: 36     // a drive: room for the usage bar under its name (drive_row_extra)
    property int indent: 14             // one level of the tree (tree_indent)
    property int padding: 8             // a row's inner padding at either end (s_8)
    property int gap: 8                 // between a row's chevron, icon and name
    property int chevronSize: 14
    property int iconSize: 16
    property int rowSpacing: 2
    property int radius: Theme.radiusSm
    property int fontSize: Theme.fontBody
    property int smallFontSize: Theme.fontSmall
    // drives
    property int usageBarHeight: 2      // a hairline (tree.rs:2069)
    property real usageDanger: 0.9      // past 90 % used the bar turns to the danger colour (ui theme.rs:2000)
    // tiles (tiles.rs:617 `split_tiles`)
    property int tileTextMin: 56        // never so many a row that a name gets less
    property int tilesMostPerRow: 4
    property int tileGap: 4
    property int tileHeightLarge: 56
    property int tileHeightSmall: 48
    property int tileIconLarge: 20
    property int tileIconSmall: 18
    property int tileRadius: 8
    // the column
    property int defaultWidth: 240
    property int minWidth: 160
    property int maxWidth: 480
    property int edgeGrip: 5            // the right edge dragged to resize (sidebar_edge.rs)
    property int footHeight: 36
    // colours
    property color background: Theme.dark ? Theme.background : Theme.muted
    property color ink: Theme.foreground
    property color muted: Theme.mutedForeground
    property color faint: Theme.textFaint
    property color hover: Theme.hover
    property color pressed: Theme.pressed
    property color marked: Theme.brandSoft
    property color accent: Theme.brand
    property color danger: Theme.destructive
    property color line: Theme.border
    property color dropWash: Qt.rgba(Theme.brand.r, Theme.brand.g, Theme.brand.b, 0.14)
}
