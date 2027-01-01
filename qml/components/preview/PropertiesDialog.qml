// The Properties window (Alt+Enter, 属性 in the menus): a window of its own, several can be open, one scrolling
// page of cards as Arke's crates/app/src/properties.rs builds it. From the top: what the item is (its picture or
// icon, the name to rename in place, a line or two about it; view.rs:94-231 hero), the quick actions (view.rs:233-
// 311), then General (cards.rs:266-344), Time (489-497), Attributes and security (578-634, with SHA-256 515-576)
// and, for folders, Where the space goes (640-839). Everything applies the moment it is changed; a failure shows
// under the thing that failed. Esc and Ctrl+W close it, Tab / Shift+Tab walk its controls (properties.rs:88-96).
//   PropertiesDialog { paths: ["/home/me/a.txt"] }   (created per request, destroys itself on close)
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import QtQuick.Window
import HxUi
import HxErabu

Window {
    id: win
    property alias paths: props.paths
    property bool canFavorite: false
    property bool isFavorite: false
    property bool destroyOnClose: true
    // looks
    property int cardPadding: Theme.space4
    property int labelWidth: 100    // cards.rs:24 LABEL_W
    property int rowHeight: 42      // cards.rs:32 ROW_H
    readonly property var categoryColors: [Theme.chart1, Theme.chart2, Theme.chart3, Theme.chart4, Theme.chart5, Theme.info, Theme.mutedForeground]
    readonly property alias controller: props

    signal openRequested(string path, bool isDir)
    signal openInNewTabRequested(string path)
    signal openWithRequested(string path)
    signal copyPathRequested(var paths)
    signal favoriteRequested(string path, bool add)
    signal revealRequested(string path)

    title: props.title
    width: 520
    height: Math.min(760, page.implicitHeight + footer.height + 24)
    minimumWidth: 380
    minimumHeight: 320
    color: Theme.background
    onClosing: { props.release(); if (destroyOnClose) Qt.callLater(win.destroy); }

    PropertiesController { id: props }

    Shortcut { sequences: ["Esc", "Ctrl+W"]; context: Qt.WindowShortcut; onActivated: win.close() }

    component Field: RowLayout {
        property string label
        default property alias value: holder.data
        Layout.fillWidth: true
        Layout.minimumHeight: win.rowHeight
        spacing: Theme.space3
        Text { Layout.preferredWidth: win.labelWidth; text: parent.label; color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall; wrapMode: Text.Wrap }
        RowLayout { id: holder; Layout.fillWidth: true; spacing: Theme.space2 }
    }
    component Value: Text {
        Layout.fillWidth: true
        color: Theme.foreground
        font.pixelSize: Theme.fontSmall + 1
        wrapMode: Text.WrapAnywhere
    }
    component Problem: Text {
        Layout.fillWidth: true
        visible: text !== ""
        color: Theme.destructive
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        anchors.bottomMargin: footer.height
        contentHeight: page.implicitHeight + Theme.space4 * 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        B.ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: page
            x: Theme.space4
            y: Theme.space4
            width: scroller.width - Theme.space4 * 2
            spacing: Theme.space4

            // the hero: a photo's own picture or the icon, the name, the summary lines
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space4
                Rectangle {
                    Layout.preferredWidth: 96
                    Layout.preferredHeight: 96 // HERO_H
                    radius: Theme.radiusMd
                    color: props.picture.toString() !== "" ? Theme.muted : "transparent"
                    clip: true
                    Image {
                        anchors.fill: parent
                        source: props.picture.toString() !== "" ? props.picture : props.iconName
                        sourceSize: Qt.size(192, 192)
                        fillMode: props.picture.toString() !== "" ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                        asynchronous: true
                        autoTransform: true
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    TextField {
                        id: nameField
                        objectName: "props-name"
                        Layout.fillWidth: true
                        visible: props.single
                        text: props.name
                        // Enter or leaving the box renames; Esc puts the name on disk back (rename.rs)
                        onAccepted: { props.rename(text); text = Qt.binding(() => props.name); }
                        onActiveFocusChanged: if (!activeFocus && text !== props.name) props.rename(text)
                        Keys.onEscapePressed: e => { if (text !== props.name) { text = props.name; e.accepted = true; } else e.accepted = false; }
                    }
                    Text { visible: !props.single; text: props.name; color: Theme.foreground; font.pixelSize: Theme.fontLarge; font.weight: Font.DemiBold }
                    Problem { objectName: "props-name-error"; text: props.nameError }
                    Repeater {
                        model: props.summaryLines
                        delegate: Text { required property string modelData; Layout.fillWidth: true; text: modelData; color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall; wrapMode: Text.Wrap }
                    }
                }
            }

            // quick actions (view.rs:233-311)
            Flow {
                Layout.fillWidth: true
                spacing: Theme.space2
                readonly property string first: props.paths.length > 0 ? props.paths[0] : ""
                Button { objectName: "props-act-open"; visible: props.single; size: "sm"; iconName: "folder-open"; text: qsTr("打开"); onClicked: win.openRequested(parent.first, !props.isFile) }
                Button { objectName: "props-act-tab"; visible: props.single && !props.isFile && !props.isDrive; size: "sm"; iconName: "panel-right"; text: qsTr("在新标签页中打开"); onClicked: win.openInNewTabRequested(parent.first) }
                Button { objectName: "props-act-with"; visible: props.isFile; size: "sm"; iconName: "layout-grid"; text: qsTr("打开方式…"); onClicked: win.openWithRequested(parent.first) }
                Button { objectName: "props-act-copy"; size: "sm"; iconName: "copy"; text: qsTr("复制路径"); onClicked: win.copyPathRequested(props.paths) }
                Button { objectName: "props-act-fav"; visible: props.single && !props.isFile && !props.isDrive && win.canFavorite; size: "sm"; iconName: "pin"
                         text: win.isFavorite ? qsTr("从收藏夹移除") : qsTr("添加到收藏夹"); onClicked: win.favoriteRequested(parent.first, !win.isFavorite) }
                Button { objectName: "props-act-show"; visible: props.isFile; size: "sm"; iconName: "external-link"; text: qsTr("在文件夹中显示"); onClicked: win.revealRequested(parent.first) }
            }

            // General
            Card {
                objectName: "props-general"
                Layout.fillWidth: true
                title: qsTr("常规")
                padding: win.cardPadding
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Repeater {
                        model: props.generalRows
                        delegate: Field {
                            required property var modelData
                            label: modelData.label
                            Value {
                                objectName: modelData.id
                                text: modelData.value
                                color: modelData.link ? Theme.brand : Theme.foreground
                                font.underline: !!modelData.link && linkHover.hovered
                                HoverHandler { id: linkHover; enabled: !!modelData.link; cursorShape: Qt.PointingHandCursor }
                                TapHandler { enabled: !!modelData.link; onTapped: win.revealRequested(modelData.link) }
                            }
                            Text {
                                objectName: "props-stop"
                                visible: !!modelData.stoppable
                                text: qsTr("停止")
                                color: Theme.brand
                                font.pixelSize: Theme.fontSmall
                                font.underline: true
                                TapHandler { onTapped: props.stopCounting() }
                            }
                        }
                    }
                    Field {
                        visible: props.isFile
                        label: qsTr("打开方式")
                        Value { objectName: "props-opens-with"; text: props.opensWith }
                        Button { size: "sm"; kind: "ghost"; text: qsTr("更改…"); onClicked: win.openWithRequested(props.paths[0]) }
                    }
                    Field {
                        visible: props.linkTarget !== ""
                        label: qsTr("链接目标")
                        Value { objectName: "props-link-target"; text: props.linkTarget }
                    }
                }
            }

            // Time
            Card {
                objectName: "props-times"
                Layout.fillWidth: true
                visible: props.timeRows.length > 0
                title: qsTr("时间")
                padding: win.cardPadding
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Repeater {
                        model: props.timeRows
                        delegate: Field {
                            required property var modelData
                            label: modelData.label
                            Value { objectName: modelData.id; text: modelData.value }
                        }
                    }
                }
            }

            // Attributes and security
            Card {
                objectName: "props-attributes"
                Layout.fillWidth: true
                title: qsTr("属性与安全")
                padding: win.cardPadding
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    CheckBox {
                        objectName: "props-readonly"
                        text: qsTr("只读")
                        checkState: props.readOnly === "on" ? Qt.Checked : props.readOnly === "mixed" ? Qt.PartiallyChecked : Qt.Unchecked
                        onToggled: props.setReadOnlyOn(checked)
                    }
                    // file_details.rs:96-103: on Linux hidden is the name's leading dot, which the checkbox cannot set
                    CheckBox {
                        objectName: "props-hidden"
                        text: qsTr("隐藏")
                        enabled: false
                        checkState: props.hidden === "on" ? Qt.Checked : props.hidden === "mixed" ? Qt.PartiallyChecked : Qt.Unchecked
                        B.ToolTip.visible: hiddenHover.hovered
                        B.ToolTip.text: qsTr("以 “.” 开头的名字即隐藏")
                        HoverHandler { id: hiddenHover }
                    }
                    CheckBox {
                        objectName: "props-recursive"
                        visible: props.anyFolder && !props.isDrive
                        text: qsTr("应用到包含的项目")
                        checked: props.recursive
                        onToggled: props.recursive = checked
                    }
                    Problem { objectName: "props-attr-error"; text: props.attrError }
                    Field {
                        visible: props.isFile
                        label: "SHA-256"
                        Button { objectName: "props-hash"; visible: props.hashState === "idle"; size: "sm"; text: qsTr("计算"); onClicked: props.startHash() }
                        Value { objectName: "props-hash-progress"; visible: props.hashState === "running"; text: props.hashPercent + "%"; Layout.fillWidth: false }
                        Text { visible: props.hashState === "running"; text: qsTr("取消"); color: Theme.brand; font.underline: true; font.pixelSize: Theme.fontSmall
                               TapHandler { onTapped: props.cancelHash() } }
                        Value {
                            objectName: "props-hash-value"
                            visible: props.hashState === "done" || props.hashState === "failed"
                            text: props.hashState === "done" ? props.hash.slice(0, 32) + "\n" + props.hash.slice(32) : props.hash
                            color: props.hashState === "failed" ? Theme.destructive : Theme.foreground
                            font.family: Theme.fontMono
                        }
                        Button { objectName: "props-hash-copy"; visible: props.hashState === "done"; size: "sm"; text: qsTr("复制"); onClicked: { clip.text = props.hash; clip.selectAll(); clip.copy(); } }
                    }
                    TextEdit { id: clip; visible: false }
                }
            }

            // Where the space goes (folders)
            Card {
                objectName: "props-space"
                Layout.fillWidth: true
                visible: props.anyFolder && !props.isDrive && (props.counting === "running" || props.space.total !== undefined)
                title: qsTr("空间用在哪里")
                padding: win.cardPadding
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    Text { visible: props.space.total === undefined; text: qsTr("正在计算…"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
                    // the bar: one part per category, biggest first
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 10
                        radius: 5
                        color: Theme.muted
                        clip: true
                        visible: (props.space.categories || []).length > 0
                        Row {
                            anchors.fill: parent
                            Repeater {
                                model: props.space.categories || []
                                delegate: Rectangle { required property var modelData; height: 10; width: parent.width * modelData.share; color: win.categoryColors[modelData.index] }
                            }
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: Theme.space3
                        Repeater {
                            model: props.space.categories || []
                            delegate: Row {
                                required property var modelData
                                spacing: 6
                                Rectangle { width: 8; height: 8; radius: 4; anchors.verticalCenter: parent.verticalCenter; color: win.categoryColors[modelData.index] }
                                Text { text: modelData.name + " " + modelData.sizeText; color: Theme.foreground; font.pixelSize: Theme.fontSmall }
                            }
                        }
                    }
                    Repeater {
                        model: props.space.largest || []
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Icon { name: "folder"; size: 14; color: Theme.mutedForeground }
                            Text { Layout.fillWidth: true; text: modelData.name; elide: Text.ElideMiddle; color: Theme.foreground; font.pixelSize: Theme.fontSmall }
                            Text { text: modelData.sizeText; color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
                        }
                    }
                }
            }
        }
    }

    // footer: Close (view.rs:352-404; "Windows properties…" is Windows only)
    Rectangle {
        id: footer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 56
        color: Theme.background
        Rectangle { width: parent.width; height: 1; color: Theme.border }
        Button {
            objectName: "props-close"
            anchors.right: parent.right
            anchors.rightMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            kind: "primary"
            text: qsTr("关闭")
            onClicked: win.close()
        }
    }
}
