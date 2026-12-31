// The small window `hx-erabu extract --gui` (Dolphin's 解压到这里 / 解压到 "包名/") shows: each archive as a TaskPanel
// row with pause / cancel, and under it the one question the engine waits on. The engine sniffs the password
// vault first, so the password card only appears when every remembered password failed. Closes itself shortly
// after everything finished cleanly; a failure stays on screen until closed. `notice` is a line above the tasks:
// 查找并解压藏着的压缩包 says it is looking, and 没有发现压缩包 (the window then closes by itself).
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

AppWindow {
    id: win
    property string forcedTheme: ""
    property string notice: ""
    property string noticeTone: "info"
    readonly property var prompt: ArchiveTasks.prompt
    readonly property bool asking: prompt.kind !== undefined

    width: 540
    // as tall as the rows and the question need (the title bar and the frame's shadow margin on top)
    height: Math.min(680, Math.max(240, body.implicitHeight + Theme.space2 + Theme.space4 + 48 + 2 * frameMargin))
    minimumWidth: 420
    minimumHeight: 240
    title: qsTr("解压") + " — HX-Erabu"
    titleText: qsTr("解压")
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
        id: body
        anchors.fill: parent
        anchors.margins: Theme.space4
        anchors.topMargin: Theme.space2
        spacing: Theme.space3

        StatusLine {
            objectName: "notice"
            Layout.fillWidth: true
            visible: win.notice !== ""
            iconName: win.noticeTone === "info" ? "search" : "package"
            tone: win.noticeTone
            text: win.notice
        }

        TaskPanel {
            Layout.fillWidth: true
            visible: ArchiveTasks.count > 0 || win.notice === ""
            model: ArchiveTasks
            summary: ArchiveTasks.summary
            overallProgress: ArchiveTasks.running > 0 ? ArchiveTasks.overallProgress : -1
            maxListHeight: win.asking ? 200 : 320
            onPauseRequested: i => ArchiveTasks.pause(i)
            onResumeRequested: i => ArchiveTasks.resume(i)
            onCancelRequested: i => ArchiveTasks.cancel(i)
        }

        ArchivePrompt {
            Layout.fillWidth: true
            prompt: win.prompt
            onPasswordGiven: pw => ArchiveTasks.answerPassword(pw)
            onConflictAnswered: (choice, forAll) => ArchiveTasks.answerConflict(choice, forAll)
            onLimitAnswered: goOn => ArchiveTasks.answerLimit(goOn)
        }

        Item { Layout.fillHeight: true }
    }
}
