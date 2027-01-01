// DetailsRow: one row of DetailsView (Arke crates/app/src/explorer/view/list.rs:339-395 row_shell, view/cells.rs:
// 72-106 row_wash, 174-267 name_cell, 799-849 size and date cells; details.rs:678-731 detail_cells): the icon, the
// name with its tags' bookmarks, then a cell for each column at the header's widths. Its highlight stays 2 px inside
// the row at the top and bottom, rounded: the selection's wash (the accent's while the list has the keyboard), the
// pointer's, the keyboard cursor's ring and a drop target's. A group's first row carries the group's heading above it.
// Presses (selection.rs, marquee.rs:181-283): a click selects (Ctrl toggles, Shift extends), a double click opens, a
// drag from a selected row or from the item itself (its icon or a text) drags the selection out, and a drag from the
// blank part of a row not selected draws a marquee instead.
import QtQuick
import HxUi
import HxErabu

Item {
    id: line
    required property var model
    required property int index
    required property Item view
    readonly property bool current: view.currentIndex === index
    readonly property bool selected: view.kit.map[index] === true
    readonly property bool dropTarget: view.dropIndex === index
    readonly property bool dim: !!model[view.dimRole]
    // groups.rs: the first row of a group has the group's heading over it
    readonly property string group: view.grouped ? (ListView.section || "") : ""
    readonly property bool headed: view.grouped && ListView.section !== ListView.previousSection
    readonly property bool folded: view.grouped && view.foldedGroups.indexOf(group) >= 0
    readonly property real headingHeight: headed ? view.rowHeight : 0
    // view/shells.rs:70-74 has_ring: the cursor's ring, but not on the one item selected (its wash says it)
    readonly property bool ring: current && !(selected && view.selectionCount <= 1)
    width: view.contentWidth
    height: headingHeight + (folded ? 0 : view.rowHeight)

    GroupHeading {
        visible: line.headed
        x: ListStyle.listInset
        width: Math.max(line.view.rowWidth, line.view.width - ListStyle.listInset - ListStyle.gutter)
        height: line.headingHeight
        text: line.group
        count: line.headed ? line.view.groupCount(line.index) : 0
        folded: line.folded
        onToggled: line.view.toggleGroup(line.group)
        onPicked: line.view.selectGroup(line.index)
        onMenuRequested: (mx, my) => {
            const p = mapToItem(line.view, mx, my);
            line.view.openGroupMenu(p.x, p.y);
        }
    }

    Item {
        id: box
        visible: !line.folded
        x: ListStyle.listInset
        y: line.headingHeight
        width: line.view.rowWidth
        height: line.view.rowHeight

        Rectangle {
            id: wash
            anchors.fill: parent
            anchors.topMargin: ListStyle.rowWashInset
            anchors.bottomMargin: ListStyle.rowWashInset
            radius: ListStyle.rowRadius
            color: line.dropTarget ? ListStyle.dropWash
                 : line.selected ? ListStyle.selection(line.view.activeFocus)
                 : hover.hovered ? ListStyle.wash : "transparent"
            border.width: line.dropTarget || (line.ring && line.view.activeFocus) ? 1 : 0
            border.color: ListStyle.signalLine
        }

        Item {
            id: content
            anchors.fill: parent
            opacity: line.dim ? ListStyle.hiddenOpacity : 1

            // the Name column: icon, name, tags
            Image {
                id: icon
                x: ListStyle.rowPadLeft
                anchors.verticalCenter: parent.verticalCenter
                width: ListStyle.icon
                height: ListStyle.icon
                source: line.model[line.view.iconRole] || ""
                sourceSize: Qt.size(ListStyle.icon * 2, ListStyle.icon * 2)
                asynchronous: true
                fillMode: Image.PreserveAspectFit
            }
            // a link's arrow on its icon (details.rs:1053-1094 with_link_badge, link_arrow)
            Rectangle {
                visible: !!line.model.isLink
                x: icon.x - 1
                y: icon.y + icon.height - height + 1
                width: 9
                height: 9
                radius: 2
                color: Theme.background
                Icon { anchors.centerIn: parent; name: "arrow-up-right"; size: 8; color: ListStyle.text }
            }
            Text {
                id: nameText
                x: ListStyle.rowPadLeft + line.view.nameLead
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, line.view.nameWidth - line.view.nameLead - (marks.visible ? marks.width + ListStyle.colGap / 2 : 0))
                visible: line.view.renameIndex !== line.index
                text: line.model[line.view.nameRole] || ""
                elide: Text.ElideRight
                color: ListStyle.text
                font.pixelSize: ListStyle.nameFont
            }
            TagMarks {
                id: marks
                x: nameText.x + nameText.width + ListStyle.colGap / 2
                anchors.verticalCenter: parent.verticalCenter
                tags: line.model.tags || []
                visible: tags.length > 0
            }

            Repeater {
                id: cells
                model: line.view.columns
                delegate: Text {
                    required property var modelData
                    required property int index
                    x: line.view.columnX(index)
                    width: modelData.width
                    height: box.height
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: modelData.right ? Text.AlignRight : Text.AlignLeft
                    text: {
                        const v = line.model[modelData.role];
                        return v === undefined || v === null ? "" : String(v);
                    }
                    elide: Text.ElideRight
                    // a folder's size still being worked out is dimmed (cells.rs:810-821)
                    color: modelData.subtleRole && line.model[modelData.subtleRole] ? ListStyle.textSubtle : ListStyle.textMuted
                    font.pixelSize: ListStyle.cellFont
                    font.family: modelData.mono ? Theme.fontMono : Theme.fontSans
                    font.features: { "tnum": 1 }
                }
            }
        }

        HoverHandler { id: hover }

        // marquee.rs:221-283 press_on_blank: a press beside the icon and the texts is on the row's blank space
        function onItem(px) {
            if (px >= icon.x - 2 && px <= icon.x + icon.width + 2)
                return true;
            if (px >= nameText.x && px <= nameText.x + nameText.width + (marks.visible ? marks.width + ListStyle.colGap : 0))
                return true;
            for (let k = 0; k < cells.count; ++k) {
                const c = cells.itemAt(k);
                if (!c || c.text === "")
                    continue;
                const w = Math.min(c.contentWidth, c.width);
                const left = c.horizontalAlignment === Text.AlignRight ? c.x + c.width - w : c.x;
                if (px >= left && px <= left + w)
                    return true;
            }
            return false;
        }

        MouseArea {
            id: area
            property bool marqueeHere: false
            anchors.fill: parent
            drag.target: line.view.dragData && !marqueeHere ? dragProxy : null
            onPressed: mouse => {
                const view = line.view;
                view.forceActiveFocus(Qt.MouseFocusReason);
                const wasSelected = line.selected;
                const ctrl = !!(mouse.modifiers & Qt.ControlModifier);
                const before = view.selection.slice();
                if (!line.selected || mouse.modifiers !== Qt.NoModifier)
                    view.select(line.index, mouse.modifiers);
                else
                    view.currentIndex = line.index;
                // blank_press_base: not on the item, not selected before, not a double click
                marqueeHere = !wasSelected && !box.onItem(mouse.x) && !(mouse.modifiers & Qt.ShiftModifier);
                if (marqueeHere) {
                    const p = mapToItem(view, mouse.x, mouse.y);
                    view.marquee.begin(p.x, p.y, ctrl ? before : [], ctrl, line.index);
                }
            }
            onPositionChanged: mouse => {
                if (!marqueeHere)
                    return;
                const p = mapToItem(line.view, mouse.x, mouse.y);
                line.view.marquee.moveTo(p.x, p.y);
            }
            onReleased: mouse => {
                const drew = marqueeHere && line.view.marquee.dragging;
                if (marqueeHere)
                    line.view.marquee.end();
                marqueeHere = false;
                if (!drew && !drag.active && line.selected && mouse.modifiers === Qt.NoModifier && line.view.selectionCount > 1)
                    line.view.select(line.index, 0);
                dragProxy.Drag.drop();
                dragProxy.x = 0;
                dragProxy.y = 0;
            }
            onCanceled: {
                if (marqueeHere)
                    line.view.marquee.end();
                marqueeHere = false;
            }
            onDoubleClicked: line.view.activated(line.index)
        }
        Item {
            id: dragProxy
            width: 1
            height: 1
            Drag.active: area.drag.active
            Drag.dragType: Drag.Automatic
            Drag.supportedActions: line.view.dragActions
            Drag.mimeData: line.view.dragData && area.drag.active ? line.view.dragData(line.view.selection) : ({})
            Drag.onActiveChanged: line.view.draggingOut = Drag.active
        }
    }
}
