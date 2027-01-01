// ThemeTiles: Settings › Appearance › Theme as Arke draws it (workspace/settings_panel/appearance.rs theme, the
// screenshot .github/assets/themes.webp): Light, Dark and System as little windows in their own colours (mode_preview),
// the chosen one ringed in the accent.
import QtQuick
import QtQuick.Layouts
import HxErabu

RowLayout {
    id: root
    property string value: Prefs.theme
    property string darkStyle: Prefs.dark_shade
    signal picked(string mode)
    spacing: Look.s8
    readonly property int tileW: Look.px(88)
    readonly property int tileH: Look.px(56)

    component Mini: Item {
        id: mini
        property var c // LookMath.modePreview()
        Rectangle { anchors.fill: parent; color: mini.c.frame; radius: Look.r4 }
        Column { // the sidebar's lines
            x: Look.px(6); y: Look.px(8); spacing: Look.px(4)
            Repeater { model: 3; Rectangle { width: Look.px(12); height: Look.px(2); radius: 1; color: mini.c.inkFaint } }
        }
        Rectangle { // the paper with a selected row and an accent button
            x: parent.width * 0.32; y: Look.px(6); width: parent.width * 0.64; height: parent.height - Look.px(6)
            radius: Look.r4; color: mini.c.paper
            Rectangle { x: Look.px(6); y: Look.px(6); width: parent.width * 0.6; height: Look.px(3); radius: 1; color: mini.c.ink }
            Rectangle { x: Look.px(6); y: Look.px(13); width: parent.width * 0.45; height: Look.px(2); radius: 1; color: mini.c.inkFaint }
            Rectangle { anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: Look.px(5)
                        width: Look.px(14); height: Look.px(7); radius: Look.px(4); color: mini.c.accent }
        }
    }

    Repeater {
        model: [{ mode: "light", label: qsTr("浅色") }, { mode: "dark", label: qsTr("深色") }, { mode: "system", label: qsTr("跟随系统") }]
        delegate: Rectangle {
            id: tile
            required property var modelData
            readonly property bool on: root.value === modelData.mode
            objectName: "themeTile-" + modelData.mode
            implicitWidth: root.tileW + Look.s8
            implicitHeight: root.tileH + Look.s8 + label.implicitHeight + Look.s6
            radius: Look.r8
            color: hover.hovered && !on ? Look.wash : "transparent"
            border.width: on ? 2 : 1
            border.color: on ? Look.signal : Look.line
            HoverHandler { id: hover }
            TapHandler { onTapped: root.picked(tile.modelData.mode) }
            Item {
                id: shot
                x: Look.s4; y: Look.s4; width: root.tileW; height: root.tileH
                clip: true
                readonly property var light: LookMath.modePreview("light", root.darkStyle, Prefs.accent, Prefs.tint)
                readonly property var dark: LookMath.modePreview(root.darkStyle, root.darkStyle, Prefs.accent, Prefs.tint)
                Mini { anchors.fill: parent; visible: tile.modelData.mode !== "dark"; c: shot.light }
                Mini { anchors.fill: parent; visible: tile.modelData.mode === "dark"; c: shot.dark }
                Item { // System: the dark window on the right half
                    visible: tile.modelData.mode === "system"
                    x: root.tileW / 2; width: root.tileW / 2; height: root.tileH
                    clip: true
                    Mini { x: -root.tileW / 2; width: root.tileW; height: root.tileH; c: shot.dark }
                }
            }
            Text {
                id: label
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Look.s4
                text: tile.modelData.label
                color: Look.text
                font: Look.font(Look.fs13, tile.on)
            }
        }
    }
}
