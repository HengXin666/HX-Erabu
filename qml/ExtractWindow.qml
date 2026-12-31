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

        ArchivePrompt {
            Layout.fillWidth: true
            prompt: win.prompt
            onPasswordGiven: pw => ArchiveTasks.answerPassword(pw)
            onConflictAnswered: (choice, forAll) => ArchiveTasks.answerConflict(choice, forAll)
        }

        Item { Layout.fillHeight: true }
    }
}
