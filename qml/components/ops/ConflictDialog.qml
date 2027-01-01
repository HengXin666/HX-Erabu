// The name conflict question of a copy or move (Arke crates/app/src/explorer/conflict_dialog.rs): one dialog for the
// whole operation, 全部： buttons above the list, a row per taken name with both sides' details and the newer one
// marked, and the row's choice (两者都保留 / 替换 / 跳过; 替换 only for a file against a file); 取消 / 继续.
// Keys as Arke binds them (conflict_dialog.rs:72-91): Enter, Esc, Up / Down / Home / End, Left / Right, 1 2 3,
// Ctrl+1 2 3. All state is the ConflictResolver given as `resolver` (FileActions.conflicts); this file only draws it.
// Preview: qml/components/ops/preview/ConflictDialogPreview.qml
import QtQuick
import QtQuick.Layouts
import HxUi

Dialog {
    id: dlg
    property var resolver: null
    // look
    property int rowsShown: 7      // conflict_dialog.rs ROWS_SHOWN
    property int rowHeight: 64
    property int width_: 560

    readonly property var choiceText: [qsTr("两者都保留"), qsTr("替换"), qsTr("跳过")]
    title: resolver ? resolver.title : ""
    text: resolver ? resolver.text : ""
    iconName: "triangle-alert"
    iconColor: Theme.warning
    dialogWidth: width_
    property bool settled: false
    onOpened: settled = false
    // Esc or the backdrop: 取消 (nothing runs)
    onClosed: if (!settled && resolver && resolver.open) resolver.cancel()
    function go() { settled = true; resolver.proceed(); }
    function stop() { settled = true; resolver.cancel(); }

    Connections {
        target: dlg.resolver
        function onChanged() {
            if (dlg.resolver.open && !dlg.visible) dlg.open();
            else if (!dlg.resolver.open && dlg.visible) { dlg.settled = true; dlg.close(); }
        }
        function onCursorChanged() { list.positionViewAtIndex(dlg.resolver.cursor, ListView.Contain); }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space2
        RowLayout {
            spacing: Theme.space2
            Text { text: qsTr("全部："); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
            Button { size: "sm"; text: qsTr("全部保留两者"); onClicked: dlg.resolver.chooseAll(0) }
            Button { size: "sm"; text: qsTr("全部替换"); onClicked: dlg.resolver.chooseAll(1) }
            Button { size: "sm"; text: qsTr("全部跳过"); onClicked: dlg.resolver.chooseAll(2) }
        }
        Text { text: qsTr("名称已被占用的项目"); color: Theme.mutedForeground; font.pixelSize: Theme.fontCaption }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(count, dlg.rowsShown) * dlg.rowHeight
            clip: true
            model: dlg.resolver
            currentIndex: dlg.resolver ? dlg.resolver.cursor : -1
            delegate: Rectangle {
                id: row
                required property int index
                required property string rel
                required property string incoming
                required property string existing
                required property int newer
                required property int choice
                required property bool allowsReplace
                required property bool dir
                width: ListView.view.width
                height: dlg.rowHeight
                radius: Theme.radiusMd
                color: row.index === dlg.resolver.cursor ? Theme.hover : "transparent"
                TapHandler { onTapped: dlg.resolver.cursor = row.index }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.space2
                    anchors.rightMargin: Theme.space2
                    spacing: Theme.space2
                    Icon { name: row.dir ? "folder" : "file"; size: 18; color: Theme.mutedForeground }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text { Layout.fillWidth: true; text: row.rel; elide: Text.ElideMiddle; color: Theme.foreground; font.pixelSize: Theme.fontBody }
                        Text {
                            Layout.fillWidth: true; elide: Text.ElideRight; font.pixelSize: Theme.fontCaption; color: Theme.mutedForeground
                            text: row.incoming + (row.newer === 1 ? "  · " + qsTr("较新") : "")
                        }
                        Text {
                            Layout.fillWidth: true; elide: Text.ElideRight; font.pixelSize: Theme.fontCaption; color: Theme.mutedForeground
                            text: row.existing + (row.newer === 0 ? "  · " + qsTr("较新") : "")
                        }
                    }
                    SegmentedControl {
                        size: "sm"
                        model: row.allowsReplace ? dlg.choiceText : [dlg.choiceText[0], dlg.choiceText[2]]
                        currentIndex: row.allowsReplace ? row.choice : (row.choice === 2 ? 1 : 0)
                        onActivated: i => dlg.resolver.choose(row.index, row.allowsReplace ? i : (i === 1 ? 2 : 0))
                    }
                }
            }
        }
    }
    buttons: [
        Button { text: qsTr("取消"); kind: "ghost"; onClicked: dlg.stop() },
        Button { text: qsTr("继续"); kind: "primary"; onClicked: dlg.go() }
    ]

    Shortcut { enabled: dlg.visible; sequences: ["Return", "Enter"]; onActivated: dlg.go() }
    Shortcut { enabled: dlg.visible; sequence: "Up"; onActivated: dlg.resolver.moveCursor(-1) }
    Shortcut { enabled: dlg.visible; sequence: "Down"; onActivated: dlg.resolver.moveCursor(1) }
    Shortcut { enabled: dlg.visible; sequence: "Home"; onActivated: dlg.resolver.moveCursor(-1000000) }
    Shortcut { enabled: dlg.visible; sequence: "End"; onActivated: dlg.resolver.moveCursor(1000000) }
    Shortcut { enabled: dlg.visible; sequence: "Left"; onActivated: dlg.resolver.step(dlg.resolver.cursor, -1) }
    Shortcut { enabled: dlg.visible; sequence: "Right"; onActivated: dlg.resolver.step(dlg.resolver.cursor, 1) }
    Shortcut { enabled: dlg.visible; sequence: "1"; onActivated: dlg.resolver.chooseAtCursor(0) }
    Shortcut { enabled: dlg.visible; sequence: "2"; onActivated: dlg.resolver.chooseAtCursor(1) }
    Shortcut { enabled: dlg.visible; sequence: "3"; onActivated: dlg.resolver.chooseAtCursor(2) }
    Shortcut { enabled: dlg.visible; sequence: "Ctrl+1"; onActivated: dlg.resolver.chooseAll(0) }
    Shortcut { enabled: dlg.visible; sequence: "Ctrl+2"; onActivated: dlg.resolver.chooseAll(1) }
    Shortcut { enabled: dlg.visible; sequence: "Ctrl+3"; onActivated: dlg.resolver.chooseAll(2) }
}
