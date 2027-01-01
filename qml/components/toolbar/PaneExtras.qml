// HX-Erabu's own buttons at the end of the pane row, which Arke does not have and the owner keeps (BRIEF rule 2):
// the lock of an encrypted archive, its file name encoding, the node_modules and cache folders toggle, the password
// vault and the user's commands. Arke's own buttons are PaneRow's; this row goes in its `extras` slot
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

RowLayout {
    id: extras
    signal settingsRequested()
    signal vaultRequested()
    spacing: 4

    Icon {
        // inside an encrypted archive: locked until a password is known, open once it is
        visible: Picker.archive.active && Picker.archive.encrypted
        name: Picker.archive.locked ? "lock" : "lock-open"
        size: 16
        color: Picker.archive.locked ? Theme.warning : Theme.success
    }
    IconButton {
        id: encButton
        visible: Picker.archive.active && Picker.archive.encodingApplies
        iconName: "languages"
        tip: qsTr("文件名编码 (乱码时换一个)")
        onClicked: encMenu.popup(encButton, 0, encButton.height)
        Menu {
            id: encMenu
            model: Picker.archive.encodings.map(e => ({ id: e.id, text: e.text, checkable: true, checked: e.id === Picker.archive.encoding }))
            onTriggered: id => Picker.archive.encoding = id
        }
    }
    IconButton {
        iconName: "list-tree"
        active: Picker.files.showNoise
        tip: Picker.files.showNoise ? qsTr("收起 node_modules 等缓存目录") : qsTr("显示 node_modules 等缓存目录")
        onClicked: Picker.files.showNoise = !Picker.files.showNoise
    }
    IconButton {
        visible: Picker.browsing
        iconName: "key"
        tip: qsTr("解压密码库")
        onClicked: extras.vaultRequested()
    }
    IconButton {
        visible: Picker.browsing
        iconName: "settings"
        tip: qsTr("自定义命令")
        onClicked: extras.settingsRequested()
    }
}
