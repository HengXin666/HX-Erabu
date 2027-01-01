// DetailsHeader: the Details view's column header (Arke crates/app/src/explorer/details.rs:277-500 render_header,
// header_cell, header.rs:181-321 divider, label_cell): the labels laid out as the rows below, the sorted one in the
// text's color and the strong weight with its arrow (up when ascending); a click sorts by a column (again: the other
// way); a header dragged onto another moves its column there, a line showing which side it lands on (Name stays
// first); each column's divider on its right edge, in the gap to the next, sizes it when dragged and fits it to the
// rows on screen when double-clicked; a right click anywhere on it is the columns' menu. It scrolls sideways with
// the rows. Everything it changes goes to the view's ListColumns.
import QtQuick
import HxUi
import HxErabu

Rectangle {
    id: bar
    required property Item view
    readonly property var set: view.columnSet
    // the cells, Name first: { key, title, sortKey, width, x (from the row's start), right, movable }
    readonly property var cells: {
        const out = [{ key: "name", title: qsTr("名称"), sortKey: "name", width: view.nameWidth, x: ListStyle.rowPadLeft,
                       right: false, movable: false }];
        view.columns.forEach((c, k) => out.push({ key: c.key, title: c.title, sortKey: c.sortKey, width: c.width,
                                                  x: view.columnX(k), right: c.right, movable: c.movable }));
        return out;
    }
    property string dragKey: ""    // a header being dragged
    property string dropKey: ""    // the header it is over
    property int dropSide: 0       // ListColumns.dropSide: 1 right edge, -1 left edge
    property real ghostX: 0

    function cellAt(x) { // x from the row's start
        for (let i = cells.length - 1; i >= 0; --i)
            if (x >= cells[i].x - ListStyle.colGap / 2)
                return cells[i];
        return cells[0];
    }
    // sort.rs:50-57 starts_ascending: names and types A to Z, dates and sizes newest / largest first
    function startsAscending(key) { return key === "name" || key === "type" || key === "extension" || key === "attributes"; }

    z: 2
    width: view.contentWidth
    height: ListStyle.headerHeight
    color: Theme.background

    // a right click anywhere on it, the blank part too: which columns to show (details.rs:374-386)
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onPressed: mouse => {
            const p = mapToItem(bar.view, mouse.x, mouse.y);
            const x = mouse.x - ListStyle.listInset;
            const inside = x >= 0 && x <= bar.view.rowWidth - ListStyle.rowPadRight;
            bar.view.openHeaderMenu(p.x, p.y, inside ? bar.cellAt(x).key : "");
        }
    }

    // the line between header and list, as wide as the row and at least to the pane's edge (details.rs:288-292)
    Rectangle {
        x: ListStyle.listInset
        y: parent.height - 1
        width: Math.max(bar.view.rowWidth, bar.view.width - ListStyle.listInset - 8)
        height: 1
        color: ListStyle.line
    }

    Repeater {
        model: bar.cells
        delegate: Item {
            id: cell
            required property var modelData
            required property int index
            readonly property bool sorted: !!modelData.sortKey && modelData.sortKey === bar.view.sortKey
            x: ListStyle.listInset + modelData.x
            width: modelData.width
            height: bar.height

            Row {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                x: cell.modelData.key === "name" ? bar.view.nameLead
                   : cell.modelData.right ? cell.width - width : 0
                spacing: 4
                Text {
                    text: cell.modelData.title
                    width: Math.min(implicitWidth, cell.width - (cell.modelData.key === "name" ? bar.view.nameLead : 0) - (cell.sorted ? 16 : 0))
                    elide: Text.ElideRight
                    color: cell.sorted || headArea.containsMouse ? ListStyle.text : ListStyle.textMuted
                    font.pixelSize: ListStyle.headerFont
                    font.weight: cell.sorted ? Font.DemiBold : Font.Normal
                }
                Icon {
                    visible: cell.sorted
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron-right"
                    size: ListStyle.iconSmall
                    color: ListStyle.textMuted
                    rotation: bar.view.ascending ? -90 : 90
                }
            }

            // where a dragged header lands: a 2 px line on this one's edge (details.rs:477-486)
            Rectangle {
                visible: bar.dragKey !== "" && bar.dropKey === cell.modelData.key && bar.dropSide !== 0
                x: bar.dropSide > 0 ? cell.width + ListStyle.colGap / 2 - 1 : -ListStyle.colGap / 2 - 1
                width: 2
                height: parent.height
                color: ListStyle.accent
            }

            MouseArea {
                id: headArea
                property real pressX: 0
                property bool dragging: false
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                cursorShape: cell.modelData.sortKey ? Qt.PointingHandCursor : Qt.ArrowCursor
                onPressed: mouse => { pressX = mouse.x; dragging = false; }
                onPositionChanged: mouse => {
                    if (!pressed || !cell.modelData.movable)
                        return;
                    if (!dragging && Math.abs(mouse.x - pressX) < ListStyle.dragThreshold)
                        return;
                    dragging = true;
                    const rx = cell.modelData.x + mouse.x;
                    const over = bar.cellAt(rx);
                    bar.dragKey = cell.modelData.key;
                    bar.dropKey = over.key;
                    bar.dropSide = bar.set ? bar.set.dropSide(bar.dragKey, over.key) : 0;
                    bar.ghostX = ListStyle.listInset + rx;
                }
                onReleased: {
                    if (dragging) {
                        if (bar.set && bar.dropSide !== 0)
                            bar.set.move(bar.dragKey, bar.dropKey);
                    } else if (cell.modelData.sortKey && containsMouse) {
                        const k = cell.modelData.sortKey;
                        bar.view.sortRequested(k, k === bar.view.sortKey ? !bar.view.ascending : bar.startsAscending(k));
                    }
                    dragging = false;
                    bar.dragKey = "";
                    bar.dropKey = "";
                    bar.dropSide = 0;
                }
                onCanceled: { dragging = false; bar.dragKey = ""; bar.dropKey = ""; bar.dropSide = 0; }
            }

            // the divider on the right edge, in the middle of the gap after it (header.rs:183-206)
            MouseArea {
                id: grip
                property real startX: 0
                property real startWidth: 0
                x: cell.width + ListStyle.colGap / 2 - width / 2
                width: ListStyle.dividerHit
                height: parent.height
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.SplitHCursor
                onPressed: mouse => {
                    startX = mapToItem(bar, mouse.x, 0).x;
                    startWidth = cell.width;
                }
                // the column's other edge stays; this one moves as far as the pointer did since the press
                onPositionChanged: mouse => {
                    if (pressed && bar.set)
                        bar.set.setWidth(cell.modelData.key, Math.round(startWidth + mapToItem(bar, mouse.x, 0).x - startX));
                }
                onDoubleClicked: bar.view.fitColumn(cell.modelData.key)
                Rectangle {
                    anchors.centerIn: parent
                    width: 1
                    height: ListStyle.dividerLine
                    color: grip.containsMouse || grip.pressed ? ListStyle.signalLine : ListStyle.line
                }
            }
        }
    }

    // what follows the pointer while a header is dragged (details.rs:101-116 HeaderGhost)
    Rectangle {
        visible: bar.dragKey !== ""
        x: bar.ghostX - width / 2
        y: (bar.height - height) / 2
        width: ghostText.implicitWidth + 16
        height: 22
        radius: 6
        color: Theme.popover
        border.color: Theme.border
        Text {
            id: ghostText
            anchors.centerIn: parent
            text: (bar.cells.find(c => c.key === bar.dragKey) || { title: "" }).title
            color: ListStyle.text
            font.pixelSize: ListStyle.headerFont
        }
    }
}
