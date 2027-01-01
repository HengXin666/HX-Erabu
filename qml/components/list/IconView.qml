// IconView: Arke's Icons view (crates/app/src/explorer/icons.rs, view/grid.rs, marquee.rs, selection.rs) on HX-UI's
// ThumbnailGrid: tiles at the folder's icon size, plus what ThumbnailGrid leaves to the file manager: a press on the
// space between and after the tiles clears the selection (Ctrl keeps it) and draws a marquee that selects the tiles
// it reaches (marquee.rs:152-179, drawn.rs:316-361). Everything else (keys, rename, drops, drag out) is
// ThumbnailGrid's; the host uses it as it used ThumbnailGrid.
//   IconView { model: files; cellSize: 120; onActivated: i => open(i) }
import QtQuick
import HxUi
import HxErabu

ThumbnailGrid {
    id: root
    readonly property alias marquee: marquee

    // the selected folders' sizes for the status row (sizes.rs: the selected ones; all of them when sorted by size)
    function askSizes() {
        if (model && typeof model.wantSizes === "function")
            model.wantSizes(selection.slice());
    }
    onSelectionChanged: sizesLater.restart()
    onCountChanged: sizesLater.restart()
    Timer { id: sizesLater; interval: 60; onTriggered: root.askSizes() }

    // the tiles a box (content coordinates) reaches into: whole cells, row by row
    function hitsIn(left, top, right, bottom) {
        const out = [];
        if (count === 0 || cellWidth <= 0 || cellHeight <= 0)
            return out;
        const x0 = left - leftMargin, x1 = right - leftMargin;
        const c0 = Math.max(0, Math.floor(x0 / cellWidth)), c1 = Math.min(columns - 1, Math.floor(x1 / cellWidth));
        const r0 = Math.max(0, Math.floor(top / cellHeight)), r1 = Math.floor(bottom / cellHeight);
        if (x1 < 0 || bottom < 0 || c0 > c1)
            return out;
        for (let r = r0; r <= r1; ++r)
            for (let c = c0; c <= c1; ++c) {
                const i = r * columns + c;
                if (i < count)
                    out.push(i);
            }
        return out;
    }

    MouseArea {
        id: ground
        parent: root
        anchors.fill: parent
        z: -1
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        onPressed: mouse => {
            root.forceActiveFocus(Qt.MouseFocusReason);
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
}
