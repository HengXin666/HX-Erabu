// Back / forward / up, the path bar and filter field (given as children), and the view toggles
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: bar
    default property alias content: slot.data
    property Item pathBar
    property Item searchField
    signal settingsRequested()
    readonly property bool inRecent: Picker.folder.startsWith("recent:")
    readonly property bool underHome: Picker.folder === Picker.homePath || Picker.folder.startsWith(Picker.homePath + "/")
    readonly property string rootLabel: inRecent ? qsTr("最近") : underHome ? qsTr("主目录") : ""
    readonly property string rootIcon: inRecent ? "clock" : underHome ? "house" : "hard-drive"
    readonly property var segments: {
        const f = Picker.folder;
        if (f === "" || inRecent)
            return inRecent ? ["recent:///"] : [];
        const base = underHome ? Picker.homePath : "/";
        const out = [base];
        let acc = base === "/" ? "" : base;
        for (const part of f.slice(acc.length).split("/").filter(x => x)) {
            acc += "/" + part;
            out.push(acc);
        }
        return out;
    }

    implicitHeight: 48
    color: Theme.background

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space3
        anchors.rightMargin: Theme.space3
        spacing: Theme.space1
        IconButton { iconName: "arrow-left"; tip: qsTr("后退 (Alt+←)"); enabled: Picker.canBack; onClicked: Picker.back() }
        IconButton { iconName: "arrow-right"; tip: qsTr("前进 (Alt+→)"); enabled: Picker.canForward; onClicked: Picker.forward() }
        IconButton { iconName: "arrow-up"; tip: qsTr("上一级 (Alt+↑)"); enabled: !bar.inRecent && Picker.folder !== "/"; onClicked: Picker.up() }
        Item { width: Theme.space1 }
        Icon {
            // inside an encrypted archive: locked until a password is known, open once it is
            visible: Picker.archive.active && Picker.archive.encrypted
            name: Picker.archive.locked ? "lock" : "lock-open"
            size: 16
            color: Picker.archive.locked ? Theme.warning : Theme.success
        }
        RowLayout {
            id: slot
            Layout.fillWidth: true
            spacing: Theme.space2
        }
        Item { width: Theme.space1 }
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
        SegmentedControl {
            size: "sm"
            model: [{ text: "", icon: "list" }, { text: "", icon: "layout-grid" }]
            currentIndex: Picker.view === "grid" ? 1 : 0
            onActivated: i => Picker.view = i === 1 ? "grid" : "list"
        }
        IconButton {
            iconName: Picker.showHidden ? "eye" : "eye-off"
            active: Picker.showHidden
            tip: Picker.showHidden ? qsTr("隐藏隐藏文件 (Ctrl+H)") : qsTr("显示隐藏文件 (Ctrl+H)")
            onClicked: Picker.showHidden = !Picker.showHidden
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
            onClicked: win.openVault()
        }
        IconButton {
            iconName: "panel-right"
            active: win.previewOn
            tip: qsTr("预览 (F3)")
            onClicked: win.previewOn = !win.previewOn
        }
        IconButton {
            visible: Picker.browsing
            iconName: "settings"
            tip: qsTr("自定义命令")
            onClicked: bar.settingsRequested()
        }
    }
}
