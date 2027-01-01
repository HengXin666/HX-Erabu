// WelcomeDialog: the welcome page's "Where are you coming from?" (onboarding.rs:4-14, workspace/welcome/page.rs): one
// tile per file manager; picking one sets its settings (Prefs.applyPreset, the same fields the Settings controls set),
// and lists what it changed. Opened from Settings › About › "Welcome page" (registry action:welcome).
//   WelcomeDialog { id: welcome }   welcome.open()
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Dialog {
    id: dlg
    title: qsTr("你之前用的是哪个文件管理器？") // onboarding.from_title
    text: qsTr("选一个，HX-Erabu 会把相应设置调成它的默认习惯。以后都能在设置里改。")
    dialogWidth: Look.dialogWWide
    property string picked: ""
    property var changed: []

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Look.s8
        rowSpacing: Look.s8
        Repeater {
            model: Prefs.presets()
            delegate: Button {
                required property var modelData
                Layout.fillWidth: true
                text: modelData.label
                kind: dlg.picked === modelData.id ? "primary" : "secondary"
                onClicked: {
                    dlg.picked = modelData.id;
                    dlg.changed = Prefs.applyPreset(modelData.id);
                }
            }
        }
    }
    Text {
        Layout.fillWidth: true
        visible: dlg.picked !== ""
        wrapMode: Text.Wrap
        color: Look.textSubtle
        font: Look.font(Look.fs12)
        text: dlg.changed.length === 0 ? qsTr("设置已经是这样了。") : qsTr("已更改 %1 项设置。").arg(dlg.changed.length)
    }
    buttons: [ Button { kind: "primary"; text: qsTr("完成"); onClicked: dlg.close() } ]
}
