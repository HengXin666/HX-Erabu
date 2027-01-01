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

    // the pane's "解压" button inside an archive (Arke context_bar.rs:287-299 extract_button; qml/components/archive)
    ExtractAllButton { browser: Picker.browsing ? Picker.archive : null }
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
        id: settingsButton
        visible: Picker.browsing
        iconName: "settings"
        tip: qsTr("设置")
        onClicked: settingsMenu.popup(settingsButton, 0, settingsButton.height)
        // HX-Erabu has no settings window yet: Arke's Settings › Browsing switch (enter.rs:7-8, #2069) sits here,
        // with its words, beside the user's commands
        Menu {
            id: settingsMenu
            model: [{ id: "archivesAsFolders", text: qsTr("把压缩文件作为文件夹打开"), shortcut: qsTr("即使默认由其他程序打开"),
                      icon: "package", checkable: true, checked: Picker.archivesAsFolders },
                    { separator: true },
                    { id: "commands", text: qsTr("自定义命令…"), icon: "square-terminal" }]
            onTriggered: id => {
                if (id === "archivesAsFolders")
                    Picker.archivesAsFolders = !Picker.archivesAsFolders;
                else if (id === "commands")
                    extras.settingsRequested();
            }
        }
    }
}
