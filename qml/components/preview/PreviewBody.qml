// What the preview draws for one item, in the side pane and on Quick Look's stage: Arke's preview_body
// (crates/app/src/explorer/preview/pane.rs:1085-1176) and quick_look_middle (quick_look.rs:203-228). Everything comes
// from `ctl` (a PreviewController); this file only draws. `stage` is Quick Look: pictures zoom and pan, the text
// gets more room, a PDF shows its page pill.
//   PreviewBody { ctl: controller; stage: false }
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

Item {
    id: body
    property var ctl: null
    property bool stage: false
    // looks, in one place
    property int listRowHeight: 26
    property int nothingIconSize: stage ? 128 : 96   // pane.rs:108 nothing_icon_size
    property int smallIconSize: 32
    property color subtle: Theme.mutedForeground
    property int textSize: Theme.fontSmall

    signal passwordRequested()
    signal openEntry(string path, bool isDir) // a row of a folder's list (preview.rs: clicking enters and selects)

    readonly property string kind: ctl ? ctl.kind : "none"
    readonly property var image: imageLoader.item

    // Ctrl+A / Ctrl+C on the text (select.rs): true when there was text to take
    function selectAll() { return textLoader.item && textLoader.item.selectAllText ? textLoader.item.selectAllText() : false; }
    // Office documents zoom with Ctrl+wheel / Ctrl+= / Ctrl+- in Quick Look (quick_look.rs:230-270)
    function officeZoom(which) { return officeView.visible ? officeView.zoomKey(which) : false; }
    function zoomKey(which) { return imageLoader.item && imageLoader.item.zoomKey ? imageLoader.item.zoomKey(which) : officeZoom(which); }
    function toggleZoom() { if (imageLoader.item && imageLoader.item.toggle) imageLoader.item.toggle(); }

    // the loading skeleton (pane.rs:2102 loading_skeleton): a soft pulse, only after LOADING_GRACE
    Rectangle {
        anchors.fill: parent
        anchors.margins: Theme.space3
        visible: body.kind === "loading" && body.ctl && body.ctl.skeleton
        radius: Theme.radiusMd
        color: Theme.muted
        SequentialAnimation on opacity {
            running: parent.visible
            loops: Animation.Infinite
            NumberAnimation { from: 0.5; to: 1; duration: 600 }
            NumberAnimation { from: 1; to: 0.5; duration: 600 }
        }
    }

    // pictures, PDF pages, a video's frame or an audio file's cover
    Loader {
        id: imageLoader
        anchors.fill: parent
        active: ["image", "pdf", "video", "audio"].includes(body.kind) && !!body.ctl && body.ctl.imageSource.toString() !== ""
        sourceComponent: body.stage ? zoomed : plain
    }
    Component {
        id: plain
        Image {
            source: body.ctl.imageSource
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            autoTransform: true
            // preview.rs:113 IMAGE_SIDE: decoded to 1600 px on the long side at most
            sourceSize: Qt.size(Math.min(1600, width * Screen.devicePixelRatio), Math.min(1600, height * Screen.devicePixelRatio))
            smooth: true
            mipmap: true
        }
    }
    Component {
        id: zoomed
        // quick_look.rs / zoom.rs: fit, the wheel zooms, a click on the chip switches fit and actual size
        Item {
            id: zoomItem
            function toggle() { pan.fitMode = pan.fitMode === "fit" ? "actual" : "fit"; }
            function zoomKey(which) {
                if (which === "in") pan.zoom = Math.min(pan.maxZoom, pan.zoom * pan.zoomStep);
                else if (which === "out") pan.zoom = Math.max(pan.minZoom, pan.zoom / pan.zoomStep);
                else pan.zoom = pan.restZoom;
                return true;
            }
            ZoomPanView {
                id: pan
                anchors.fill: parent
                Image {
                    source: body.ctl.imageSource
                    asynchronous: true
                    autoTransform: true
                    smooth: true
                    mipmap: true
                }
            }
            // the zoom chip (quick_look.rs:398-447): "适应窗口 · 45%" or "100%"
            Rectangle {
                visible: body.kind === "image"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.space3
                radius: Theme.radiusFull
                color: Theme.popover
                border.color: Theme.border
                height: 26
                width: chipText.implicitWidth + Theme.space3 * 2
                Text {
                    id: chipText
                    anchors.centerIn: parent
                    text: (Math.abs(pan.zoom - pan.fitZoom) < 0.001 ? qsTr("适应窗口") + " · " : "") + Math.round(pan.zoom * 100) + "%"
                    color: Theme.foreground
                    font.pixelSize: Theme.fontCaption
                }
                MouseArea { anchors.fill: parent; onClicked: zoomItem.toggle(); cursorShape: Qt.PointingHandCursor }
                B.ToolTip.visible: chipHover.hovered
                B.ToolTip.text: qsTr("在适应窗口与实际大小间切换（滚轮也能缩放）")
                HoverHandler { id: chipHover }
            }
        }
    }

    // a video or audio file: Arke on Linux plays in its GStreamer host; without it the poster frame, as here
    Text {
        visible: (body.kind === "video" || body.kind === "audio") && body.stage
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space3
        text: qsTr("无法在此播放该视频。按 Enter 用默认程序打开")
        color: body.subtle
        font.pixelSize: body.textSize
    }

    // text and code, with line numbers (text.rs code_view); Markdown laid out (markdown_view.rs)
    Loader {
        id: textLoader
        anchors.fill: parent
        active: (body.kind === "text" || body.kind === "markdown") && !!body.ctl
        sourceComponent: body.kind === "markdown" ? markdownView : codeView
    }
    Component {
        id: codeView
        CodeEditor {
            readOnly: true
            text: body.ctl.text
            radius: body.stage ? 0 : Theme.radiusMd
            fontSize: body.stage ? Theme.fontSmall + 1 : Theme.fontSmall
            function selectAllText() { textArea.selectAll(); return true; }
            // the rest of a long file, once scrolled near its end (text.rs: read as it comes into view)
            readonly property var flick: textArea.parent ? textArea.parent.parent : null
            Connections {
                target: flick
                function onContentYChanged() {
                    const f = flick;
                    if (body.ctl.textGoesOn && f && f.contentY + f.height > f.contentHeight - f.height)
                        body.ctl.readMore();
                }
            }
        }
    }
    Component {
        id: markdownView
        Flickable {
            clip: true
            contentHeight: md.implicitHeight + Theme.space4 * 2
            boundsBehavior: Flickable.StopAtBounds
            function selectAllText() { md.selectAll(); return true; }
            B.ScrollBar.vertical: ScrollBar {}
            TextEdit {
                id: md
                x: Theme.space4
                y: Theme.space4
                width: parent.width - Theme.space4 * 2
                readOnly: true
                selectByMouse: true
                textFormat: TextEdit.MarkdownText
                wrapMode: TextEdit.Wrap
                baseUrl: body.ctl.baseUrl
                text: body.ctl.text
                color: Theme.foreground
                selectionColor: Theme.brandSoft
                font.pixelSize: body.stage ? Theme.fontBody : Theme.fontSmall
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
        }
    }

    // a .docx / .xlsx / .pptx (office.rs): the document's blocks, the sheet's grid, the slides' text
    OfficeView {
        id: officeView
        anchors.fill: parent
        visible: ["document", "workbook", "slides"].includes(body.kind)
        ctl: visible ? body.ctl : null
        stage: body.stage
        textSize: body.textSize
        subtle: body.subtle
    }

    // a folder's contents (pane.rs:1235-1336) and an archive's (pane.rs:1338-1441)
    ListView {
        id: list
        anchors.fill: parent
        visible: body.kind === "folder" || body.kind === "archive"
        clip: true
        model: visible && body.ctl ? body.ctl.entries : []
        boundsBehavior: Flickable.StopAtBounds
        B.ScrollBar.vertical: ScrollBar {}
        header: Text {
            visible: body.kind === "archive"
            height: visible ? implicitHeight + Theme.space2 : 0
            width: list.width
            leftPadding: Theme.space2
            text: body.ctl ? body.ctl.listSummary : ""
            color: body.subtle
            font.pixelSize: Theme.fontCaption
            elide: Text.ElideRight
        }
        delegate: Item {
            required property var modelData
            width: list.width
            height: body.listRowHeight
            Rectangle { anchors.fill: parent; radius: Theme.radiusSm; color: rowHover.hovered && body.kind === "folder" ? Theme.hover : "transparent" }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.space2 + modelData.depth * 14
                anchors.rightMargin: Theme.space2
                spacing: Theme.space2
                Image { source: modelData.icon; sourceSize: Qt.size(16, 16); Layout.preferredWidth: 16; Layout.preferredHeight: 16 }
                Text { Layout.fillWidth: true; text: modelData.name; elide: Text.ElideMiddle; color: Theme.foreground; font.pixelSize: body.textSize }
                Text { text: modelData.sizeText; color: body.subtle; font.pixelSize: Theme.fontCaption }
            }
            HoverHandler { id: rowHover }
            TapHandler { enabled: body.kind === "folder"; onTapped: body.openEntry(modelData.path, modelData.isDir) }
        }
        footer: Text {
            readonly property string more: !body.ctl ? "" : body.ctl.more > 0 ? qsTr("还有 %1 项").arg(body.ctl.more)
                                          : body.kind === "archive" && !body.ctl.complete ? qsTr("还有更多项目未列出") : ""
            visible: more !== ""
            height: visible ? implicitHeight + Theme.space2 : 0
            leftPadding: Theme.space2
            topPadding: Theme.space1
            text: more
            color: body.subtle
            font.pixelSize: Theme.fontCaption
        }
    }
    Text {
        anchors.centerIn: parent
        visible: body.kind === "folder" && !!body.ctl && body.ctl.total === 0
        text: qsTr("此文件夹为空")
        color: body.subtle
        font.pixelSize: body.textSize
    }

    // a .gz whose content is not small text (pane.rs:1106-1118), something unreadable (1153-1165), nothing to show
    // (1169-1174), an archive waiting for its password (1178-1224)
    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - Theme.space4 * 2, 420)
        spacing: Theme.space2
        visible: ["gzip", "unreadable", "nothing", "locked"].includes(body.kind)
                 || ((body.kind === "video" || body.kind === "audio" || body.kind === "pdf") && !imageLoader.active && body.ctl && !body.ctl.skeleton)
        Image {
            Layout.alignment: Qt.AlignHCenter
            readonly property int side: body.kind === "nothing" || body.kind === "video" || body.kind === "audio" ? body.nothingIconSize
                                      : body.kind === "gzip" ? 64 : body.smallIconSize
            source: body.kind === "locked" ? "" : body.ctl ? body.ctl.iconName : ""
            visible: body.kind !== "locked"
            sourceSize: Qt.size(side, side)
            Layout.preferredWidth: side
            Layout.preferredHeight: side
        }
        Icon { Layout.alignment: Qt.AlignHCenter; visible: body.kind === "locked"; name: "lock"; size: 32; color: body.subtle }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: text !== ""
            text: !body.ctl ? "" : body.kind === "gzip" ? body.ctl.listSummary : body.kind === "unreadable" ? body.ctl.reason
                : body.kind === "locked" ? qsTr("需要密码才能查看此文件") : ""
            color: body.subtle
            font.pixelSize: body.textSize
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            visible: body.kind === "locked"
            text: qsTr("输入密码")
            size: "sm"
            onClicked: body.passwordRequested()
        }
    }
}
