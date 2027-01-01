// CommandPalette: Arke's Ctrl+T box over the window, Ctrl+Shift+P with ">" typed for commands (crates/app/src/
// palette.rs render, workspace/palette_overlay.rs): a scrim, the panel at the top, the box, up to 8 rows (10 commands)
// and the key hints. The rows are PaletteModel's; a choice is emitted (chosen) for the window to act on, a command is
// run through Commands. Look sets every colour and length.
//   CommandPalette { id: palette; anchors.fill: parent; onChosen: (source, target, split) => Picker.navigate(target) }
//   palette.open(false)   // folders;  palette.open(true) // commands
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Item {
    id: root
    visible: false
    z: 1000
    property var model: PaletteModel
    // the panel's width: Arke's palette is 560 px at 100 % (palette_overlay.rs)
    property int panelWidth: Look.px(560)
    signal chosen(string source, string target, bool split)
    signal dismissed()

    function open(commands) {
        model.refresh();
        field.text = commands ? ">" : "";
        visible = true;
        field.forceActiveFocus();
    }
    function close() {
        if (!visible)
            return;
        visible = false;
        dismissed();
    }
    function choose(split) {
        const r = model.choose(split);
        if (r.source === undefined)
            return;
        close();
        if (r.source !== "command")
            chosen(r.source, r.target, split);
    }
    // Arke's StyledText marks: the matched letters in the accent, strong (palette.rs:313-318)
    function marked(text, marks) {
        const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
        let out = "", at = 0;
        for (const m of marks || []) {
            out += esc(text.slice(at, m[0]));
            out += "<b><font color=\"" + Look.signal + "\">" + esc(text.slice(m[0], m[1])) + "</font></b>";
            at = m[1];
        }
        return out + esc(text.slice(at));
    }

    Rectangle { anchors.fill: parent; color: Look.scrim } // scrim(): a lighter veil that keeps where you are in view
    MouseArea { anchors.fill: parent; onClicked: root.close() }

    Rectangle {
        id: panel
        objectName: "paletteCard"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Look.px(72)
        width: Math.min(root.panelWidth, root.width - Look.s24 * 2)
        height: col.implicitHeight
        radius: Look.r12
        color: Look.overlay
        border.width: 1
        border.color: Look.line
        MouseArea { anchors.fill: parent } // clicks inside do not close it

        ColumnLayout {
            id: col
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 0
            TextField {
                id: field
                objectName: "paletteField"
                Layout.fillWidth: true
                Layout.margins: Look.s8
                iconName: root.model.commandMode ? "chevron-right" : "search"
                placeholderText: qsTr("输入文件夹或路径，输入 > 搜索命令") // palette.placeholder
                onTextChanged: root.model.query = text
                Keys.onUpPressed: root.model.up()
                Keys.onDownPressed: root.model.down()
                Keys.onEscapePressed: root.close()
                Keys.onReturnPressed: e => root.choose((e.modifiers & Qt.ShiftModifier) && !root.model.commandMode)
                Keys.onEnterPressed: e => root.choose((e.modifiers & Qt.ShiftModifier) && !root.model.commandMode)
            }
            ListView {
                id: list
                objectName: "paletteRows"
                Layout.fillWidth: true
                Layout.preferredHeight: contentHeight
                Layout.bottomMargin: count > 0 ? Look.s4 : 0
                interactive: false
                model: root.model
                currentIndex: root.model.highlighted
                delegate: Rectangle {
                    id: row
                    required property int index
                    required property string name
                    required property string parentText
                    required property var nameMarks
                    required property var parentMarks
                    required property string tag
                    required property string icon
                    required property string source
                    readonly property bool on: index === root.model.highlighted
                    width: ListView.view.width - Look.s4 * 2
                    x: Look.s4
                    height: Look.s32 + Look.s4
                    radius: Look.r8
                    // the panel owns the keyboard: the highlighted row is a focused list's selection
                    color: on ? Look.listSelection : hover.hovered ? Look.wash : "transparent"
                    HoverHandler { id: hover }
                    TapHandler { onTapped: { root.model.highlighted = row.index; root.choose(false); } }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Look.s12
                        anchors.rightMargin: Look.s12
                        spacing: Look.s12
                        Icon { name: row.icon; size: Look.icon; color: Look.textMuted }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Look.s8
                            Text {
                                Layout.maximumWidth: implicitWidth
                                Layout.fillWidth: true
                                text: root.marked(row.name, row.nameMarks)
                                textFormat: Text.StyledText
                                color: Look.text
                                font: Look.font(Look.fs14, true)
                                elide: Text.ElideRight
                            }
                            // kept when empty (a command has no parent): it takes the row's spare width, so the name
                            // stays at the start and the key at the end
                            Text {
                                Layout.fillWidth: true
                                text: root.marked(row.parentText, row.parentMarks)
                                textFormat: Text.StyledText
                                color: Look.textSubtle
                                font: Look.font(Look.fs12)
                                elide: Text.ElideLeft // the end of the parent stays
                            }
                        }
                        Text { text: row.tag; color: Look.textSubtle; font: Look.font(Look.fs12) }
                    }
                }
            }
            Text {
                visible: list.count === 0 && !root.model.commandMode && field.text !== ""
                Layout.margins: Look.s12
                text: qsTr("没有匹配的位置；输入完整路径可直接前往") // palette.no_match
                color: Look.textSubtle
                font: Look.font(Look.fs13)
            }
            // the footer: key hints (render_footer, palette.rs:372-430)
            Rectangle { Layout.fillWidth: true; height: 1; color: Look.line }
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: Look.s32 + Look.s4
                Layout.leftMargin: Look.s16
                Layout.rightMargin: Look.s16
                spacing: Look.s16
                Repeater {
                    model: root.model.commandMode
                        ? [["Enter", qsTr("运行")], ["Esc", qsTr("关闭")]]
                        : [["Enter", qsTr("打开")], ["Esc", qsTr("关闭")]]
                    delegate: RowLayout {
                        required property var modelData
                        spacing: Look.s6
                        Keycap { text: modelData[0] }
                        Text { text: modelData[1]; color: Look.textSubtle; font: Look.font(Look.fs12) }
                    }
                }
                Item { Layout.fillWidth: true }
                Text {
                    visible: !root.model.commandMode
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                    // palette.find_files_hint with focus_filter's key (with_key)
                    text: qsTr("查找文件：筛选框") + (Commands.revision >= 0 && Commands.keyText("focus_filter") !== "" ? " (" + Commands.keyText("focus_filter") + ")" : "")
                    color: Look.textSubtle
                    font: Look.font(Look.fs12)
                }
            }
        }
    }
}
