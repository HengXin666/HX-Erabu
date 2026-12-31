// Bottom row: the name field (save, given as a child), type filter, choices, cancel and the accept button;
// browsing it is a status line (item count or selection) with no buttons
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: bar
    default property alias content: slot.data
    property Item nameField
    property int selectionCount: 0
    signal accepted()

    implicitHeight: 56
    color: Theme.background

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space4
        anchors.rightMargin: Theme.space4
        spacing: Theme.space2

        Text {
            visible: Picker.mode === "save"
            text: qsTr("名称")
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
        }
        RowLayout {
            id: slot
            Layout.fillWidth: Picker.mode === "save"
            spacing: Theme.space2
        }
        Text {
            visible: Picker.mode !== "save"
            Layout.fillWidth: true
            text: Picker.browsing ? (bar.selectionCount > 1 ? qsTr("已选 %1 项").arg(bar.selectionCount)
                                                            : qsTr("%1 项").arg(Picker.files.count))
                : Picker.mode === "saveFiles" ? qsTr("保存到当前文件夹")
                : Picker.directory ? qsTr("选一个文件夹, 不选则用当前文件夹")
                : bar.selectionCount > 1 ? qsTr("已选 %1 项").arg(bar.selectionCount) : ""
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
        }

        RowLayout {
            // inside an archive: a quiet line on its password state ("已用记住的密码解锁") and what it really is
            visible: Picker.browsing && Picker.archive.active && (Picker.archive.status !== "" || Picker.archive.description !== "")
            spacing: Theme.space1
            Icon {
                visible: Picker.archive.encrypted
                name: Picker.archive.locked ? "lock" : "lock-open"
                size: 13
                color: Picker.archive.locked ? Theme.warning : Theme.success
            }
            Text {
                objectName: "archiveStatus"
                text: [Picker.archive.status, Picker.archive.description].filter(x => x).join(" · ")
                color: Theme.mutedForeground
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
                Layout.maximumWidth: 520
            }
        }

        Repeater {
            model: Picker.choices
            delegate: RowLayout {
                id: choice
                required property var modelData
                spacing: Theme.space1
                ToggleSwitch {
                    visible: choice.modelData.checkbox
                    checked: choice.modelData.selected === "true"
                    onToggled: Picker.setChoice(choice.modelData.id, checked ? "true" : "false")
                }
                Text {
                    text: choice.modelData.label
                    color: Theme.mutedForeground
                    font.pixelSize: Theme.fontSmall
                }
                Button {
                    visible: !choice.modelData.checkbox
                    size: "sm"
                    kind: "outline"
                    iconName: "chevron-down"
                    text: (choice.modelData.options.find(o => o.id === choice.modelData.selected) || { label: "" }).label
                    onClicked: optMenu.open()
                    Menu {
                        id: optMenu
                        Repeater {
                            model: choice.modelData.options
                            delegate: MenuItem {
                                required property var modelData
                                text: modelData.label
                                checkable: true
                                checked: modelData.id === choice.modelData.selected
                                onTriggered: Picker.setChoice(choice.modelData.id, modelData.id)
                            }
                        }
                    }
                }
            }
        }

        Button {
            visible: Picker.filters.length > 0
            size: "sm"
            kind: "outline"
            iconName: "funnel"
            text: Picker.currentFilter >= 0 ? Picker.filters[Picker.currentFilter] : qsTr("全部文件")
            Layout.maximumWidth: 260
            onClicked: filterMenu.open()
            Menu {
                id: filterMenu
                Repeater {
                    model: Picker.filters
                    delegate: MenuItem {
                        required property var modelData
                        required property int index
                        text: modelData
                        checkable: true
                        checked: index === Picker.currentFilter
                        onTriggered: Picker.currentFilter = index
                    }
                }
            }
        }
        Button { visible: !Picker.browsing; size: "sm"; text: qsTr("取消"); onClicked: Picker.reject() }
        Button {
            visible: !Picker.browsing
            size: "sm"
            kind: "primary"
            text: Picker.acceptLabel
            enabled: Picker.mode === "save" ? Picker.currentName.trim() !== ""
                   : (Picker.directory || Picker.mode === "saveFiles") ? true : bar.selectionCount > 0
            onClicked: bar.accepted()
        }
    }
}
