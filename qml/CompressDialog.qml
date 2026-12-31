// 压缩到…: name, format, password (zip AES-256 / 7z), 加密文件名 (7z), 记入密码本, and what to do when the name is
// taken. Knows nothing of the app: FileUi.qml gives it the formats and the name checks (Compressor) and sends
// compressRequested(request) on; tst_compressui drives it alone.
import QtQuick
import QtQuick.Layouts
import HxUi

Dialog {
    id: dlg
    property var formats: []          // [{ id, suffix, password, encryptNames, available }]
    property var paths: []
    property string folder: ""
    property var exists: null         // function(folder, fileName) -> bool
    property var freeName: null       // function(folder, fileName) -> "name (2).zip"
    property string formatId: "zip"
    signal compressRequested(var request)

    readonly property var usable: formats.filter(f => f.available)
    readonly property var fmt: usable.find(f => f.id === formatId) || usable[0] || ({})
    readonly property string baseName: {
        const n = nameField.text.trim();
        return fmt.suffix && n.toLowerCase().endsWith(fmt.suffix) ? n.slice(0, n.length - fmt.suffix.length) : n;
    }
    readonly property string fileName: baseName + (fmt.suffix || "")
    readonly property bool nameOk: baseName.length > 0 && baseName.indexOf("/") < 0 && baseName !== "." && baseName !== ".."
    readonly property bool taken: nameOk && !!exists && exists(folder, fileName)
    readonly property bool encrypted: !!fmt.password && password.text.length > 0

    function show(list, where, name) {
        paths = list;
        folder = where;
        nameField.text = name;
        password.text = "";
        names.checked = false;
        remember.checked = true;
        conflictPick.currentIndex = 0;
        open();
        nameField.forceActiveFocus();
        nameField.selectAll();
    }
    function accept() {
        if (!nameOk)
            return;
        compressRequested({ paths: paths, folder: folder, name: baseName, format: fmt.id,
                            password: encrypted ? password.text : "", encryptNames: encrypted && !!fmt.encryptNames && names.checked,
                            remember: encrypted && remember.checked, overwrite: taken && conflictPick.currentIndex === 1 });
        password.text = "";
        close();
    }

    title: qsTr("压缩")
    text: paths.length === 1 ? qsTr("“%1”").arg(paths[0].slice(paths[0].lastIndexOf("/") + 1)) : qsTr("%1 项").arg(paths.length)
    iconName: "package"
    dialogWidth: 500
    onClosed: password.text = ""

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space3

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            TextField {
                id: nameField
                objectName: "name"
                Layout.fillWidth: true
                placeholderText: qsTr("压缩包名字")
                error: text.length > 0 && !dlg.nameOk
                onAccepted: dlg.accept()
            }
            Text {
                text: dlg.fmt.suffix || ""
                color: Theme.mutedForeground
                font.pixelSize: Theme.fontBody
                font.family: Theme.fontMono
            }
        }
        SegmentedControl {
            id: formatPick
            objectName: "format"
            Layout.fillWidth: true
            model: dlg.usable.map(f => f.id)
            currentIndex: Math.max(0, dlg.usable.findIndex(f => f.id === dlg.formatId))
            onActivated: i => dlg.formatId = dlg.usable[i].id
        }
        TextField {
            id: password
            objectName: "password"
            Layout.fillWidth: true
            iconName: "lock"
            echoMode: TextInput.Password
            enabled: !!dlg.fmt.password
            placeholderText: dlg.fmt.password ? (dlg.fmt.id === "zip" ? qsTr("密码 (AES-256), 不加密就留空") : qsTr("密码, 不加密就留空"))
                                              : qsTr("%1 不能加密, 要密码请选 zip 或 7z").arg(dlg.fmt.id || "")
            onAccepted: dlg.accept()
        }
        Text {
            // libarchive's AES zip encrypts file data only: names and symlink targets stay readable
            objectName: "zipNote"
            Layout.fillWidth: true
            visible: dlg.encrypted && dlg.fmt.id === "zip"
            text: qsTr("zip 加密只保护文件内容: 文件名和符号链接指向的路径仍可见. 要都藏起来请选 7z 并打开加密文件名")
            wrapMode: Text.Wrap
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
        }
        SettingRow {
            visible: !!dlg.fmt.encryptNames
            enabled: dlg.encrypted
            title: qsTr("加密文件名")
            text: qsTr("没有密码连里面有什么都看不到")
            ToggleSwitch { id: names; objectName: "encryptNames" }
        }
        SettingRow {
            visible: !!dlg.fmt.password
            enabled: dlg.encrypted
            title: qsTr("记入密码本")
            text: qsTr("以后打开这个包时自动用这个密码")
            ToggleSwitch { id: remember; objectName: "remember"; checked: true }
        }
        Banner {
            Layout.fillWidth: true
            shown: dlg.taken
            tone: "warning"
            title: qsTr("“%1” 已经存在").arg(dlg.fileName)
            text: conflictPick.currentIndex === 1 ? qsTr("压缩完成后替换它")
                  : qsTr("新的叫 “%1”").arg(dlg.taken && dlg.freeName ? dlg.freeName(dlg.folder, dlg.fileName) : "")
        }
        SegmentedControl {
            id: conflictPick
            objectName: "conflict"
            visible: dlg.taken
            model: [qsTr("保留两者"), qsTr("覆盖")]
            size: "sm"
        }
    }
    buttons: [
        Button { text: qsTr("取消"); kind: "ghost"; onClicked: dlg.close() },
        Button { objectName: "ok"; text: qsTr("压缩"); kind: "primary"; enabled: dlg.nameOk; onClicked: dlg.accept() }
    ]
}
