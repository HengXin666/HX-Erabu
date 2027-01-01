// ShortcutsList: Settings › Keyboard shortcuts (workspace/settings_panel/shortcuts.rs): every command with its keys,
// searchable by name or key (shortcuts.search); a key is added by pressing it (shortcuts.press, Esc cancels), one
// that another command has asks first whether to take it (shortcuts.taken / shortcuts.take), a key is removed from its
// chip, a changed command is put back with ↺, and "全部恢复默认" puts them all back (shortcuts.reset_all). The list and
// what each key does are Commands'; this draws them.
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

ColumnLayout {
    id: root
    spacing: Look.s8
    property string filter: ""
    property string recording: ""   // the command a key is being recorded for
    property string pendingKey: ""  // a key another command has, waiting for the answer
    readonly property bool busy: recording !== ""

    function matches(name, keys) {
        const f = filter.trim().toLowerCase();
        return f === "" || name.toLowerCase().includes(f) || keys.some(k => k.toLowerCase().includes(f));
    }
    function record(key) {
        if (key === "")
            return;
        const others = Commands.holders(key, recording);
        if (others.length > 0) {
            pendingKey = key;
            takeDialog.text = qsTr("“%1” 已用于 “%2”，改给 “%3” 吗？").arg(key).arg(Commands.name(others[0])).arg(Commands.name(recording));
            takeDialog.open();
            return;
        }
        Commands.addKey(recording, key);
        recording = "";
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Look.s8
        SearchField {
            Layout.fillWidth: true
            size: "sm"
            placeholderText: qsTr("搜索命令或按键") // shortcuts.search
            onTextChanged: root.filter = text
        }
        Button { text: qsTr("全部恢复默认"); kind: "ghost"; size: "sm"; onClicked: Commands.resetAllKeys() }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: rows.implicitHeight
        radius: Look.r8
        color: Look.card
        border.width: 1
        border.color: Look.line
        Column {
            id: rows
            width: parent.width
            Repeater {
                model: Commands
                delegate: Item {
                    id: cmd
                    required property int index
                    required property string id
                    required property string name
                    required property var keys
                    required property bool changed
                    required property bool global
                    readonly property bool shown: !global && root.matches(name, keys)
                    objectName: "shortcut-" + id
                    width: rows.width
                    height: shown ? Look.hRow + Look.s8 : 0
                    visible: shown
                    Rectangle { visible: cmd.index > 0; width: parent.width; height: 1; color: Look.line }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Look.s16
                        anchors.rightMargin: Look.s12
                        spacing: Look.s8
                        Text {
                            Layout.fillWidth: true
                            text: cmd.name
                            color: Look.text
                            font: Look.font(Look.fs14)
                            elide: Text.ElideRight
                        }
                        Repeater {
                            model: cmd.keys
                            delegate: Rectangle {
                                required property string modelData
                                implicitWidth: keyRow.implicitWidth + Look.s6 * 2
                                implicitHeight: Look.hCtlXs
                                radius: Look.r4
                                color: keyHover.hovered ? Look.washStrong : Look.wash
                                border.width: 1
                                border.color: Look.line
                                RowLayout {
                                    id: keyRow
                                    anchors.centerIn: parent
                                    spacing: Look.s4
                                    Text { text: modelData; color: Look.textMuted; font: Look.font(Look.fs12) }
                                    Icon { visible: keyHover.hovered; name: "x"; size: Look.iconSm; color: Look.textMuted }
                                }
                                HoverHandler { id: keyHover }
                                TapHandler { onTapped: Commands.removeKey(cmd.id, modelData) } // shortcuts.remove
                            }
                        }
                        Text {
                            visible: cmd.keys.length === 0 && root.recording !== cmd.id
                            text: qsTr("未设置") // shortcuts.none
                            color: Look.textSubtle
                            font: Look.font(Look.fs12)
                        }
                        Rectangle { // the key being recorded
                            visible: root.recording === cmd.id
                            objectName: "recorder"
                            implicitWidth: pressText.implicitWidth + Look.s12
                            implicitHeight: Look.hCtlXs
                            radius: Look.r4
                            color: Look.signalWash
                            border.width: 1
                            border.color: Look.signal
                            focus: visible
                            Text { id: pressText; anchors.centerIn: parent; text: qsTr("请按下按键（Esc 取消）"); color: Look.text; font: Look.font(Look.fs12) }
                            Keys.onPressed: e => {
                                e.accepted = true;
                                if (e.key === Qt.Key_Escape && e.modifiers === Qt.NoModifier) { root.recording = ""; return; }
                                root.record(Commands.keyOf(e.key, e.modifiers));
                            }
                            onVisibleChanged: if (visible) forceActiveFocus()
                        }
                        IconButton { iconName: "plus"; size: Look.hCtlXs; iconSize: Look.iconSm; tip: qsTr("添加按键"); onClicked: root.recording = cmd.id } // shortcuts.add
                        IconButton { visible: cmd.changed; iconName: "rotate-ccw"; size: Look.hCtlXs; iconSize: Look.iconSm; tip: qsTr("恢复默认"); onClicked: Commands.resetKeys(cmd.id) }
                    }
                }
            }
        }
    }
    ConfirmDialog {
        id: takeDialog
        title: qsTr("按键已被占用") // shortcuts.taken
        confirmText: qsTr("改用于此命令") // shortcuts.take
        onAccepted: { Commands.addKey(root.recording, root.pendingKey); root.recording = ""; root.pendingKey = ""; }
        onRejected: { root.pendingKey = ""; }
    }
}
