// The small window `hx-erabu extract --gui` (Dolphin's 解压到这里 / 解压到 "包名/") shows: each archive as a TaskPanel
// row with pause / cancel, and under it the one question the engine waits on. The engine sniffs the password
// vault first, so the password card only appears when every remembered password failed. Closes itself shortly
// after everything finished cleanly; a failure stays on screen until closed.
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

AppWindow {
    id: win
    property string forcedTheme: ""
    readonly property var prompt: ArchiveTasks.prompt
    readonly property bool asking: prompt.kind !== undefined

    width: 540
    height: 400
    minimumWidth: 420
    minimumHeight: 280
    title: titleText + " — HX-Erabu"
    titleText: ArchiveTasks.running > 0 ? ArchiveTasks.summary : (ArchiveTasks.failed > 0 ? qsTr("解压没有完成") : qsTr("解压完成"))
    shadow: true
    color: "transparent"
    Component.onCompleted: Theme.mode = forcedTheme !== "" ? forcedTheme : Theme.mode
    onForcedThemeChanged: if (forcedTheme !== "") Theme.mode = forcedTheme

    Timer {
        id: closeSoon
        interval: 1500
        onTriggered: if (ArchiveTasks.running === 0 && ArchiveTasks.failed === 0) win.close()
    }
    Connections {
        target: ArchiveTasks
        function onAllFinished() { if (ArchiveTasks.failed === 0 && !win.asking) closeSoon.start(); }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space4
        anchors.topMargin: Theme.space2
        spacing: Theme.space3

        TaskPanel {
            Layout.fillWidth: true
            model: ArchiveTasks
            summary: ArchiveTasks.summary
            overallProgress: ArchiveTasks.running > 0 ? ArchiveTasks.overallProgress : -1
            maxListHeight: win.asking ? 140 : 300
            onPauseRequested: i => ArchiveTasks.pause(i)
            onResumeRequested: i => ArchiveTasks.resume(i)
            onCancelRequested: i => ArchiveTasks.cancel(i)
        }

        Card {
            objectName: "passwordCard"
            Layout.fillWidth: true
            visible: win.prompt.kind === "password"
            spacing: Theme.space2

            StatusLine {
                Layout.fillWidth: true
                iconName: "lock"
                tone: win.prompt.attempt > 0 ? "danger" : "warning"
                text: win.prompt.attempt > 0 ? qsTr("密码不对, 再试一次")
                    : win.prompt.headersEncrypted ? qsTr("“%1” 连文件列表都加了密").arg(win.prompt.archive)
                    : qsTr("“%1” 需要密码").arg(win.prompt.archive)
            }
            Text {
                Layout.fillWidth: true
                visible: !!win.prompt.tried
                text: qsTr("记住的密码都试过了 (%1), 没有一个能解开").arg(win.prompt.tried)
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
                error: win.prompt.attempt > 0
                onAccepted: unlock.clicked()
                Connections {
                    target: win
                    function onPromptChanged() {
                        if (win.prompt.kind === "password") {
                            pw.text = "";
                            pw.forceActiveFocus();
                        }
                    }
                }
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
                Button { text: qsTr("不解这个"); kind: "ghost"; onClicked: ArchiveTasks.answerPassword("") }
                Button {
                    id: unlock
                    objectName: "unlockButton"
                    text: qsTr("解压")
                    kind: "primary"
                    iconName: "lock-open"
                    enabled: pw.text.length > 0
                    onClicked: ArchiveTasks.answerPassword(pw.text)
                }
            }
        }

        Card {
            objectName: "conflictCard"
            Layout.fillWidth: true
            visible: win.prompt.kind === "conflict"
            spacing: Theme.space2

            StatusLine {
                Layout.fillWidth: true
                iconName: "copy"
                tone: "warning"
                text: qsTr("“%1” 已经存在").arg(win.prompt.name || "")
            }
            Text {
                Layout.fillWidth: true
                visible: !!win.prompt.existingSize
                text: qsTr("现有的 %1 · %2").arg(win.prompt.existingSize || "").arg(win.prompt.existingModified || "")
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
                Button { text: qsTr("跳过"); kind: "ghost"; onClicked: ArchiveTasks.answerConflict("skip", forAll.checked) }
                Button { text: qsTr("覆盖"); kind: "outline"; onClicked: ArchiveTasks.answerConflict("overwrite", forAll.checked) }
                Button {
                    objectName: "keepBothButton"
                    text: qsTr("保留两者")
                    kind: "primary"
                    onClicked: ArchiveTasks.answerConflict("keepBoth", forAll.checked)
                }
            }
        }

        Item { Layout.fillHeight: true }
    }
}
