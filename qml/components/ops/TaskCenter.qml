// The operation center (Arke crates/app/src/explorer/op_center.rs, op_view.rs): the file jobs newest first with
// progress, 暂停 / 继续, 取消, 撤销; under them 重做 / 重试 of the newest row that has one, 暂停队列 and 清除已完成.
// Bound to FileActions by the host: `actions` is anything with jobs, jobsSummary, queuePaused, hasFinished and the
// *Job(row) calls (FileActions, or a stub in the preview)
import QtQuick
import QtQuick.Layouts
import HxUi

Rectangle {
    id: center
    property var actions: null
    // look
    property int panelWidth: 360
    readonly property int count: panel.count

    visible: panel.count > 0
    width: panelWidth
    height: column.implicitHeight + Theme.space2 * 2
    radius: Theme.radiusLg
    color: Theme.popover
    border.color: Theme.border

    // the newest row offering 重做 / 重试, -1: none
    function firstWith(role) {
        const m = actions ? actions.jobs : null;
        if (!m) return -1;
        for (let i = 0; i < panel.count; ++i)
            if (m.data(m.index(i, 0), role)) return i;
        return -1;
    }
    property int redoRow: -1
    property int retryRow: -1
    function refresh() { redoRow = firstWith(Qt.UserRole + 7); retryRow = firstWith(Qt.UserRole + 8); }
    Connections {
        target: center.actions
        function onJobsChanged() { center.refresh(); }
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: Theme.space2
        spacing: Theme.space1
        TaskPanel {
            id: panel
            Layout.fillWidth: true
            model: center.actions ? center.actions.jobs : null
            summary: center.actions ? center.actions.jobsSummary : ""
            onCancelRequested: i => center.actions.cancelJob(i)
            onPauseRequested: i => center.actions.pauseJob(i, true)
            onResumeRequested: i => center.actions.pauseJob(i, false)
            onUndoRequested: i => center.actions.undoJob(i)
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space1
            Button { size: "sm"; kind: "ghost"; visible: center.redoRow >= 0; text: qsTr("重做"); iconName: "redo-2"; onClicked: center.actions.redoJob(center.redoRow) }
            Button { size: "sm"; kind: "ghost"; visible: center.retryRow >= 0; text: qsTr("重试"); iconName: "rotate-cw"; onClicked: center.actions.retryJob(center.retryRow) }
            Item { Layout.fillWidth: true }
            Button {
                size: "sm"; kind: "ghost"
                text: center.actions && center.actions.queuePaused ? qsTr("继续队列") : qsTr("暂停队列")
                tip: qsTr("尚未开始的任务会等待，进行中的任务会先完成")
                onClicked: center.actions.queuePaused = !center.actions.queuePaused
            }
            Button { size: "sm"; kind: "ghost"; visible: !!center.actions && center.actions.hasFinished; text: qsTr("清除已完成"); onClicked: center.actions.clearFinished() }
        }
    }
}
