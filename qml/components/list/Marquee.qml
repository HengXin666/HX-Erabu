// Marquee: the box drawn from empty list space to select what it reaches (Arke crates/app/src/explorer/marquee.rs,
// marquee/drawn.rs), the same over every view: the start is kept in content coordinates so the box grows while the
// list scrolls; past the drag threshold it draws and selects; with Ctrl the selection from before stays and the box
// flips what it reaches (#1950); resting past the list's top or bottom edge scrolls it, a tick at a time, by half the
// overshoot (EDGE_SCROLL). The view says which items a box reaches (view.hitsIn(left, top, right, bottom), content
// coordinates); ListOps works out the selection.
//   Marquee { view: list }   then view.marquee.begin(x, y, base, toggle, fromRow) / moveTo(x, y) / end()
import QtQuick
import HxUi
import HxErabu

Item {
    id: root
    required property Item view   // a ListView or GridView with hitsIn(), kit, setSelection(), currentIndex
    property bool sideways: false // it scrolls sideways (Arke's List view), not up and down
    readonly property bool active: priv.on
    readonly property bool dragging: priv.dragging

    parent: view
    anchors.fill: parent

    function begin(x, y, base, toggle, fromRow) {
        priv.on = true;
        priv.dragging = false;
        priv.sx = x + view.contentX;
        priv.sy = y + view.contentY;
        priv.cx = x;
        priv.cy = y;
        priv.base = base || [];
        priv.toggle = !!toggle;
        priv.fromRow = fromRow === undefined ? -1 : fromRow;
    }
    function moveTo(x, y) {
        if (!priv.on)
            return;
        priv.cx = x;
        priv.cy = y;
        if (!priv.dragging && Math.abs(x + view.contentX - priv.sx) < ListStyle.dragThreshold
                && Math.abs(y + view.contentY - priv.sy) < ListStyle.dragThreshold)
            return;
        priv.dragging = true;
        if (!edge.running && scrollPastEdge())
            edge.start();
        selectUnder();
    }
    function end() {
        priv.on = false;
        priv.dragging = false;
        edge.stop();
    }
    // drawn.rs:72-101 scroll_past_edge: dragged out past an edge, scroll that way; whether it moved
    function scrollPastEdge() {
        const past = (at, start, stop) => at > stop ? at - stop : at < start ? at - start : 0;
        if (sideways) {
            const over = past(priv.cx, 0, view.width);
            if (over === 0)
                return false;
            const to = Math.max(view.originX, Math.min(view.originX + view.contentWidth - view.width, view.contentX + over * ListStyle.edgeScroll));
            const moved = to !== view.contentX;
            view.contentX = to;
            return moved;
        }
        const top = view.headerItem ? view.headerItem.height : 0;
        const over = past(priv.cy, top, view.height);
        if (over === 0)
            return false;
        const to = Math.max(view.originY, Math.min(view.originY + view.contentHeight - view.height, view.contentY + over * ListStyle.edgeScroll));
        const moved = to !== view.contentY;
        view.contentY = to;
        return moved;
    }
    function selectUnder() {
        const ex = priv.cx + view.contentX, ey = priv.cy + view.contentY;
        const hits = view.hitsIn(Math.min(priv.sx, ex), Math.min(priv.sy, ey), Math.max(priv.sx, ex), Math.max(priv.sy, ey));
        view.setSelection(ListOps.marqueeSelection(priv.base, hits, priv.toggle));
        if (hits.length > 0)
            view.currentIndex = hits[hits.length - 1]; // select_hits: the cursor goes to the last
    }

    QtObject {
        id: priv
        property bool on: false
        property bool dragging: false
        property real sx: 0
        property real sy: 0
        property real cx: 0
        property real cy: 0
        property var base: []
        property bool toggle: false
        property int fromRow: -1
    }
    // runs only while a box rests past an edge (no idle cost)
    Timer {
        id: edge
        interval: ListStyle.scrollTick
        repeat: true
        onTriggered: {
            if (!priv.on || !root.scrollPastEdge()) {
                stop();
                return;
            }
            root.selectUnder();
        }
    }

    // drawn.rs:474-500 marquee_box: clamped to the list, r_4 corners, the signal's wash and line
    Rectangle {
        visible: priv.dragging
        readonly property real x0: Math.max(0, Math.min(priv.sx - root.view.contentX, priv.cx))
        readonly property real x1: Math.min(root.width, Math.max(priv.sx - root.view.contentX, priv.cx))
        readonly property real y0: Math.max(0, Math.min(priv.sy - root.view.contentY, priv.cy))
        readonly property real y1: Math.min(root.height, Math.max(priv.sy - root.view.contentY, priv.cy))
        x: x0
        y: y0
        width: Math.max(0, x1 - x0)
        height: Math.max(0, y1 - y0)
        radius: ListStyle.marqueeRadius
        color: ListStyle.signalWash
        border.width: 1
        border.color: ListStyle.signalLine
    }
}
