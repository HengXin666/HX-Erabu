// The tab strips in the window's title row, as Arke draws them with the tabs placed in the title bar (the HX-Erabu
// default; crates/app/src/settings.rs:243-252 TabStripPlace::TitleBar, workspace/title_bar.rs:224-319
// render_title_tabs / render_title_part): one side's strip over the panes; with two sides each side's tabs over it,
// the two meeting over the divider between the panes (title_part: `divider_at`). "+" comes right after the tabs and
// what the tabs leave is the window's drag area (the title bar around them).
// UI only: `strip` is a Component made once per side with `side` (0 / 1) set on it (WindowFrame's WindowTabBar).
// Load it alone: tst_windowui.
import QtQuick

Item {
    id: tabs

    property Component strip: null
    property bool split: false
    property bool twoDrawn: false  // both sides drawn (SplitPanes.twoDrawn): else only the side in use's strip
    property int activeSide: 0
    property real leftWidth: width // where the divider between the sides is, from this item's left edge

    readonly property Item leftStrip: leftLoader.item
    readonly property Item rightStrip: rightLoader.item

    implicitHeight: leftLoader.item ? leftLoader.item.implicitHeight : 38

    Loader {
        id: leftLoader
        visible: !tabs.split || tabs.twoDrawn || tabs.activeSide === 0
        width: tabs.split && tabs.twoDrawn ? Math.min(tabs.width, tabs.leftWidth) : tabs.width
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: tabs.strip
        onLoaded: item.side = 0
    }
    Loader {
        id: rightLoader
        active: tabs.split
        visible: tabs.twoDrawn || tabs.activeSide === 1
        x: tabs.twoDrawn ? Math.min(tabs.width, tabs.leftWidth + 1) : 0
        width: Math.max(0, tabs.width - x)
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: tabs.strip
        onLoaded: item.side = 1
    }
}
