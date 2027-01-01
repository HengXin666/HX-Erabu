// Arke's "添加网络位置" dialog (crates/app/src/net_dialog.rs), opened by "+" beside the Network heading: a row of
// chips picks a shared folder (SMB), SFTP, WebDAV or FTP (:888 `render_protocols`; a shared folder only where gio can
// mount one), then the fields of that kind (:1164 `render_smb_fields`, :1258 `render_remote_fields`); a whole URL in
// the Server field wins over the port and folder fields. 连接 saves the location to the sidebar (KDE's places file, as
// Dolphin's "Add Network Folder") and connects through gvfs; the reason it failed shows in the dialog for another try.
// The password lives only in its field and the one call that connects: never saved, cleared after each try.
// `login` opens it as Arke's sign-in dialog (:9 / :13) for a location that asked who signs in
import QtQuick
import QtQuick.Layouts
import HxUi

Dialog {
    id: dlg
    property var sidebar: null
    property var protocols: []       // {id, text}
    property string protocol: "smb"
    property bool login: false
    property string loginUrl: ""
    property bool busy: false
    property string error: ""

    function show() {
        login = false;
        protocols = sidebar ? sidebar.netProtocols() : [];
        protocol = protocols.length ? protocols[0].id : "sftp";
        for (const f of [folder, host, port, path, user, password]) f.text = "";
        port.text = protocol === "sftp" ? "22" : protocol === "ftp" ? "21" : "";
        error = "";
        busy = false;
        open();
        (protocol === "smb" ? folder : host).forceActiveFocus();
    }
    function signIn(url, name, reason) {
        login = true;
        loginUrl = url;
        user.text = name;
        password.text = "";
        error = reason;
        busy = false;
        open();
        (name === "" ? user : password).forceActiveFocus();
    }
    function submit() {
        if (busy || !sidebar) return;
        error = "";
        if (login) {
            busy = true;
            sidebar.signIn(loginUrl, user.text, password.text);
            password.text = "";
            return;
        }
        const why = sidebar.addNetworkPlace({ protocol: dlg.protocol, folder: folder.text, host: host.text, port: port.text,
                                              path: path.text, user: user.text }, password.text);
        password.text = "";
        if (why !== "") { error = why; return; }
        busy = true;
    }
    readonly property bool urlInHost: host.text.indexOf("://") >= 0

    title: login ? (loginUrl.startsWith("smb:") ? qsTr("登录共享文件夹") : qsTr("登录服务器")) : qsTr("添加网络位置")
    text: login ? qsTr("输入 %1 的用户名和密码").arg(loginUrl)
          : protocol === "smb" ? qsTr("添加共享文件夹")
          : protocol === "sftp" ? qsTr("通过 SSH 浏览服务器")
          : protocol === "ftp" ? qsTr("通过 FTP 浏览服务器")
          : qsTr("通过 https 浏览 WebDAV 服务器（Nextcloud、NAS 等）")
    iconName: "globe"
    dialogWidth: 440

    Connections {
        target: dlg.sidebar
        function onNetworkDone(url, why) {
            if (!dlg.visible || !dlg.busy) return;
            dlg.busy = false;
            if (why === "") dlg.close();
            else dlg.error = why;
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space2
        Keys.onReturnPressed: dlg.submit()
        Keys.onEnterPressed: dlg.submit()

        Text { visible: !dlg.login; text: qsTr("连接类型"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        SegmentedControl {
            visible: !dlg.login
            Layout.fillWidth: true
            size: "sm"
            model: dlg.protocols.map(p => p.text)
            currentIndex: Math.max(0, dlg.protocols.findIndex(p => p.id === dlg.protocol))
            onActivated: i => {
                dlg.protocol = dlg.protocols[i].id;
                port.text = dlg.protocol === "sftp" ? "22" : dlg.protocol === "ftp" ? "21" : "";
                dlg.error = "";
            }
        }

        Text { visible: !dlg.login && dlg.protocol === "smb"; text: qsTr("文件夹"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        TextField {
            id: folder
            objectName: "net-folder"
            visible: !dlg.login && dlg.protocol === "smb"
            Layout.fillWidth: true
            placeholderText: "\\\\server\\share"
        }

        Text { visible: !dlg.login && dlg.protocol !== "smb"; text: qsTr("服务器"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        TextField {
            id: host
            objectName: "net-host"
            visible: !dlg.login && dlg.protocol !== "smb"
            Layout.fillWidth: true
            placeholderText: qsTr("nas.local，或完整网址")
        }
        RowLayout {
            visible: !dlg.login && dlg.protocol !== "smb"
            Layout.fillWidth: true
            spacing: Theme.space2
            ColumnLayout {
                Layout.preferredWidth: 90
                Text { text: qsTr("端口"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
                TextField { id: port; Layout.fillWidth: true; enabled: !dlg.urlInHost; placeholderText: dlg.protocol === "webdav" ? "443" : "" }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Text { text: qsTr("服务器上的文件夹（可选）"); color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
                TextField { id: path; Layout.fillWidth: true; enabled: !dlg.urlInHost; placeholderText: "/" }
            }
        }

        Text {
            text: dlg.protocol === "sftp" && !dlg.login ? qsTr("用户名") : qsTr("用户名（可选）")
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
        }
        TextField { id: user; objectName: "net-user"; Layout.fillWidth: true; placeholderText: dlg.protocol === "smb" ? qsTr("用户名，或 域\\用户名") : "" }
        Text {
            text: dlg.protocol === "sftp" && !dlg.login ? qsTr("密码（留空则使用 SSH 代理）") : qsTr("密码")
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
        }
        TextField { id: password; Layout.fillWidth: true; echoMode: TextInput.Password }

        Text {
            visible: dlg.error !== ""
            Layout.fillWidth: true
            text: dlg.error
            color: Theme.destructive
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSmall
        }
    }
    buttons: [
        Button { text: qsTr("取消"); onClicked: dlg.close() },
        Button {
            kind: "primary"
            text: dlg.busy ? qsTr("正在连接…") : dlg.login ? qsTr("登录") : qsTr("连接")
            loading: dlg.busy
            onClicked: dlg.submit()
        }
    ]
}
