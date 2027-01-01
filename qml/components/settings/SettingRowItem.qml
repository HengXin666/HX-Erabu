// SettingRowItem: one row of a Settings page as Arke draws it (workspace/settings_panel/rows.rs row / card / sub_row,
// rows.rs:241-330): the icon column (icon_col, 20 px), the title over an optional second line, the control on the right,
// at least card_min_h (64 px) tall; a setting off its default puts "↺" before its control (reset.rs). Which control is
// the row's kind (SettingsModel / settings/registry.rs Row::control):
//   toggle, choice, text, theme, accent, background, font, folder:<setting>, homePart:<part>, shortcuts, action:<what>
// The value is Prefs[setting]; actions are signalled out (actionRequested) for the page to carry out.
//   SettingRowItem { row: settingsModel.rowAt(i); onActionRequested: what => ... }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Item {
    id: root
    property var row: ({})            // SettingsModel.rowAt(): key kind title desc sub setting choices inEffect owner
    readonly property string kind: row.kind || ""
    readonly property string setting: row.setting || ""
    readonly property var value: setting !== "" ? Prefs[setting] : undefined
    readonly property bool changed: setting !== "" && Prefs.changedCount >= 0 && !Prefs.isDefault(setting)
    // the choices drawn under the title rather than beside it (rows.rs:290-317 card_below)
    readonly property bool below: kind === "theme" || kind === "accent" || kind === "background" || kind === "shortcuts"
    signal actionRequested(string what)

    implicitWidth: Look.widthForText(560)
    implicitHeight: Math.max(row.sub ? Look.px(40) : Look.px(64), content.implicitHeight + Look.s12 * 2)
    opacity: row.inEffect === false ? 0.55 : 1

    ColumnLayout {
        id: content
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: Look.s16 + (root.row.sub ? Look.px(20) + Look.s12 : 0)
        anchors.rightMargin: Look.s16
        anchors.verticalCenter: parent.verticalCenter
        spacing: Look.s8

        RowLayout {
            Layout.fillWidth: true
            spacing: Look.s12
            Item { // icon_col (rows.rs:33-36): the registry has no icon per row yet, so none rather than one gear on every row (#69)
                visible: !root.row.sub && !!root.row.icon
                Layout.preferredWidth: Look.px(20)
                Layout.preferredHeight: Look.px(20)
                Icon { anchors.centerIn: parent; name: root.row.icon || ""; size: Look.icon; color: Look.textMuted }
            }
            ColumnLayout { // row_text (rows.rs:362-388)
                Layout.fillWidth: true
                spacing: Look.s2
                Text {
                    Layout.fillWidth: true
                    text: root.row.title || ""
                    wrapMode: Text.Wrap
                    color: Look.text
                    font: Look.font(Look.fs14)
                }
                Text { // row_desc (rows.rs:415-438)
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: root.row.owner ? qsTr("由 %1 区域接入").arg(root.row.owner) + (root.row.desc ? " · " + root.row.desc : "")
                                         : (root.row.desc || "")
                    wrapMode: Text.Wrap
                    color: Look.textSubtle
                    font: Look.font(Look.fs12)
                }
            }
            IconButton { // reset.rs: ↺ before the control of a changed setting
                visible: root.changed
                iconName: "rotate-ccw"
                size: Look.hCtlSm
                tip: qsTr("恢复默认")
                onClicked: Prefs.reset(root.setting)
            }
            Loader { // row_control (rows.rs:319-324)
                active: !root.below
                sourceComponent: root.kind === "toggle" ? toggle
                               : root.kind === "choice" ? choice
                               : root.kind === "text" ? textBox
                               : root.kind === "font" ? textBox
                               : root.kind.startsWith("folder:") ? textBox
                               : root.kind.startsWith("homePart:") ? homePart
                               : root.kind.startsWith("action:") ? action
                               : null
            }
        }
        Loader { // card_below: the choices under the title (rows.rs:290-317)
            Layout.fillWidth: true
            Layout.leftMargin: Look.px(20) + Look.s12
            active: root.below
            sourceComponent: root.kind === "theme" ? themeTiles
                           : root.kind === "accent" ? accent
                           : root.kind === "background" ? background
                           : root.kind === "shortcuts" ? shortcuts : null
        }
    }

    Component {
        id: toggle
        // the switch follows the setting again after a click (a refused or reset value shows as it is)
        ToggleSwitch {
            objectName: "setting-" + (root.row.key || "")
            checked: !!root.value
            onToggled: { Prefs.set(root.setting, checked); checked = Qt.binding(() => !!root.value); }
        }
    }
    Component {
        id: choice
        ChoiceBox {
            objectName: "setting-" + (root.row.key || "")
            choices: (root.row.choices || [])
            value: String(root.value)
            onPicked: v => Prefs.set(root.setting, v)
        }
    }
    Component {
        id: textBox
        TextField {
            objectName: "setting-" + (root.row.key || "")
            size: "sm"
            implicitWidth: Look.px(240)
            text: root.value === undefined || root.value === null ? "" : String(root.value)
            placeholderText: root.kind === "font" ? qsTr("跟随系统") : root.kind.startsWith("folder:") ? qsTr("主目录 (~)") : ""
            onEditingFinished: Prefs.set(root.setting, text)
        }
    }
    Component {
        id: homePart
        ToggleSwitch {
            readonly property string part: root.kind.slice("homePart:".length)
            objectName: "setting-" + (root.row.key || "")
            checked: Prefs.changedCount >= 0 && !HomeModel.isHidden(part)
            onToggled: { HomeModel.setHidden(part, !checked); checked = Qt.binding(() => Prefs.changedCount >= 0 && !HomeModel.isHidden(part)); }
        }
    }
    Component {
        id: action
        Button {
            objectName: "setting-" + (root.row.key || "")
            size: "sm"
            kind: root.kind === "action:resetAll" ? "danger" : "secondary"
            text: root.row.button || root.row.title
            onClicked: root.actionRequested(root.kind.slice("action:".length))
        }
    }
    Component { id: themeTiles; ThemeTiles { onPicked: m => Prefs.set("theme", m) } }
    Component { id: accent; AccentSwatches {} }
    Component { id: background; BackgroundPicker {} }
    Component { id: shortcuts; ShortcutsList {} }
}
