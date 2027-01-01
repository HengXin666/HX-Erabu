// A side's own path bar while the window shows two sides, as Arke gives each side its own context bar (path bar and
// Up; explorer/view/context_bar.rs, workspace/panes.rs:418-452, features.md:88-89): under that side's tab strip, the
// folder that side shows, its segments clickable, Up beside it. With one side the toolbar's path bar is the one.
// UI only: `folder` / `homePath` in, `navigateRequested(path)` / `upRequested()` out (WindowFrame makes the side the
// side in use first).
import QtQuick
import QtQuick.Layouts
import HxUi

Rectangle {
    id: bar

    property int side: 0
    property string folder: ""
    property string homePath: ""
    property bool inUse: true
    property var completer: null

    // --- how it looks ---
    property int barHeight: 34
    property color fill: "transparent"
    property color line: Theme.border

    signal navigateRequested(string path)
    signal upRequested()

    readonly property bool inRecent: folder.startsWith("recent:")
    readonly property bool underHome: homePath !== "" && (folder === homePath || folder.startsWith(homePath + "/"))
    readonly property var segments: {
        if (folder === "" || inRecent)
            return inRecent ? ["recent:///"] : [];
        const base = underHome ? homePath : "/";
        const out = [base];
        let acc = base === "/" ? "" : base;
        for (const part of folder.slice(acc.length).split("/").filter(x => x)) {
            acc += "/" + part;
            out.push(acc);
        }
        return out;
    }

    implicitHeight: barHeight
    color: fill
    opacity: inUse ? 1 : 0.85

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space2
        anchors.rightMargin: Theme.space2
        spacing: Theme.space1
        IconButton {
            size: 24; iconSize: 14
            iconName: "arrow-up"
            tip: qsTr("上一级 (Alt+↑)")
            enabled: !bar.inRecent && bar.folder !== "/" && bar.folder !== ""
            onClicked: bar.upRequested()
        }
        PathBar {
            Layout.fillWidth: true
            segments: bar.segments
            rootLabel: bar.inRecent ? qsTr("最近") : bar.underHome ? qsTr("主目录") : ""
            rootIcon: bar.inRecent ? "clock" : bar.underHome ? "house" : "hard-drive"
            completer: bar.completer
            onActivated: p => bar.navigateRequested(p)
        }
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.line }
}
