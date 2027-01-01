// AccentSwatches: the accent choices as Arke draws them (appearance.rs accent_body; theme.rs ACCENT_PRESETS, the
// screenshot themes.webp): Arke orange, nine presets and the user's own colour, each shown as it will look in this
// theme (accent_preview); the chosen one ringed. The last swatch opens the custom colour: a hue strip
// (components/hue_strip.rs, accent_from_hue) and #rrggbb.
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

ColumnLayout {
    id: root
    property string value: Prefs.accent
    signal picked(string value)
    spacing: Look.s8
    // ACCENT_PRESETS, theme.rs:1099-1109, zh-CN accent.* names
    readonly property var presets: [
        { value: "arke", label: qsTr("Arke 橙") }, { value: "#0078d4", label: qsTr("蓝色") },
        { value: "#5b5fc7", label: qsTr("靛蓝") }, { value: "#8e4ec6", label: qsTr("紫色") },
        { value: "#d6338a", label: qsTr("粉色") }, { value: "#d13438", label: qsTr("红色") },
        { value: "#c27c0e", label: qsTr("琥珀色") }, { value: "#2e8b3a", label: qsTr("绿色") },
        { value: "#0e8a8a", label: qsTr("青色") }, { value: "#69797e", label: qsTr("石墨色") }]
    readonly property bool custom: !presets.some(p => p.value === value)
    property bool customOpen: custom && value !== "arke"

    function labelOf(v) {
        const p = presets.find(p => p.value === v);
        return p ? p.label : v.toUpperCase();
    }

    Flow {
        Layout.fillWidth: true
        spacing: Look.s8
        Repeater {
            model: root.presets.concat([{ value: "custom", label: qsTr("自定义") }])
            delegate: Item {
                id: sw
                required property var modelData
                readonly property bool isCustom: modelData.value === "custom"
                readonly property bool on: isCustom ? root.custom : root.value === modelData.value
                objectName: "accent-" + modelData.value
                width: Look.px(32); height: Look.px(32)
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.width: sw.on ? 2 : 0
                    border.color: Look.text
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: Look.px(24); height: width; radius: width / 2
                    // the custom swatch: the colour chosen, or a wheel of hues until there is one
                    color: sw.isCustom ? (root.custom ? LookMath.accentPreview(root.value, Look.dark, Look.darkStyle) : "transparent")
                                       : LookMath.accentPreview(sw.modelData.value, Look.dark, Look.darkStyle)
                    gradient: sw.isCustom && !root.custom ? hues : null
                    Gradient {
                        id: hues
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#e0524f" }
                        GradientStop { position: 0.33; color: "#3f9c4a" }
                        GradientStop { position: 0.66; color: "#3f6fd8" }
                        GradientStop { position: 1; color: "#b04fc4" }
                    }
                }
                HoverHandler { id: h }
                Tooltip { shown: h.hovered; text: sw.modelData.label }
                TapHandler { onTapped: sw.isCustom ? (root.customOpen = !root.customOpen) : root.picked(sw.modelData.value) }
            }
        }
    }
    // the custom colour: hue strip and #rrggbb (hue_strip.rs, appearance.rs accent_body)
    RowLayout {
        visible: root.customOpen
        Layout.fillWidth: true
        spacing: Look.s8
        Rectangle {
            id: strip
            objectName: "hueStrip"
            Layout.fillWidth: true
            Layout.preferredHeight: Look.px(20)
            radius: Look.r4
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: LookMath.accentFromHue(0) }
                GradientStop { position: 0.17; color: LookMath.accentFromHue(60) }
                GradientStop { position: 0.33; color: LookMath.accentFromHue(120) }
                GradientStop { position: 0.5; color: LookMath.accentFromHue(180) }
                GradientStop { position: 0.67; color: LookMath.accentFromHue(240) }
                GradientStop { position: 0.83; color: LookMath.accentFromHue(300) }
                GradientStop { position: 1.0; color: LookMath.accentFromHue(360) }
            }
            TapHandler { onTapped: p => root.picked(LookMath.accentFromHue(360 * p.position.x / strip.width)) }
        }
        TextField {
            id: hex
            objectName: "accentHex"
            Layout.preferredWidth: Look.px(110)
            size: "sm"
            placeholderText: "#RRGGBB"
            text: root.custom ? root.value.toUpperCase() : ""
            error: text !== "" && LookMath.parseHex(text) === ""
            onAccepted: if (LookMath.parseHex(text) !== "") root.picked(LookMath.parseHex(text))
        }
    }
}
