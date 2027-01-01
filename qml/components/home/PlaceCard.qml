// PlaceCard: a drive or a network place on Home (home.rs place_w 260 x place_h 72): icon, name, and for a drive with a
// known size its usage bar (usage_bar, 6 px, home.rs:355-369) and free space under it.
//   PlaceCard { label: "系统"; iconName: "hard-drive"; used: 0.42; freeText: "120 GB 可用，共 512 GB" }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: root
    property string label: ""
    property string iconName: "hard-drive"
    property string path: ""
    property string freeText: ""
    property real used: -1          // 0..1 in use, -1 when not known
    property bool picked: false
    readonly property bool singleClick: !!Prefs.single_click
    signal open()
    signal menu(real x, real y)

    implicitWidth: Look.widthForText(260)
    implicitHeight: Look.heightForText(72, 2, 13)
    radius: Look.r8
    color: picked ? Look.listSelection : hover.hovered ? Look.wash : Look.card
    border.width: 1
    border.color: Look.line

    RowLayout {
        anchors.fill: parent
        anchors.margins: Look.s12
        spacing: Look.s12
        Icon { name: root.iconName; size: Look.iconEmpty; color: Look.textMuted }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: Look.s4
            Text { Layout.fillWidth: true; text: root.label; elide: Text.ElideRight; color: Look.text; font: Look.font(Look.fs13, true) }
            Rectangle { // usage_bar
                visible: root.used >= 0
                Layout.fillWidth: true
                implicitHeight: Look.px(6)
                radius: Look.rFull
                color: Look.washStrong
                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, root.used))
                    height: parent.height
                    radius: Look.rFull
                    color: root.used >= 0.9 ? Look.danger : Look.signal // usage_fill: nearly full shows as a warning
                }
            }
            Text { visible: text !== ""; Layout.fillWidth: true; text: root.freeText; elide: Text.ElideRight; color: Look.textSubtle; font: Look.font(Look.fs12) }
        }
    }
    HoverHandler { id: hover; cursorShape: root.singleClick ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { acceptedButtons: Qt.LeftButton; onTapped: (p, b) => { if (root.singleClick || tapCount === 2) root.open(); } }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: p => root.menu(p.position.x, p.position.y) }
    Accessible.role: Accessible.Button
    Accessible.name: label
}
