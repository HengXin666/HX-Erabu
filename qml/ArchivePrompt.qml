// The question an archive job waits on, as a card: a password (every remembered one failed), what to do with a
// file that already exists, or whether to go past a safety limit (a likely zip bomb, or more than the total size
// limit). Used under the extract window's task list and in the browse window's dialog.
//   ArchivePrompt { prompt: ArchiveTasks.prompt; onPasswordGiven: pw => ...; onConflictAnswered: (c, all) => ...;
//                   onLimitAnswered: goOn => ... }
// prompt: { kind: "password" | "conflict" | "limit" | "list" | "fetch", archive, attempt, headersEncrypted, tried,
// name, why, ... }; an empty password means give up.
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

ColumnLayout {
    id: root
    property var prompt: ({})
    readonly property bool asksPassword: prompt.kind === "password" || prompt.kind === "list" || prompt.kind === "fetch"
    // the last password did not open it (Arke PasswordAsk::wrong); typing clears it
    property bool wrong: prompt.attempt > 0
    signal passwordGiven(string password)
    signal conflictAnswered(string choice, bool forAll)
    signal limitAnswered(bool goOn)
    function focusField() { pw.forceActiveFocus(); }
    visible: asksPassword || prompt.kind === "conflict" || prompt.kind === "limit"
    spacing: Theme.space3

    Card {
        objectName: "passwordCard"
        Layout.fillWidth: true
        visible: root.asksPassword
        spacing: Theme.space2

        // Arke archive_password.rs: "“name”受密码保护。", the field, and "密码不正确，请重试。" after a wrong one;
        // that names are encrypted too is HX-Erabu's
        Text {
            objectName: "passwordIntro"
            Layout.fillWidth: true
            text: root.prompt.headersEncrypted ? qsTr("“%1”受密码保护，连文件列表都加了密。").arg(root.prompt.archive)
                                               : qsTr("“%1”受密码保护。").arg(root.prompt.archive)
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }
        Text {
            text: qsTr("密码")
            color: Theme.foreground
            font.pixelSize: Theme.fontSmall
        }
        Text {
            Layout.fillWidth: true
            visible: !!root.prompt.tried
            text: qsTr("记住的密码都试过了 (%1), 没有一个能解开").arg(root.prompt.tried)
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
        TextField {
            id: pw
            objectName: "passwordField"
            Layout.fillWidth: true
            iconName: "key"
            echoMode: TextInput.Password
            placeholderText: qsTr("解压密码")
            error: root.wrong
            onAccepted: unlock.clicked()
            onTextChanged: if (text.length > 0) root.wrong = false // typing clears "wrong password" (archive_password.rs on_input)
            Connections {
                target: root
                function onPromptChanged() {
                    root.wrong = root.prompt.attempt > 0;
                    if (root.asksPassword) {
                        pw.text = "";
                        pw.forceActiveFocus();
                    }
                }
            }
        }
        StatusLine {
            objectName: "passwordWrong"
            Layout.fillWidth: true
            visible: root.wrong
            iconName: "circle-alert"
            tone: "danger"
            text: qsTr("密码不正确，请重试。")
        }
        Text {
            Layout.fillWidth: true
            text: Vault.enabled ? qsTr("解开后记进密码库, 同类的包下次自动解锁") : qsTr("“解压密码嗅探加记忆”已关: 这个密码不会被记住")
            color: Theme.textFaint
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            Item { Layout.fillWidth: true }
            Button { text: qsTr("取消"); kind: "ghost"; onClicked: root.passwordGiven("") }
            Button {
                id: unlock
                objectName: "unlockButton"
                // 解压 for an extraction; 打开 for what is in the archive (ArchivePasswordDialog::for_opening)
                text: root.prompt.kind === "password" ? qsTr("解压") : qsTr("打开")
                kind: "primary"
                iconName: "lock-open"
                // without one the keyboard goes to the field (archive_password.rs submit)
                onClicked: pw.text.length > 0 ? root.passwordGiven(pw.text) : pw.forceActiveFocus()
            }
        }
    }

    Card {
        objectName: "conflictCard"
        Layout.fillWidth: true
        visible: root.prompt.kind === "conflict"
        spacing: Theme.space2

        StatusLine {
            Layout.fillWidth: true
            iconName: "copy"
            tone: "warning"
            text: qsTr("“%1” 已经存在").arg(root.prompt.name || "")
        }
        Text {
            Layout.fillWidth: true
            visible: !!root.prompt.existingSize
            text: qsTr("现有的 %1 · %2").arg(root.prompt.existingSize || "").arg(root.prompt.existingModified || "")
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideMiddle
        }
        Text {
            Layout.fillWidth: true
            visible: !!root.prompt.incomingSize
            text: (root.prompt.inZip ? qsTr("放入的 %1 · %2") : qsTr("包里的 %1 · %2")).arg(root.prompt.incomingSize || "").arg(root.prompt.incomingModified || "")
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideMiddle
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            ToggleSwitch { id: forAll; objectName: "forAllSwitch" }
            Text {
                Layout.fillWidth: true
                text: qsTr("之后的冲突都这样处理")
                color: Theme.foreground
                font.pixelSize: Theme.fontBody
                MouseArea { anchors.fill: parent; onClicked: forAll.toggle() }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            Item { Layout.fillWidth: true }
            Button { text: qsTr("跳过"); kind: "ghost"; onClicked: root.conflictAnswered("skip", forAll.checked) }
            Button { text: qsTr("覆盖"); kind: "outline"; onClicked: root.conflictAnswered("overwrite", forAll.checked) }
            Button {
                objectName: "keepBothButton"
                text: qsTr("保留两者")
                kind: "primary"
                onClicked: root.conflictAnswered("keepBoth", forAll.checked)
            }
        }
    }

    Card {
        objectName: "limitCard"
        Layout.fillWidth: true
        visible: root.prompt.kind === "limit"
        spacing: Theme.space2

        StatusLine {
            Layout.fillWidth: true
            iconName: "triangle-alert"
            tone: "warning"
            text: qsTr("“%1” 超出了安全上限").arg(root.prompt.archive || "")
        }
        Text {
            objectName: "limitWhy"
            Layout.fillWidth: true
            text: root.prompt.why || ""
            color: Theme.foreground
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("只在信得过这个包、磁盘也放得下时继续")
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            Item { Layout.fillWidth: true }
            Button {
                objectName: "limitStopButton"
                text: qsTr("取消解压")
                kind: "primary"
                onClicked: root.limitAnswered(false)
            }
            Button {
                objectName: "limitGoOnButton"
                text: qsTr("继续解压")
                kind: "outline"
                onClicked: root.limitAnswered(true)
            }
        }
    }
}
