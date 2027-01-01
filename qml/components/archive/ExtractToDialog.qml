// 解压到… (HX-Erabu's own row on archives and on items inside one): asks for a folder, then the pane's browser
// extracts the whole archive or the entries it was asked for.
//   ExtractToDialog { browser: Picker.archive; folder: Picker.folder }
//   Connections { target: Picker.archive; function onChooseDestination(a, n) { dlg.ask(a, n) } }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Dialog {
    id: root
    property var browser: null     // the pane's ArchiveBrowser
    property string folder: ""     // the folder the pane shows (the default outside an archive)
    property string archive: ""
    property int selected: 0       // entries picked inside the archive; 0 = all of it
    function ask(archivePath, count) { archive = archivePath; selected = count; open(); }
    title: selected > 0 ? qsTr("把选中的 %1 项解压到…").arg(selected) : qsTr("解压到…")
    text: archive.slice(archive.lastIndexOf("/") + 1)
    // inside an archive: beside it; else the folder shown
    onAboutToShow: dest.text = browser && browser.active ? browser.archive.slice(0, browser.archive.lastIndexOf("/")) : folder
    TextField {
        id: dest
        objectName: "destinationField"
        Layout.fillWidth: true
        iconName: "folder-open"
        onAccepted: go.clicked()
    }
    buttons: [Button { text: qsTr("取消"); kind: "ghost"; onClicked: root.close() },
              Button { id: go; objectName: "extractButton"; text: qsTr("解压"); kind: "primary"; enabled: dest.text !== ""
                       onClicked: { root.browser.extractInto(root.archive, dest.text); root.close(); } }]
}
