// RecentRow: one recent file on Home (home.rs:396-438, recent_row_h 48): its icon, the name over its short folder
// (short_folder: the closest place's name plus the last two folders), how long ago on the right (ago, home.rs:615-646).
//   RecentRow { name: "a.txt"; folder: "下载 › x"; ago: "3 小时前"; icon: "image://erabu-icon/text-plain" }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: root
    property string name: ""
    property string folder: ""
    property string ago: ""
    property string icon: ""
    property string path: ""
    property bool picked: false
    readonly property bool singleClick: !!Prefs.single_click
    signal open()
    signal menu(real x, real y)

    implicitHeight: Look.heightForText(48, 2, 13)
    radius: Look.rRow
    color: picked ? Look.listSelection : hover.hovered ? Look.wash : "transparent"

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Look.s12
        anchors.rightMargin: Look.s12
        spacing: Look.s12
        Image { source: root.icon; sourceSize.width: Look.iconLg; sourceSize.height: Look.iconLg; Layout.preferredWidth: Look.iconLg; Layout.preferredHeight: Look.iconLg }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Text { Layout.fillWidth: true; text: root.name; elide: Text.ElideMiddle; color: Look.text; font: Look.font(Look.fs13) }
            Text { Layout.fillWidth: true; text: root.folder; elide: Text.ElideLeft; color: Look.textSubtle; font: Look.font(Look.fs12) }
        }
        Text { text: root.ago; color: Look.textSubtle; font: Look.font(Look.fs12) }
    }
    HoverHandler { id: hover; cursorShape: root.singleClick ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { acceptedButtons: Qt.LeftButton; onTapped: (p, b) => { if (root.singleClick || tapCount === 2) root.open(); } }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: p => root.menu(p.position.x, p.position.y) }
    Accessible.role: Accessible.Button
    Accessible.name: name
}
