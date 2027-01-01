// The window's title row as Arke lays it out with the tabs on top (crates/app/src/explorer/top_bar.rs:5-33, :430
// `render_title_row`; bar_layout.rs:104 `render_pane_nav`; docs/arke-parity/pathbar-toolbar.md, section T): Back,
// Forward and Refresh, the sidebar's button, then the search box at about 45 % of the row, centred on it. The window
// buttons stay AppWindow's, after it. A right click on Back or Forward lists the history, nearest first; their tip
// names the folder they go to. Everything comes in as properties and goes out as signals; the search box's state is
// `search` (a SearchController). Standalone: TitleRow { search: SearchController {} } (tst_toolbar loads it so)
// With the tabs placed in the title bar (Arke settings.rs:243-252 TabStripPlace::TitleBar, workspace/title_bar.rs:1-22,
// the HX-Erabu default): `tabs` (a Component, the window's TitleTabs) takes the search box's place from `tabsX` on, over
// the panes, and the search moves into each pane's path box (PaneRow.searchInPath). The navigation group stays at the
// row's start, where Arke's sidebar top row has it (settings.rs:234-241 NavPlace::SidebarTop).
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: row
    property var search: null
    property bool canBack: false
    property bool canForward: false
    property bool canRefresh: true
    property var backHistory: []    // [{path, name}], nearest first (Picker.history(true))
    property var forwardHistory: []
    property bool sidebarShown: true
    property Component tabs: null   // set: the tabs in the title bar, no search box here
    property real tabsX: 0          // where the tabs start: over the panes' left edge (past the navigation group)
    // ── looks (Arke top_bar.rs: SEARCH_SHARE 0.45, 280 to 600 px at rest) ──
    property real searchShare: 0.45
    property int searchMin: 280
    property int searchMax: 600
    property int buttonSize: 32

    readonly property alias searchBox: box

    signal backClicked()
    signal forwardClicked()
    signal refreshClicked()
    signal historyPicked(bool back, int steps)
    signal sidebarToggled()

    function tipFor(back) {
        // workspace/nav.rs:394 `nav_tip`: "后退到“src”（Alt+←）"
        const list = back ? backHistory : forwardHistory;
        const key = back ? "Alt+←" : "Alt+→";
        if (!(back ? canBack : canForward) || list.length === 0)
            return qsTr("%1（%2）").arg(back ? qsTr("后退") : qsTr("前进")).arg(key);
        return qsTr("%1（%2）").arg((back ? qsTr("后退到“%1”") : qsTr("前进到“%1”")).arg(list[0].name)).arg(key);
    }
    function showHistory(back, under) {
        const list = back ? backHistory : forwardHistory;
        if (list.length === 0) return;
        history.back = back;
        history.model = list.map((h, i) => ({ id: String(i + 1), text: h.name, icon: "folder", shortcut: h.path }));
        history.popup(under, 0, under.height);
    }

    implicitHeight: 48 // h_bar (Arke theme.rs)
    implicitWidth: 900

    RowLayout {
        id: lead
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        IconButton {
            id: back
            objectName: "backButton"
            size: row.buttonSize
            iconName: "arrow-left"
            enabled: row.canBack
            tip: row.tipFor(true)
            onClicked: row.backClicked()
            TapHandler { acceptedButtons: Qt.RightButton; onTapped: row.showHistory(true, back) }
        }
        IconButton {
            id: forward
            objectName: "forwardButton"
            size: row.buttonSize
            iconName: "arrow-right"
            enabled: row.canForward
            tip: row.tipFor(false)
            onClicked: row.forwardClicked()
            TapHandler { acceptedButtons: Qt.RightButton; onTapped: row.showHistory(false, forward) }
        }
        IconButton {
            objectName: "refreshButton"
            size: row.buttonSize
            iconName: "refresh-cw"
            enabled: row.canRefresh
            tip: qsTr("刷新（F5）")
            onClicked: row.refreshClicked()
        }
        // with the tabs in the title bar the sidebar's button ends the sidebar's stretch of the row, s_8 before the tabs
        // (Arke workspace/rail.rs:680-704: the buttons, the drag area, then the toggle)
        Item { Layout.preferredWidth: row.tabs ? Math.max(16, row.tabsX - 8 - 4 * row.buttonSize - 4 * lead.spacing) : 16; height: 1 }
        IconButton {
            objectName: "sidebarButton"
            size: row.buttonSize
            iconName: "panel-left"
            active: !row.sidebarShown
            tip: qsTr("折叠或展开侧边栏（Ctrl+B）")
            onClicked: row.sidebarToggled()
        }
    }

    Loader {
        id: tabsLoader
        objectName: "titleTabs"
        x: Math.max(lead.width + 8, row.tabsX)
        width: Math.max(0, row.width - x)
        height: row.height
        sourceComponent: row.tabs
    }

    SearchBox {
        id: box
        visible: !row.tabs
        search: row.search
        // at rest 45 % of the row between its limits; while typing it grows with its text into the row's empty space,
        // never over the buttons (layout.rs:526 `search_width`), easing over when it starts or stops (top_bar.rs:345)
        readonly property real room: row.width - lead.width - 24
        readonly property real rest: Math.min(Math.max(row.width * row.searchShare, row.searchMin), row.searchMax)
        width: Math.min(typing ? Math.max(contentWidth, rest) : rest, room)
        onTypingChanged: slide.restart()
        Timer { id: slide; interval: Theme.durBase + 20 }
        Behavior on width { enabled: slide.running; NumberAnimation { duration: Theme.durBase; easing.type: Easing.OutCubic } }
        // centred on the row, kept clear of the buttons before it (top_bar.rs:446-451)
        x: Math.max(lead.width + 12, (row.width - width) / 2)
        anchors.verticalCenter: parent.verticalCenter
    }

    Menu {
        id: history
        property bool back: true
        onTriggered: id => row.historyPicked(back, parseInt(id))
    }
}
