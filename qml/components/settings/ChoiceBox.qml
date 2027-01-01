// ChoiceBox: Arke's dropdown (crates/ui/src/components/dropdown.rs) for a setting with a few values: a button with the
// current choice and a chevron; the list opens under it. choices: [{value, label}] with the values as settings.json
// holds them, written as text; value: the current one as text.
//   ChoiceBox { choices: [{ value: "compact", label: "紧凑" }, ...]; value: Prefs.density; onPicked: v => Prefs.density = v }
import QtQuick
import HxUi
import HxErabu

Button {
    id: box
    property var choices: []
    property string value: ""
    signal picked(string value)
    readonly property var current: choices.find(c => String(c.value) === value)
    kind: "secondary"
    size: "sm"
    text: (current ? current.label : value) + "  ▾"
    implicitWidth: Math.max(Look.px(160), implicitContentWidth + Look.s24)
    onClicked: menu.popup(box, 0, box.height + Look.s4)
    Menu {
        id: menu
        model: box.choices.map(c => ({ id: String(c.value), text: c.label, checkable: true, checked: String(c.value) === box.value }))
        onTriggered: id => box.picked(id)
    }
}
