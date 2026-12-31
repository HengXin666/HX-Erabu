// The user's own context-menu commands (自定义命令 → 编辑命令…, or the toolbar's settings button): each is an
// external program run with the selection, {file} {files} {dir} filled in; kept in ~/.config/hx-erabu/commands.json
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Dialog {
    id: dlg
    property var rows: []        // the list being edited; saved on 保存
    property int current: -1
    property var view: ({})      // the click it was opened from, for the preview
    readonly property var targetNames: [["file", qsTr("单个文件")], ["folder", qsTr("单个文件夹")], ["multi", qsTr("多选")], ["empty", qsTr("空白处")]]
    readonly property var row: current >= 0 && current < rows.length ? rows[current] : null
    readonly property var argv: row && visible ? FileActions.previewCommand(row.command, view) : []

    function show(context) {
        view = context || ({});
        rows = FileActions.commands.map(c => Object.assign({}, c));
        current = rows.length > 0 ? 0 : -1;
        open();
    }
    function edit(key, value) {
        const copy = rows.slice();
        copy[current] = Object.assign({}, copy[current], { [key]: value });
        rows = copy;
    }
    function add() {
        rows = rows.concat([{ name: qsTr("新命令"), command: "konsole --hold -e du -sh {files}", targets: ["file", "folder", "multi"],
                              mimeTypes: [], icon: "square-terminal" }]);
        current = rows.length - 1;
        Qt.callLater(() => { name.forceActiveFocus(); name.selectAll(); });
    }
    function remove() {
        const copy = rows.slice();
        copy.splice(current, 1);
        rows = copy;
        current = Math.min(current, rows.length - 1);
    }

    title: qsTr("自定义命令")
    text: qsTr("在右键菜单「自定义命令」里运行外部程序。{file} 第一个选中项, {files} 全部选中项, {dir} 当前文件夹; 不经过 shell, 需要管道时写 sh -c '…' sh {files}")
    iconName: "command"
    dialogWidth: 620

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space3
        Rectangle {
            Layout.preferredWidth: 180
            Layout.preferredHeight: 232
            radius: Theme.radiusMd
            color: Theme.muted
            border.color: Theme.border
            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                model: dlg.rows
                currentIndex: dlg.current
                spacing: 2
                delegate: SidebarItem {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    text: modelData.name
                    // its own Lucide icon; a theme name or image path shows in the menu, here the terminal stands in
                    iconName: Icons.path(modelData.icon || "") !== "" ? modelData.icon : "square-terminal"
                    selected: index === dlg.current
                    onClicked: dlg.current = index
                }
            }
            Text {
                anchors.centerIn: parent
                visible: dlg.rows.length === 0
                text: qsTr("还没有命令")
                color: Theme.textFaint
                font.pixelSize: Theme.fontSmall
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: Theme.space2
            enabled: !!dlg.row
            opacity: dlg.row ? 1 : 0.5
            TextField { id: name; Layout.fillWidth: true; placeholderText: qsTr("名称"); text: dlg.row ? dlg.row.name : ""; onTextEdited: dlg.edit("name", text) }
            TextField {
                Layout.fillWidth: true
                placeholderText: qsTr("命令, 如 gimp {files}")
                iconName: "square-terminal"
                font.family: HxUtil.monoFamily
                text: dlg.row ? dlg.row.command : ""
                error: !!dlg.row && dlg.row.command !== "" && dlg.argv.length === 0
                onTextEdited: dlg.edit("command", text)
            }
            Flow {
                Layout.fillWidth: true
                spacing: Theme.space3
                Repeater {
                    model: dlg.targetNames
                    Row {
                        required property var modelData
                        spacing: Theme.space1
                        ToggleSwitch {
                            checked: !!dlg.row && dlg.row.targets.indexOf(parent.modelData[0]) >= 0
                            onToggled: {
                                const t = dlg.row.targets.filter(x => x !== parent.modelData[0]);
                                dlg.edit("targets", checked ? t.concat([parent.modelData[0]]) : t);
                            }
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: parent.modelData[1]; color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
                    }
                }
            }
            TextField {
                Layout.fillWidth: true
                placeholderText: qsTr("只对这些类型 (可空), 如 image/*, application/pdf")
                iconName: "filter"
                text: dlg.row ? dlg.row.mimeTypes.join(", ") : ""
                onTextEdited: dlg.edit("mimeTypes", text.split(",").map(s => s.trim()).filter(s => s))
            }
            TextField {
                Layout.fillWidth: true
                placeholderText: qsTr("图标: Lucide 名、主题图标名或图片路径")
                iconName: Icons.path(text) !== "" ? text : "image"
                text: dlg.row ? dlg.row.icon : ""
                onTextEdited: dlg.edit("icon", text)
            }
            Text {
                Layout.fillWidth: true
                visible: !!dlg.row
                text: dlg.argv.length > 0 ? qsTr("将运行: ") + dlg.argv.map(a => /[\s'"]/.test(a) || a === "" ? "'" + a + "'" : a).join(" ")
                                          : qsTr("命令为空或引号没有闭合")
                color: dlg.argv.length > 0 ? Theme.textFaint : Theme.destructive
                font.pixelSize: Theme.fontCaption
                font.family: HxUtil.monoFamily
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
            }
        }
    }

    buttons: [
        Button { text: qsTr("添加"); iconName: "plus"; kind: "ghost"; onClicked: dlg.add() },
        Button { text: qsTr("删除"); iconName: "trash"; kind: "ghost"; enabled: !!dlg.row; onClicked: dlg.remove() },
        Item { Layout.fillWidth: true },
        Button { text: qsTr("取消"); kind: "ghost"; onClicked: dlg.close() },
        Button { text: qsTr("保存"); kind: "primary"; onClicked: if (FileActions.setCommands(dlg.rows)) dlg.close() }
    ]
}
