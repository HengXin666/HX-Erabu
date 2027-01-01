// The collapsed sidebar (Arke crates/app/src/workspace/rail.rs): a narrow column of icons, toggled with Ctrl+B. Home,
// the favorite tiles and the favorites' list, the drives and the network places stay one click away, with their names
// on hover and their menus on a right click; the Recycle Bin stays at its foot. Drawn from the same model rows the full
// sidebar draws (depth 0 only), so a place can't be in one and missing from the other (Arke #2270)
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: rail
    property var sidebar: null
    property SidebarLook look: SidebarLook {}
    property string current: ""
    signal opened(string key)
    signal menuRequested(string key, var item, real x, real y)
    signal recycleClicked()
    signal recycleMenu(var item, real x, real y)
    signal expandRequested()
    readonly property bool hovered: hover.hovered

    HoverHandler { id: hover }
    // the column's own menu: open on hover or not (Arke rail.rs:817 `peek_menu`)
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: (ev, b) => rail.menuRequested("rail", rail, ev.position.x, ev.position.y) }

    implicitWidth: 48

    Flickable {
        anchors.fill: parent
        anchors.bottomMargin: rail.look.footHeight
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            width: parent.width
            topPadding: rail.look.padding
            spacing: 2
            IconButton {
                anchors.horizontalCenter: parent.horizontalCenter
                iconName: "panel-left"
                size: 32
                tip: qsTr("展开侧边栏")
                onClicked: rail.expandRequested()
            }
            Repeater {
                model: rail.sidebar ? rail.sidebar.tiles : []
                delegate: IconButton {
                    required property var modelData
                    anchors.horizontalCenter: parent.horizontalCenter
                    iconName: modelData.icon
                    size: 32
                    tip: modelData.label
                    active: rail.current === modelData.path
                    onClicked: rail.opened(modelData.key)
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: (ev, b) => rail.menuRequested(parent.modelData.key, parent, ev.position.x, ev.position.y) }
                }
            }
            Repeater {
                model: rail.sidebar
                delegate: IconButton {
                    required property var model
                    readonly property bool shown: model.depth === 0 && (model.kind === "home" || model.kind === "place" || model.kind === "recycle")
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: shown
                    height: shown ? 32 : 0
                    iconName: model.icon
                    size: 32
                    tip: model.label
                    active: model.marked
                    opacity: model.mounted ? 1 : 0.55
                    onClicked: rail.opened(model.key)
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: (ev, b) => rail.menuRequested(parent.model.key, parent, ev.position.x, ev.position.y) }
                }
            }
        }
    }
    IconButton {
        objectName: "rail-recycle"
        visible: !!rail.sidebar && rail.sidebar.recycleInFoot
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        iconName: "trash-2"
        size: 28
        tip: qsTr("回收站")
        onClicked: rail.recycleClicked()
        TapHandler { acceptedButtons: Qt.RightButton; onTapped: (ev, b) => rail.recycleMenu(parent, ev.position.x, ev.position.y) }
    }
}
