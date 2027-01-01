// Keycap: a key as Arke draws it (crates/ui/src/components/keycap.rs): the key's name in a small box, r4, line edge.
//   Keycap { text: "Ctrl+Shift+P" }
import QtQuick
import HxErabu

Rectangle {
    id: cap
    property string text
    property int fontSize: Look.fs12
    implicitWidth: label.implicitWidth + Look.s6 * 2
    implicitHeight: Math.max(Look.hCtlXs - Look.s4, label.implicitHeight + Look.s2 * 2)
    radius: Look.r4
    color: Look.wash
    border.width: 1
    border.color: Look.line
    Text {
        id: label
        anchors.centerIn: parent
        text: cap.text
        color: Look.textMuted
        font: Look.font(cap.fontSize)
    }
}
