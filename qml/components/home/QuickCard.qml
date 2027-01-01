// QuickCard: a favorite on Home as a large card (home.rs quick_w 132 x quick_h 88, card_icon 32): the folder's icon over
// its name; the picked one wears the list's selection (card_bg, home.rs:346-353). Click opens (double click unless
// "single click to open", home.rs:330-334); the menu is the window's.
//   QuickCard { label: "下载"; iconName: "download"; onOpen: Picker.navigate(path) }
import QtQuick
import HxUi
import HxErabu

Rectangle {
    id: root
    property string label: ""
    property string iconName: "folder"
    property string path: ""
    property bool picked: false
    readonly property bool singleClick: !!Prefs.single_click
    signal open()
    signal menu(real x, real y)

    implicitWidth: Look.widthForText(132)
    implicitHeight: Look.heightForText(88, 1, 14)
    radius: Look.r8
    color: picked ? Look.listSelection : hover.hovered ? Look.wash : Look.card
    border.width: 1
    border.color: Look.line

    Column {
        anchors.centerIn: parent
        width: parent.width - Look.s16
        spacing: Look.s8
        Icon { anchors.horizontalCenter: parent.horizontalCenter; name: root.iconName; size: Look.iconEmpty; color: Look.signal }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.label
            elide: Text.ElideRight
            color: Look.text
            font: Look.font(Look.fs13)
        }
    }
    HoverHandler { id: hover; cursorShape: root.singleClick ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { acceptedButtons: Qt.LeftButton; onTapped: (p, b) => { if (root.singleClick || tapCount === 2) root.open(); } }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: p => root.menu(p.position.x, p.position.y) }
    Accessible.role: Accessible.Button
    Accessible.name: label
}
