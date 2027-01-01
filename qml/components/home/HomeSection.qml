// HomeSection: one part of Home (home.rs HomePart: favorites, drives, network, recent): its heading, which folds the
// part on a click and then shows how many items it has (home.rs:13-14, #1251), over its content. The folding is
// HomeModel's (home_folded in settings.json).
//   HomeSection { part: "drives"; title: "驱动器"; count: n; Flow { ... } }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

ColumnLayout {
    id: root
    property string part: ""
    property string title: ""
    property int count: 0
    readonly property bool folded: Prefs.changedCount >= 0 && HomeModel.isFolded(part)
    default property alias content: body.data
    readonly property Item heading: head // the keyboard's stop for the part (HomePage)
    spacing: Look.s8

    AbstractHeading {
        id: head
        Layout.fillWidth: true
    }
    component AbstractHeading: Item {
        implicitHeight: Look.hCtlSm
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: Look.s6
            Icon { anchors.verticalCenter: parent.verticalCenter; name: root.folded ? "chevron-right" : "chevron-down"; size: Look.iconSm; color: Look.textMuted }
            Text { anchors.verticalCenter: parent.verticalCenter; text: root.title; color: Look.text; font: Look.font(Look.fs15, true) }
            Text { // a folded part says how many it holds
                anchors.verticalCenter: parent.verticalCenter
                visible: root.folded
                text: "(" + root.count + ")"
                color: Look.textSubtle
                font: Look.font(Look.fs13)
            }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: HomeModel.fold(root.part, !root.folded)
        }
        Accessible.role: Accessible.Button
        Accessible.name: root.title
    }
    Item {
        id: body
        visible: !root.folded
        Layout.fillWidth: true
        implicitHeight: childrenRect.height
    }
}
