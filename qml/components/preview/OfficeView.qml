// A .docx / .xlsx / .pptx as Arke draws it (crates/app/src/explorer/preview/office.rs): a document's blocks in a
// reading column (document_view 462-531), a sheet's grid with column letters, row numbers and sheet tabs
// (workbook_look 303-358), the slides' text (slides_list 1409-1460; Quick Look shows one slide, slides_look 360-415).
// Everything comes from `ctl.office` (PreviewController::fillOffice); this file only draws.
//   OfficeView { ctl: controller; stage: false }
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

Item {
    id: view
    property var ctl: null
    property bool stage: false
    // looks, in one place
    property int textSize: Theme.fontSmall
    property color subtle: Theme.mutedForeground
    property int readingWidth: 720           // Quick Look's reading column
    property int rowHeight: 22               // office.rs:41 row_cell_h
    property int colMin: 44                  // COL_MIN
    property int colMax: 240                 // COL_MAX
    property int rowHeaderWidth: 40
    property color paper: Theme.background
    property color gridLine: Theme.border
    // DOC_ZOOMS / DOC_ZOOM_NORMAL (zoom.rs:217-218): Quick Look only
    readonly property var zooms: [0.75, 0.9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3]
    property int zoomStep: 2
    readonly property real zoom: stage ? zooms[zoomStep] : 1

    readonly property string kind: ctl ? ctl.kind : ""
    readonly property var office: ctl ? ctl.office : ({})

    function zoomKey(which) {
        if (!stage || kind === "") return false;
        if (which === "in") zoomStep = Math.min(zooms.length - 1, zoomStep + 1);
        else if (which === "out") zoomStep = Math.max(0, zoomStep - 1);
        else zoomStep = 2;
        return true;
    }
    onCtlChanged: zoomStep = 2
    Connections { target: view.ctl; function onPathChanged() { view.zoomStep = 2; } }

    // "**bold** *italic*" runs as styled text
    function rich(spans) {
        let out = "";
        for (const s of spans || []) {
            let t = String(s.text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/\n/g, "<br>");
            if (s.bold) t = "<b>" + t + "</b>";
            if (s.italic) t = "<i>" + t + "</i>";
            out += t;
        }
        return out;
    }
    // office.rs:134 text_width: CJK and other wide characters count double, 12 px text
    function textWidth(t) {
        let w = 0;
        for (const ch of String(t)) w += ch.codePointAt(0) > 0x2E80 ? 12 : 7;
        return w;
    }
    // office.rs:142 column_widths: from the widest cell of each column
    function columnWidths(rows, n) {
        const out = [];
        for (let c = 0; c < n; ++c) {
            let w = colMin;
            for (const r of rows) if (c < r.length) w = Math.max(w, textWidth(r[c]) + 12);
            out.push(Math.min(colMax, w) * zoom);
        }
        return out;
    }

    // ---- a document ----
    Flickable {
        id: docFlick
        objectName: "office-document"
        anchors.fill: parent
        visible: view.kind === "document"
        clip: true
        contentWidth: width
        contentHeight: docColumn.implicitHeight + Theme.space4 * 2
        boundsBehavior: Flickable.StopAtBounds
        B.ScrollBar.vertical: ScrollBar {}
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            enabled: view.stage
            onWheel: e => view.zoomKey(e.angleDelta.y > 0 ? "in" : "out")
        }
        Column {
            id: docColumn
            y: Theme.space4
            x: Math.max(Theme.space4, (docFlick.width - width) / 2)
            width: view.stage ? Math.min(docFlick.width - Theme.space4 * 2, view.readingWidth * view.zoom) : docFlick.width - Theme.space4 * 2
            spacing: Theme.space2 * view.zoom
            Repeater {
                model: view.kind === "document" ? view.office.blocks || [] : []
                delegate: Loader {
                    required property var modelData
                    width: docColumn.width
                    sourceComponent: modelData.type === "table" ? tableBlock : modelData.type === "pagebreak" ? breakBlock
                                   : modelData.type === "image" ? imageBlock : textBlock
                    property var block: modelData
                }
            }
            Text {
                visible: text !== ""
                text: view.kind === "document" ? view.office.note || "" : ""
                color: view.subtle
                font.pixelSize: Theme.fontCaption
            }
        }
    }
    Component {
        id: textBlock
        TextEdit {
            readonly property var b: parent ? parent.block : null
            readonly property bool heading: b && b.type === "heading"
            readonly property bool item: b && b.type === "list"
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.RichText
            leftPadding: item ? (14 + b.level * 16) * view.zoom : 0
            text: !b ? "" : (item ? "•&nbsp;&nbsp;" : "") + view.rich(b.spans)
            color: Theme.foreground
            selectionColor: Theme.brandSoft
            font.bold: heading
            // document_view: headings step down from 1.5× at level 1
            font.pixelSize: Math.round((view.stage ? Theme.fontBody : view.textSize)
                                       * (heading ? Math.max(1.1, 1.6 - 0.15 * (b.level - 1)) : 1) * view.zoom)
        }
    }
    Component {
        id: tableBlock
        // office.rs:555 table_view: an even grid with hairlines
        Rectangle {
            readonly property var rows: parent && parent.block ? parent.block.rows : []
            readonly property int cols: rows.reduce((m, r) => Math.max(m, r.length), 0)
            implicitHeight: tableGrid.implicitHeight + 2
            color: "transparent"
            border.color: view.gridLine
            Grid {
                id: tableGrid
                x: 1; y: 1
                columns: Math.max(1, parent.cols)
                Repeater {
                    model: parent.parent.rows.length * parent.parent.cols
                    delegate: Rectangle {
                        required property int index
                        readonly property var rowsOf: parent.parent.rows
                        readonly property int r: Math.floor(index / parent.parent.cols)
                        readonly property int c: index % parent.parent.cols
                        width: (parent.parent.width - 2) / parent.parent.cols
                        height: cellText.implicitHeight + Theme.space1 * 2
                        color: "transparent"
                        border.color: view.gridLine
                        border.width: 0.5
                        Text {
                            id: cellText
                            x: Theme.space1; y: Theme.space1
                            width: parent.width - Theme.space1 * 2
                            wrapMode: Text.Wrap
                            text: c < rowsOf[r].length ? rowsOf[r][c] : ""
                            color: Theme.foreground
                            font.pixelSize: Math.round(view.textSize * view.zoom)
                        }
                    }
                }
            }
        }
    }
    Component {
        id: breakBlock
        Item {
            implicitHeight: Theme.space4
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 1; color: view.gridLine }
        }
    }
    Component {
        id: imageBlock
        // office.rs:517: a drawing isn't rendered, its place is kept
        Row {
            spacing: Theme.space1
            Icon { name: "image"; size: 14; color: view.subtle }
            Text { text: qsTr("图片"); color: view.subtle; font.pixelSize: Theme.fontCaption }
        }
    }

    // ---- a workbook ----
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: view.stage ? Theme.space5 : 0
        visible: view.kind === "workbook"
        spacing: Theme.space1
        Flickable {
            id: sheetFlick
            objectName: "office-sheet"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            readonly property var rows: view.kind === "workbook" ? view.office.rows || [] : []
            readonly property var widths: view.columnWidths(rows, (view.office.columns || []).length)
            contentWidth: view.rowHeaderWidth + widths.reduce((a, b) => a + b, 0)
            contentHeight: (rows.length + 1) * view.rowHeight * view.zoom
            B.ScrollBar.vertical: ScrollBar {}
            B.ScrollBar.horizontal: ScrollBar {}
            Rectangle { width: sheetFlick.contentWidth; height: sheetFlick.contentHeight; color: view.paper }
            Column {
                // column letters
                Row {
                    Rectangle { width: view.rowHeaderWidth; height: view.rowHeight * view.zoom; color: Theme.muted; border.color: view.gridLine; border.width: 0.5 }
                    Repeater {
                        model: view.kind === "workbook" ? view.office.columns || [] : []
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: sheetFlick.widths[index]; height: view.rowHeight * view.zoom
                            color: Theme.muted; border.color: view.gridLine; border.width: 0.5
                            Text { anchors.centerIn: parent; text: modelData; color: view.subtle; font.pixelSize: Theme.fontCaption }
                        }
                    }
                }
                Repeater {
                    model: sheetFlick.rows
                    delegate: Row {
                        required property var modelData
                        required property int index
                        Rectangle {
                            width: view.rowHeaderWidth; height: view.rowHeight * view.zoom
                            color: Theme.muted; border.color: view.gridLine; border.width: 0.5
                            Text { anchors.centerIn: parent; text: index + 1; color: view.subtle; font.pixelSize: Theme.fontCaption }
                        }
                        Repeater {
                            model: modelData
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: sheetFlick.widths[index]; height: view.rowHeight * view.zoom
                                color: "transparent"; border.color: view.gridLine; border.width: 0.5
                                Text {
                                    anchors.fill: parent
                                    anchors.leftMargin: 4; anchors.rightMargin: 4
                                    verticalAlignment: Text.AlignVCenter
                                    // numbers to the right as in the spreadsheet
                                    horizontalAlignment: /^-?[0-9.,E+-]+$/.test(modelData) ? Text.AlignRight : Text.AlignLeft
                                    elide: Text.ElideRight
                                    text: modelData
                                    color: Theme.foreground
                                    font.pixelSize: Math.round(12 * view.zoom)
                                }
                            }
                        }
                    }
                }
            }
            Text {
                anchors.centerIn: parent
                visible: view.kind === "workbook" && !!view.office.empty
                text: qsTr("这个工作表是空的")
                color: view.subtle
                font.pixelSize: view.textSize
            }
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: view.kind === "workbook" ? view.office.note || "" : ""
            color: view.subtle
            font.pixelSize: Theme.fontCaption
            elide: Text.ElideRight
        }
        // sheet tabs, when there are several
        Flickable {
            objectName: "office-sheet-tabs"
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 28 : 0
            visible: view.kind === "workbook" && (view.office.sheets || []).length > 1
            contentWidth: tabs.implicitWidth
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Row {
                id: tabs
                spacing: Theme.space1
                Repeater {
                    model: view.kind === "workbook" ? view.office.sheets || [] : []
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        readonly property bool current: index === view.office.sheet
                        height: 26
                        width: tabText.implicitWidth + Theme.space3 * 2
                        radius: Theme.radiusSm
                        color: current ? Theme.accent : tabHover.hovered ? Theme.hover : "transparent"
                        Text { id: tabText; anchors.centerIn: parent; text: modelData; color: current ? Theme.foreground : view.subtle; font.pixelSize: Theme.fontCaption; font.bold: current }
                        HoverHandler { id: tabHover }
                        TapHandler { onTapped: view.ctl.showSheet(index) }
                    }
                }
            }
        }
    }

    // ---- a presentation ----
    Component {
        id: slideCard
        // office.rs slide_text: the title, then the lines indented by level; no text: a quiet note
        Rectangle {
            property var slide: ({})
            property real scale: 1
            implicitHeight: Math.max(cardColumn.implicitHeight + Theme.space4 * 2, width * 9 / 16)
            radius: Theme.radiusMd
            color: view.paper
            border.color: view.gridLine
            Column {
                id: cardColumn
                x: Theme.space4; y: Theme.space4
                width: parent.width - Theme.space4 * 2
                spacing: Theme.space1
                TextEdit {
                    width: parent.width
                    visible: text !== ""
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                    text: slide.title || ""
                    color: Theme.foreground
                    selectionColor: Theme.brandSoft
                    font.bold: true
                    font.pixelSize: Math.round(Theme.fontBody * 1.2 * scale)
                }
                Repeater {
                    model: slide.lines || []
                    delegate: TextEdit {
                        required property var modelData
                        width: cardColumn.width
                        leftPadding: modelData.level * 16 * scale
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                        text: "• " + modelData.text
                        color: Theme.foreground
                        selectionColor: Theme.brandSoft
                        font.pixelSize: Math.round(view.textSize * scale)
                    }
                }
            }
            Text {
                anchors.centerIn: parent
                visible: !slide.title && !(slide.lines || []).length
                text: qsTr("这张幻灯片没有文字")
                color: view.subtle
                font.pixelSize: view.textSize
            }
        }
    }
    // the pane: every slide under "第 N 张幻灯片"; the first is the package's thumbnail when it has one
    Flickable {
        id: slidesFlick
        objectName: "office-slides"
        anchors.fill: parent
        visible: view.kind === "slides" && !view.stage
        clip: true
        contentHeight: slidesColumn.implicitHeight + Theme.space3 * 2
        boundsBehavior: Flickable.StopAtBounds
        B.ScrollBar.vertical: ScrollBar {}
        Column {
            id: slidesColumn
            x: Theme.space3; y: Theme.space3
            width: slidesFlick.width - Theme.space3 * 2
            spacing: Theme.space3
            Repeater {
                model: view.kind === "slides" && !view.stage ? view.office.slides || [] : []
                delegate: Column {
                    required property var modelData
                    required property int index
                    width: slidesColumn.width
                    spacing: Theme.space1
                    Text {
                        visible: (view.office.slides || []).length > 1
                        text: qsTr("第 %1 张幻灯片").arg(index + 1)
                        color: view.subtle
                        font.pixelSize: Theme.fontCaption
                    }
                    Image {
                        visible: index === 0 && !!view.ctl && view.ctl.imageSource.toString() !== ""
                        width: parent.width
                        height: visible && sourceSize.width > 0 ? width * sourceSize.height / sourceSize.width : 0
                        source: visible ? view.ctl.imageSource : ""
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                    }
                    Loader {
                        width: parent.width
                        active: !(index === 0 && !!view.ctl && view.ctl.imageSource.toString() !== "")
                        sourceComponent: slideCard
                        onLoaded: item.slide = Qt.binding(() => modelData)
                    }
                }
            }
            Text {
                visible: text !== ""
                text: view.kind === "slides" ? view.office.note || "" : ""
                color: view.subtle
                font.pixelSize: Theme.fontCaption
            }
        }
    }
    // Quick Look: one slide on the stage; the page pill is Quick Look's own
    Flickable {
        objectName: "office-slide"
        anchors.fill: parent
        anchors.margins: Theme.space5
        visible: view.kind === "slides" && view.stage
        clip: true
        contentHeight: Math.max(height, lookSlide.implicitHeight)
        boundsBehavior: Flickable.StopAtBounds
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: e => view.zoomKey(e.angleDelta.y > 0 ? "in" : "out")
        }
        Loader {
            id: lookSlide
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(0, (parent.height - implicitHeight) / 2)
            width: Math.min(parent.width, 960 * view.zoom)
            active: view.kind === "slides" && view.stage
            sourceComponent: slideCard
            onLoaded: {
                item.slide = Qt.binding(() => (view.office.slides || [])[view.ctl ? view.ctl.page : 0] || ({}));
                item.scale = Qt.binding(() => view.zoom);
            }
        }
    }

    // Quick Look's document zoom chip (quick_look.rs:230-270): only while zoomed; a click goes back to 100%
    Rectangle {
        objectName: "ql-doc-zoom"
        visible: view.stage && view.zoomStep !== 2
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space3
        radius: Theme.radiusFull
        color: Theme.popover
        border.color: Theme.border
        height: 26
        width: zoomText.implicitWidth + Theme.space3 * 2
        Text { id: zoomText; anchors.centerIn: parent; text: Math.round(view.zoom * 100) + "%"; color: Theme.foreground; font.pixelSize: Theme.fontCaption }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: view.zoomKey("reset") }
        B.ToolTip.visible: zoomHover.hovered
        B.ToolTip.text: qsTr("回到 100%（以 Ctrl+滚轮或 Ctrl+= 与 Ctrl+- 缩放）")
        HoverHandler { id: zoomHover }
    }
}
