// The file list's look in one place: every size, gap and color the views, their header, rows and status row draw
// with, taken from Arke's theme (crates/ui/src/theme.rs at standard spacing, crates/app/src/explorer/layout.rs) and
// laid over HX-UI's Theme. Looks only, no state: change a value here and every list follows.
pragma Singleton
import QtQuick
import HxUi

QtObject {
    // ---- rows and header (theme.rs:369-403 h_row 32, h_row_tight 28, h_header 30) ----
    readonly property int rowHeight: 32
    readonly property int rowHeightTight: 28 // split panes (view/shells.rs:61-68)
    readonly property int headerHeight: 30
    // theme.rs:516-532: the list's left inset, the highlight's inset at a row's top and bottom, its corners
    readonly property int listInset: 16
    readonly property int rowWashInset: 2
    readonly property int rowRadius: 8
    // layout.rs:52-66: a row's padding, the gap between columns, the blank strip right of the columns
    readonly property int rowPadLeft: 12
    readonly property int rowPadRight: 16
    readonly property int colGap: 12
    readonly property int gutter: 24
    readonly property int icon: 16        // theme.rs:711 icon
    readonly property int iconSmall: 12   // theme.rs:712 icon_sm: the header's sort arrow
    // theme.rs:629-631: the Name column follows the pane between these until the user sizes it
    readonly property int nameMin: 240
    readonly property int nameMax: 480
    // header.rs:188-206: the divider's grab and its line
    readonly property int dividerHit: 8
    readonly property int dividerLine: 14

    // ---- type (theme.rs fs_*) ----
    readonly property int nameFont: 14
    readonly property int cellFont: 12
    readonly property int headerFont: 12
    readonly property int captionFont: 11
    readonly property int groupFont: 12

    // ---- tiles (view/shells.rs:88-136 tile_shell) ----
    readonly property int tileRadius: 8
    readonly property int tilePad: 4

    // ---- the status row (status_chip.rs:143-170): s_24 tall, s_16 between its parts ----
    readonly property int statusHeight: 24
    readonly property int statusGap: 16

    // ---- empty states (view/list.rs:1240-1270; theme.rs:766 icon_empty) ----
    readonly property int emptyIcon: 32
    readonly property int emptyTitleFont: 15
    readonly property int emptyHintFont: 12
    readonly property int emptyGap: 8

    // ---- tags (view/tag_marks.rs:26-43): a bookmark 8 wide and 1.6 times as tall, three at most ----
    readonly property int tagWidth: 8
    readonly property real tagTall: 1.6
    readonly property int tagShown: 3
    readonly property int tagGap: 2

    // ---- the marquee (marquee/drawn.rs:25, 474-500) and drags past an edge (dnd.rs SCROLL_TICK) ----
    readonly property int marqueeRadius: 4
    readonly property real edgeScroll: 0.5
    readonly property int scrollTick: 16
    readonly property int dragThreshold: 4

    // ---- colors (theme.rs:860-980 palettes: light, then dark) ----
    function fade(c, a) { return Qt.rgba(c.r, c.g, c.b, a); }
    readonly property color text: Theme.foreground
    readonly property color textMuted: fade(Theme.foreground, Theme.dark ? 0.77 : 0.78)   // dates, types, sizes
    readonly property color textSubtle: fade(Theme.foreground, Theme.dark ? 0.58 : 0.63)  // header, hints, status
    readonly property color line: fade(Theme.foreground, Theme.dark ? 0.08 : 0.10)
    readonly property color wash: fade(Theme.foreground, 0.045)       // a row under the pointer
    readonly property color washStrong: fade(Theme.foreground, 0.08)  // selection without the keyboard
    readonly property color accent: Theme.brand
    // theme.rs:1690-1701 list_selection: the accent's wash while the list has the keyboard, a neutral one after
    function selection(focused) { return focused ? fade(accent, Theme.dark ? 0.20 : 0.12) : washStrong; }
    readonly property color signalLine: fade(accent, 0.55)           // the keyboard cursor's ring, drop lines
    readonly property color signalWash: fade(accent, Theme.dark ? 0.16 : 0.12) // the marquee box
    readonly property color dropWash: fade(accent, Theme.dark ? 0.20 : 0.12)
    // hidden items are drawn faded (view/decor.rs)
    readonly property real hiddenOpacity: 0.55

    // theme.rs:2048-2062 tag(): each color of the set in the light and the dark theme
    readonly property var tagColors: ({
        red: ["#d13438", "#f1707b"], orange: ["#d0630a", "#f09a4c"], yellow: ["#b8860b", "#e5bd3f"],
        green: ["#2e8b3a", "#6cc073"], teal: ["#0e8a8a", "#45c3c0"], blue: ["#0078d4", "#5fb2f5"],
        purple: ["#8e4ec6", "#bf94ec"], gray: ["#69797e", "#a3afb4"]
    })
    function tagColor(name) {
        if (typeof name === "string" && name.startsWith("#"))
            return name;
        const c = tagColors[name] || tagColors.red;
        return c[Theme.dark ? 1 : 0];
    }
}
