// BackgroundPicker: Settings › Appearance › Background image (appearance.rs background_body): the picture under the
// file list (background_image) by its path (settings.background_path), its opacity (background_opacity, 5-100 %) and a
// button to clear it. The file list shows it (Main.qml: the image under the view); an image's menu sets it too
// ("设为 HX-Erabu 背景", menus.yml menu.set_background). No file dialog here: HX-Erabu is the desktop's file dialog,
// and a portal dialog opened from itself would ask itself.
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as B
import HxUi
import HxErabu

ColumnLayout {
    id: root
    spacing: Look.s8
    readonly property string image: Prefs.background_image || ""
    RowLayout {
        Layout.fillWidth: true
        spacing: Look.s8
        Rectangle {
            Layout.preferredWidth: Look.px(64)
            Layout.preferredHeight: Look.px(40)
            radius: Look.r4
            color: Look.wash
            border.width: 1
            border.color: Look.line
            clip: true
            Image {
                anchors.fill: parent
                visible: root.image !== ""
                source: root.image !== "" ? "file://" + encodeURI(root.image) : ""
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: 128
                asynchronous: true
            }
        }
        Text {
            Layout.fillWidth: true
            text: root.image !== "" ? root.image.slice(root.image.lastIndexOf("/") + 1) : qsTr("无") // settings.background_none
            color: root.image !== "" ? Look.text : Look.textSubtle
            font: Look.font(Look.fs13)
            elide: Text.ElideMiddle
        }
        Button { visible: root.image !== ""; text: qsTr("清除"); kind: "ghost"; size: "sm"; onClicked: Prefs.background_image = null }
    }
    RowLayout {
        visible: root.image !== ""
        Layout.fillWidth: true
        spacing: Look.s8
        Text { text: qsTr("不透明度"); color: Look.textMuted; font: Look.font(Look.fs13) } // settings.background_opacity
        B.Slider {
            id: slider
            objectName: "backgroundOpacity"
            Layout.fillWidth: true
            from: 5; to: 100; stepSize: 5
            value: Prefs.background_opacity
            onMoved: Prefs.background_opacity = Math.round(value)
        }
        Text { text: Math.round(slider.value) + "%"; color: Look.textMuted; font: Look.font(Look.fs13) }
    }
    TextField {
        id: path
        objectName: "backgroundPath"
        Layout.fillWidth: true
        size: "sm"
        iconName: "image"
        placeholderText: qsTr("图片路径") // settings.background_path
        text: root.image
        onAccepted: Prefs.background_image = text === "" ? null : text
    }
}
