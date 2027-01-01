// Quick Look (Space): a card over the dimmed window, sized from it (LOOK_SHARE 0.88) and resizable by its edges;
// a title bar with the item's icon, name, details line, Open, Open with, Open file location (search results) and
// Close; the item on a stage (pictures zoom and pan, PDF pages turn, text reads like an editor); a bottom bar with
// the key hints and the item's position with previous / next. Arke: crates/app/src/explorer/preview/quick_look.rs
// (render_quick_look 40-201, quick_look_header 450-548, look_meta 551-605, quick_look_footer 609-718, look_hints
// 1432-1465, LOOK_SHARE 1472) and the keys in explorer/selection.rs (move_left / move_right 259-305, vertical_step
// 415-421, escape 584-611) and preview.rs (toggle_quick_look, turn_pdf_page, look_zoom_key, look_open_with_key).
// The host keeps `path` on the list's cursor and moves the cursor on stepRequested / jumpRequested:
//   QuickLookWindow { path: cursorPath; index: cursorRow; count: rows; sideBySide: gridView
//                     onStepRequested: d => moveCursor(d); onOpenRequested: (p, dir) => open(p, dir) }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

FocusScope {
    id: look
    // what the host hands over
    property string path: ""
    property var fallback: ({})
    property int index: -1            // the cursor's row
    property int count: 0
    property bool sideBySide: false   // icons / photo wall: items side by side, so ← → are items, not pages
    property bool searchMode: false
    property Item focusBack: null
    // looks
    property real share: 0.88          // LOOK_SHARE
    property int maxWidth: 1400
    property int minCardWidth: 420
    property int minCardHeight: 300
    property int hintsMinWidth: 640    // look_hints_min_w
    property int barHeight: 52
    property int footerHeight: 36
    property color scrim: Theme.scrim
    property real cardWidth: 0         // set by dragging an edge; 0 = from the window
    property real cardHeight: 0

    readonly property bool opened: visible && !closing
    property bool closing: false
    readonly property alias controller: ctl

    signal stepRequested(int delta)          // -1 previous, +1 next
    signal jumpRequested(string where)       // pageUp pageDown home end, when there are no pages to turn
    signal openRequested(string path, bool isDir)
    signal openWithRequested(string path)
    signal revealRequested(string path)
    signal passwordRequested(string path)
    signal closed()

    function open() {
        if (visible && !closing) return;
        closing = false;
        visible = true;
        opacity = 1;
        card.forceActiveFocus();
    }
    function close() {
        if (!visible || closing) return;
        closing = true;          // fades out (motion::Leaving); the item stays until it is gone
        fade.start();
    }
    function toggle() { if (opened) close(); else open(); }

    anchors.fill: parent
    visible: false
    z: 1000
    opacity: 0
    NumberAnimation { id: fade; target: look; property: "opacity"; to: 0; duration: Theme.durFast
        onFinished: { look.visible = false; look.closing = false; look.closed(); if (look.focusBack) look.focusBack.forceActiveFocus(); } }
    Behavior on opacity { enabled: !look.closing; NumberAnimation { duration: Theme.durFast } }

    PreviewController {
        id: ctl
        path: look.path
        fallback: look.fallback
        active: look.visible
        pageTarget: Qt.size(stage.width * Screen.devicePixelRatio, stage.height * Screen.devicePixelRatio)
    }

    // the dimmed window; a click on it closes
    Rectangle {
        anchors.fill: parent
        color: look.scrim
        MouseArea { anchors.fill: parent; onClicked: look.close(); onWheel: w => w.accepted = true }
    }

    Rectangle {
        id: card
        focus: true
        anchors.centerIn: parent
        width: Math.max(look.minCardWidth, Math.min(look.cardWidth > 0 ? look.cardWidth : parent.width * look.share, parent.width - 16, look.maxWidth))
        height: Math.max(look.minCardHeight, Math.min(look.cardHeight > 0 ? look.cardHeight : parent.height * look.share, parent.height - 16))
        radius: Theme.radiusXl
        color: Theme.popover
        border.color: Theme.border
        clip: true
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: w => w.accepted = false } // clicks stay on the card

        Keys.onPressed: e => {
            const ctrl = e.modifiers & Qt.ControlModifier, shift = e.modifiers & Qt.ShiftModifier;
            const pages = (ctl.kind === "pdf" || ctl.kind === "slides") && ctl.pages > 1;
            let done = true;
            if (e.key === Qt.Key_Escape || (e.key === Qt.Key_Space && !ctrl)) look.close();
            else if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && ctrl && shift) {
                if (!ctl.isDir) look.openWithRequested(ctl.itemPath); // look_open_with_key (#795)
            } else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                look.openRequested(ctl.itemPath, ctl.isDir);          // look_open: Quick Look closes
                look.close();
            } else if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) {
                // where items are under each other a PDF turns first (selection.rs:259-291 move_left, move_right), then the item
                const fwd = e.key === Qt.Key_Right;
                if (!(pages && !look.sideBySide && ctl.turnPage(fwd ? "next" : "prev"))) look.stepRequested(fwd ? 1 : -1);
            } else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                look.stepRequested(e.key === Qt.Key_Down ? 1 : -1);    // vertical_step: one by one in every view
            } else if (e.key === Qt.Key_PageUp || e.key === Qt.Key_PageDown || e.key === Qt.Key_Home || e.key === Qt.Key_End) {
                const turn = e.key === Qt.Key_PageUp ? "prev" : e.key === Qt.Key_PageDown ? "next" : e.key === Qt.Key_Home ? "first" : "last";
                if (!(pages && ctl.turnPage(turn)))
                    look.jumpRequested(e.key === Qt.Key_PageUp ? "pageUp" : e.key === Qt.Key_PageDown ? "pageDown" : e.key === Qt.Key_Home ? "home" : "end");
            } else if (ctrl && (e.key === Qt.Key_Equal || e.key === Qt.Key_Plus)) done = stageBody.zoomKey("in");
            else if (ctrl && e.key === Qt.Key_Minus) done = stageBody.zoomKey("out");
            else if (ctrl && e.key === Qt.Key_0) done = stageBody.zoomKey("reset");
            else if (ctrl && e.key === Qt.Key_A) done = stageBody.selectAll(); // #2450: the text in Quick Look
            else done = false;
            e.accepted = done;
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            // title bar (quick_look_header)
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: look.barHeight
                Layout.leftMargin: Theme.space4
                Layout.rightMargin: Theme.space2
                spacing: Theme.space3
                Image { source: ctl.iconName; sourceSize: Qt.size(32, 32); Layout.preferredWidth: 32; Layout.preferredHeight: 32 }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Text { objectName: "ql-name"; Layout.fillWidth: true; text: ctl.name; elide: Text.ElideMiddle; color: Theme.foreground; font.pixelSize: Theme.fontBody; font.weight: Font.DemiBold }
                    Text { objectName: "ql-meta"; Layout.fillWidth: true; text: ctl.meta; elide: Text.ElideRight; color: Theme.mutedForeground; font.pixelSize: Theme.fontCaption }
                }
                Button { objectName: "ql-open"; text: qsTr("打开"); size: "sm"; onClicked: { look.openRequested(ctl.itemPath, ctl.isDir); look.close(); } }
                IconButton { objectName: "ql-open-with"; visible: !ctl.isDir; iconName: "layout-grid"; size: 28; tip: qsTr("打开方式… (Ctrl+Shift+Enter)"); onClicked: look.openWithRequested(ctl.itemPath) }
                IconButton { objectName: "ql-reveal"; visible: look.searchMode; iconName: "folder"; size: 28; tip: qsTr("打开文件所在的位置"); onClicked: look.revealRequested(ctl.itemPath) }
                Rectangle { width: 1; height: 16; color: Theme.border; Layout.leftMargin: 4; Layout.rightMargin: 4 }
                IconButton { objectName: "quick-look-close"; iconName: "x"; size: 28; tip: qsTr("关闭 (Esc)"); onClicked: look.close() }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }
            // the stage
            Rectangle {
                id: stage
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: ["image", "pdf", "video", "document", "workbook", "slides"].includes(ctl.kind) ? Theme.muted : Theme.background // theme::stage()
                clip: true
                PreviewBody {
                    id: stageBody
                    anchors.fill: parent
                    anchors.margins: ctl.kind === "pdf" ? Theme.space5 : 0
                    anchors.bottomMargin: (ctl.kind === "pdf" || ctl.kind === "slides") && ctl.pages > 1 ? 56 : anchors.margins // pdf_pad_bottom
                    stage: true
                    ctl: ctl
                    onPasswordRequested: look.passwordRequested(ctl.itemPath)
                    onOpenEntry: (p, isDir) => { look.openRequested(p, isDir); look.close(); }
                }
                // the page pill (page_controls, quick_look.rs:334-396)
                Rectangle {
                    visible: (ctl.kind === "pdf" || ctl.kind === "slides") && ctl.pages > 1
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: Theme.space3
                    height: 32
                    width: pill.implicitWidth + Theme.space2 * 2
                    radius: Theme.radiusFull
                    color: Theme.popover
                    border.color: Theme.border
                    RowLayout {
                        id: pill
                        anchors.centerIn: parent
                        spacing: Theme.space1
                        IconButton { objectName: "ql-prev-page"; iconName: "chevron-left"; size: 26; enabled: ctl.page > 0; tip: qsTr("上一页"); onClicked: ctl.turnPage("prev") }
                        Text { text: (ctl.kind === "slides" ? qsTr("第 %1 张幻灯片，共 %2 张") : qsTr("第 %1 页，共 %2 页")).arg(ctl.page + 1).arg(ctl.pages); color: Theme.foreground; font.pixelSize: Theme.fontCaption }
                        IconButton { objectName: "ql-next-page"; iconName: "chevron-right"; size: 26; enabled: ctl.page + 1 < ctl.pages; tip: qsTr("下一页"); onClicked: ctl.turnPage("next") }
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }
            // bottom bar (quick_look_footer)
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: look.footerHeight
                Layout.leftMargin: Theme.space4
                Layout.rightMargin: Theme.space2
                spacing: Theme.space4
                Flow {
                    objectName: "ql-hints"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 22
                    clip: true
                    spacing: Theme.space4
                    visible: card.width >= look.hintsMinWidth
                    readonly property bool pages: (ctl.kind === "pdf" || ctl.kind === "slides") && ctl.pages > 1
                    readonly property bool turn: pages && !look.sideBySide
                    Repeater {
                        model: [{ keys: parent.turn ? ["↑", "↓"] : ["←", "→", "↑", "↓"], label: qsTr("上一个/下一个") }]
                               .concat(parent.pages ? [{ keys: parent.turn ? ["←", "→", "PgUp", "PgDn"] : ["PgUp", "PgDn"], label: qsTr("翻页") }] : [])
                               .concat([{ keys: ["Enter"], label: qsTr("打开") }, { keys: ["Esc"], label: qsTr("关闭") }])
                        delegate: Row {
                            required property var modelData
                            spacing: 4
                            Repeater {
                                model: modelData.keys
                                delegate: Rectangle {
                                    required property string modelData
                                    height: 20
                                    width: Math.max(20, capText.implicitWidth + 10)
                                    radius: Theme.radiusSm
                                    color: "transparent"
                                    border.color: Theme.border
                                    Text { id: capText; anchors.centerIn: parent; text: modelData; color: Theme.mutedForeground; font.pixelSize: Theme.fontCaption }
                                }
                            }
                            Text { leftPadding: 2; height: 20; verticalAlignment: Text.AlignVCenter; text: modelData.label; color: Theme.mutedForeground; font.pixelSize: Theme.fontCaption }
                        }
                    }
                }
                Item { Layout.fillWidth: true; visible: card.width < look.hintsMinWidth }
                IconButton { objectName: "ql-prev-item"; iconName: "chevron-up"; size: 26; enabled: look.index > 0; tip: qsTr("上一个项目 (↑)"); onClicked: look.stepRequested(-1) }
                Text {
                    objectName: "ql-position"
                    Layout.minimumWidth: 56
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("%1 / %2").arg(Math.max(0, look.index + 1)).arg(look.count)
                    color: Theme.mutedForeground
                    font.pixelSize: Theme.fontCaption
                }
                IconButton { objectName: "ql-next-item"; iconName: "chevron-down"; size: 26; enabled: look.index >= 0 && look.index + 1 < look.count; tip: qsTr("下一个项目 (↓)"); onClicked: look.stepRequested(1) }
            }
        }

        // the edges size the card; it stays centered, so it grows by twice the pointer's way (look_handle 750-819)
        Repeater {
            model: ["left", "right", "top", "bottom"]
            delegate: MouseArea {
                required property string modelData
                readonly property bool side: modelData === "left" || modelData === "right"
                x: modelData === "right" ? card.width - 6 : 0
                y: modelData === "bottom" ? card.height - 6 : 0
                width: side ? 6 : card.width
                height: side ? card.height : 6
                cursorShape: side ? Qt.SizeHorCursor : Qt.SizeVerCursor
                property real start: 0
                property real startSize: 0
                onPressed: e => { const p = mapToItem(look, e.x, e.y); start = side ? p.x : p.y; startSize = side ? card.width : card.height; }
                onPositionChanged: e => {
                    if (!pressed) return;
                    const p = mapToItem(look, e.x, e.y);
                    const d = (side ? p.x : p.y) - start;
                    const grow = (modelData === "left" || modelData === "top") ? -d * 2 : d * 2;
                    if (side) look.cardWidth = Math.max(look.minCardWidth, startSize + grow);
                    else look.cardHeight = Math.max(look.minCardHeight, startSize + grow);
                }
                onDoubleClicked: { look.cardWidth = 0; look.cardHeight = 0; }
            }
        }
    }
}
