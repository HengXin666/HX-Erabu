// 解压密码库: the "解压密码嗅探加记忆" switch and the passwords it keeps (masked until asked, the user's note, where
// each worked and how often), with delete, add, import and export. Opened from the toolbar's key button.
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi
import HxErabu

Dialog {
    id: dlg
    title: qsTr("解压密码库")
    iconName: "key"
    dialogWidth: 600
    onAboutToShow: { Vault.reload(); shown = -1; }
    property int shown: -1 // the row whose password is visible

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space3
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                text: qsTr("解压密码嗅探加记忆")
                color: Theme.foreground
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
            }
            Text {
                Layout.fillWidth: true
                text: Vault.enabled ? qsTr("打开加密包时在后台试你用过的密码, 输入过且解开的密码会记下 (存在%1)").arg(Vault.storeName === "file" ? qsTr("本机文件, 仅自己可读") : Vault.storeName)
                                    : qsTr("已关: 不试也不记, 每个加密包都要输入密码")
                color: Theme.mutedForeground
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }
        ToggleSwitch {
            objectName: "vaultSwitch"
            enabled: Vault.readOnly === ""
            checked: Vault.enabled
            onToggled: Vault.enabled = checked
        }
    }

    Text {
        objectName: "vaultReadOnly"
        Layout.fillWidth: true
        visible: Vault.readOnly !== ""
        text: Vault.readOnly === "newer" ? qsTr("密码库是更新版本的 HX-Erabu 写的: 这里只能查看和导出, 不会改动它")
                                         : qsTr("密钥环里的密码库读不懂: 原样保留, 这里不会改动它")
        color: Theme.destructive
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.Wrap
    }

    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, 260)
        clip: true
        model: Vault
        boundsBehavior: Flickable.StopAtBounds
        B.ScrollBar.vertical: ScrollBar {}
        delegate: Item {
            id: row
            required property int index
            required property string password
            required property string note
            required property string where
            required property int successes
            required property string lastUsed
            width: ListView.view.width
            height: 52
            RowLayout {
                anchors.fill: parent
                anchors.rightMargin: Theme.space1
                spacing: Theme.space3
                Icon { name: "key"; size: 16; color: Theme.mutedForeground }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    RowLayout {
                        spacing: Theme.space2
                        Text {
                            text: dlg.shown === row.index ? row.password : "•".repeat(Math.min(12, Math.max(6, row.password.length)))
                            color: Theme.foreground
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.fontBody
                        }
                        Text {
                            visible: row.note !== ""
                            text: row.note
                            color: Theme.mutedForeground
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: [row.where, row.successes > 0 ? qsTr("解开 %1 次").arg(row.successes) : qsTr("还没用上"),
                               row.lastUsed].filter(x => x).join(" · ")
                        color: Theme.textFaint
                        font.pixelSize: Theme.fontCaption
                        elide: Text.ElideRight
                    }
                }
                IconButton {
                    size: 28
                    iconName: dlg.shown === row.index ? "eye-off" : "eye"
                    tip: dlg.shown === row.index ? qsTr("隐藏") : qsTr("显示密码")
                    onClicked: dlg.shown = dlg.shown === row.index ? -1 : row.index
                }
                IconButton {
                    size: 28
                    iconName: "trash-2"
                    kind: "danger"
                    tip: qsTr("删除")
                    onClicked: { dlg.shown = -1; Vault.remove(row.index); }
                }
            }
        }
    }
    EmptyState {
        Layout.fillWidth: true
        visible: Vault.count === 0
        iconName: "key"
        title: qsTr("还没有记住的密码")
        text: qsTr("在这里加上分享站常用的解压密码, 或者解开一个加密包后它会自己记下")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space2
        TextField { id: newPw; Layout.fillWidth: true; size: "sm"; iconName: "key"; placeholderText: qsTr("密码"); onAccepted: addBtn.clicked() }
        TextField { id: newNote; Layout.fillWidth: true; size: "sm"; placeholderText: qsTr("备注 (哪个站, 谁的包)"); onAccepted: addBtn.clicked() }
        Button {
            id: addBtn
            size: "sm"
            iconName: "plus"
            text: qsTr("添加")
            enabled: newPw.text.length > 0 && Vault.readOnly === ""
            onClicked: { Vault.add(newPw.text, newNote.text); newPw.text = ""; newNote.text = ""; }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space2
        TextField {
            id: file
            Layout.fillWidth: true
            size: "sm"
            iconName: "file-text"
            text: Picker.homePath + "/hx-erabu-密码库.json"
            placeholderText: qsTr(".json 或 .txt (每行 密码<Tab>备注)")
        }
        Button {
            size: "sm"
            kind: "outline"
            iconName: "upload"
            text: qsTr("导入")
            onClicked: {
                const n = Vault.importFrom(file.text);
                result.text = n > 0 ? qsTr("导入了 %1 个密码").arg(n) : qsTr("没有导入新密码");
            }
        }
        Button {
            size: "sm"
            kind: "outline"
            iconName: "download"
            text: qsTr("导出")
            onClicked: result.text = Vault.exportTo(file.text) ? qsTr("已导出, 文件里是明文密码, 注意保管") : qsTr("导出失败")
        }
    }
    Text {
        id: result
        Layout.fillWidth: true
        visible: text !== ""
        color: Theme.mutedForeground
        font.pixelSize: Theme.fontSmall
    }

    buttons: [Button { text: qsTr("完成"); kind: "primary"; onClicked: dlg.close() }]
}
