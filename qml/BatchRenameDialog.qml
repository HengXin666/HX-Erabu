// Batch rename (F2 on several items, or 批量重命名… in the menu): find / replace, numbering or letter case, a
// live preview of every new name with problems marked, then one job that 撤销 (Ctrl+Z) takes back whole
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Dialog {
    id: dlg
    property var paths: []
    readonly property var modes: ["replace", "number", "case"]
    readonly property var cases: ["lower", "upper", "title"]
    readonly property var rule: ({ mode: modes[modeBar.currentIndex], find: find.text, replace: repl.text,
                                   regex: regex.checked, matchCase: matchCase.checked, pattern: pattern.text,
                                   start: Number(start.text) || 0, step: Number(step.text) || 1,
                                   letterCase: cases[caseBar.currentIndex], includeExtension: ext.checked })
    readonly property var preview: visible ? FileActions.previewRename(paths, rule) : ({ rows: [], changed: 0 })
    readonly property var problems: ({ invalid: qsTr("名称无效"), duplicate: qsTr("重名"), exists: qsTr("已存在") })

    function show(list, mode) { // mode: 0 replace, 1 numbering, 2 case (default: as last time)
        paths = list;
        if (mode !== undefined)
            modeBar.currentIndex = mode;
        open();
        Qt.callLater(() => (modeBar.currentIndex === 0 ? find : pattern).forceActiveFocus());
    }
    function run() {
        if (preview.runnable && FileActions.renameMany(paths, rule))
            close();
    }

    title: qsTr("重命名 %1 项").arg(paths.length)
    iconName: "text-cursor-input"
    dialogWidth: 560

    SegmentedControl {
        id: modeBar
        Layout.fillWidth: true
        model: [{ text: qsTr("查找替换"), icon: "replace" }, { text: qsTr("编号"), icon: "list-ordered" },
                { text: qsTr("大小写"), icon: "case-sensitive" }]
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Theme.space3
        rowSpacing: Theme.space2
        visible: modeBar.currentIndex === 0
        Text { text: qsTr("查找"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        TextField { id: find; Layout.fillWidth: true; placeholderText: regex.checked ? qsTr("正则, 如 ^IMG_(\\d+)") : qsTr("要替换的文字")
                    error: (dlg.preview.error || "") !== ""; onAccepted: dlg.run() }
        Text { text: qsTr("替换为"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        TextField { id: repl; Layout.fillWidth: true; placeholderText: regex.checked ? qsTr("可用 \\1 \\2 引用分组") : ""; onAccepted: dlg.run() }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 4
        columnSpacing: Theme.space3
        rowSpacing: Theme.space2
        visible: modeBar.currentIndex === 1
        Text { text: qsTr("格式"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        TextField { id: pattern; Layout.fillWidth: true; Layout.columnSpan: 3; text: "{name} ##"; onAccepted: dlg.run() }
        Text { text: qsTr("起始"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        TextField { id: start; Layout.fillWidth: true; text: "1"; inputMethodHints: Qt.ImhDigitsOnly; validator: IntValidator {} }
        Text { text: qsTr("步长"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        TextField { id: step; Layout.fillWidth: true; text: "1"; inputMethodHints: Qt.ImhDigitsOnly; validator: IntValidator {} }
        Text {
            Layout.columnSpan: 4
            text: qsTr("# 是编号 (几个 # 补几位零), {name} 是原名, 扩展名保留")
            color: Theme.textFaint
            font.pixelSize: Theme.fontCaption
        }
    }
    SegmentedControl {
        id: caseBar
        visible: modeBar.currentIndex === 2
        model: [{ text: qsTr("全小写") }, { text: qsTr("全大写") }, { text: qsTr("首字母大写") }]
    }
    Flow {
        Layout.fillWidth: true
        spacing: Theme.space4
        visible: modeBar.currentIndex !== 1
        Row {
            spacing: Theme.space2
            visible: modeBar.currentIndex === 0
            ToggleSwitch { id: regex }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("正则"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        }
        Row {
            spacing: Theme.space2
            visible: modeBar.currentIndex === 0
            ToggleSwitch { id: matchCase }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("区分大小写"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        }
        Row {
            spacing: Theme.space2
            ToggleSwitch { id: ext }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("包括扩展名"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(260, Math.max(1, list.count) * 28 + 2)
        radius: Theme.radiusMd
        color: Theme.muted
        border.color: Theme.border
        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            model: dlg.preview.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Item {
                id: row
                required property var modelData
                readonly property bool bad: modelData.status in dlg.problems
                width: ListView.view.width
                height: 28
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.space3
                    anchors.rightMargin: Theme.space3
                    spacing: Theme.space2
                    Text {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: row.modelData.oldName
                        color: Theme.mutedForeground
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideMiddle
                    }
                    Icon { name: "arrow-right"; size: 13; color: Theme.textFaint }
                    Text {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: row.modelData.newName
                        color: row.bad ? Theme.destructive : row.modelData.status === "ok" ? Theme.foreground : Theme.textFaint
                        font.pixelSize: Theme.fontSmall
                        font.weight: row.modelData.status === "ok" ? Font.Medium : Font.Normal
                        elide: Text.ElideMiddle
                    }
                    Badge { visible: row.bad; text: dlg.problems[row.modelData.status] || ""; tone: "danger" }
                }
            }
        }
    }
    Text {
        Layout.fillWidth: true
        text: (dlg.preview.error || "") !== "" ? qsTr("正则有误: %1").arg(dlg.preview.error)
            : qsTr("将改名 %1 项").arg(dlg.preview.changed) + (dlg.preview.changed < dlg.paths.length ? qsTr(", %1 项不变").arg(dlg.paths.length - dlg.preview.changed) : "")
        color: (dlg.preview.error || "") !== "" ? Theme.destructive : Theme.mutedForeground
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.Wrap
    }

    buttons: [
        Button { text: qsTr("取消"); kind: "ghost"; onClicked: dlg.close() },
        Button { text: qsTr("重命名"); kind: "primary"; enabled: !!dlg.preview.runnable; onClicked: dlg.run() }
    ]
}
