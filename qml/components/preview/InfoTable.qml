// The Info list under the preview: label on the left with its small icon, the value beside it; values wrap rather
// than being cut, and without the room beside them the labels go above their values (crates/app/src/explorer/
// preview/pane.rs:684-858 pane_info, detail_row, detail_columns). The size row of a folder not yet measured is a
// "计算" link (pane.rs:860-873); in search results the location opens the item's folder (pane.rs:744-756).
//   InfoTable { rows: ctl.details; onCalculateRequested: ctl.calculateSize() }
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: table
    property var rows: []          // [{key, label, value, icon, calculate}]
    property bool locationLinks: false
    // looks
    property int textSize: Theme.fontSmall
    property int iconSize: 14
    property color labelColor: Theme.mutedForeground
    property color valueColor: Theme.foreground
    property int gap: Theme.space3
    property int rowGap: stacked ? Theme.space2 : 6

    signal calculateRequested()
    signal locationClicked()

    implicitHeight: col.implicitHeight

    TextMetrics { id: m; font.pixelSize: table.textSize }
    // detail_label_w: the widest label, with its icon
    readonly property real labelWidth: {
        let w = 0;
        for (const r of rows) { m.text = r.label; w = Math.max(w, m.advanceWidth); }
        return Math.ceil(w) + iconSize + 6 + 2;
    }
    // detail_columns: stacked when the widest unbreakable piece of a value does not fit beside the labels
    readonly property bool stacked: {
        let widest = 0;
        for (const r of rows) {
            if (r.calculate) continue;
            const parts = r.key === "col.location" ? String(r.value).split("/") : String(r.value).split(/[\s\u2e80-\uffff]/);
            for (const p of parts) { m.text = p; widest = Math.max(widest, m.advanceWidth); }
        }
        return labelWidth + gap + widest > width;
    }

    ColumnLayout {
        id: col
        width: parent.width
        spacing: table.rowGap
        Repeater {
            model: table.rows
            delegate: GridLayout {
                id: rowItem
                required property var modelData
                required property int index
                Layout.fillWidth: true
                columns: table.stacked ? 1 : 2
                columnSpacing: table.gap
                rowSpacing: 2
                RowLayout {
                    Layout.preferredWidth: table.stacked ? -1 : table.labelWidth
                    Layout.alignment: Qt.AlignTop
                    spacing: 6
                    Icon { name: rowItem.modelData.icon || "info"; visible: !!rowItem.modelData.icon; size: table.iconSize; color: table.labelColor }
                    Text {
                        objectName: "pane-info-label-" + rowItem.index
                        Layout.fillWidth: true
                        text: rowItem.modelData.label
                        color: table.labelColor
                        font.pixelSize: table.textSize
                        wrapMode: Text.Wrap
                    }
                }
                Text {
                    objectName: "pane-info-value-" + rowItem.index
                    readonly property bool link: !!rowItem.modelData.calculate || (table.locationLinks && rowItem.modelData.key === "col.location")
                    Layout.fillWidth: true
                    // a path wraps at its separators (pane.rs:1959 wrappable_path)
                    text: rowItem.modelData.key === "col.location" ? String(rowItem.modelData.value).replace(/\//g, "/\u200b") : rowItem.modelData.value
                    color: link && hover.hovered ? Theme.foreground : rowItem.modelData.calculate ? table.valueColor : Theme.mutedForeground
                    font.pixelSize: table.textSize
                    font.underline: !!rowItem.modelData.calculate || (link && hover.hovered)
                    wrapMode: Text.Wrap
                    HoverHandler { id: hover; enabled: parent.link; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        enabled: parent.link
                        onTapped: rowItem.modelData.calculate ? table.calculateRequested() : table.locationClicked()
                    }
                }
            }
        }
    }
}
