// "解压" in an archive, where File Explorer has "Extract all" (Arke view/context_bar.rs extract_button): all of it
// into a new folder beside the archive. Shows only while the pane is in an archive.
//   ExtractAllButton { browser: Picker.archive }
import QtQuick
import HxUi
import HxErabu

Button {
    property var browser: null
    visible: !!browser && browser.active
    kind: "secondary"
    size: "sm"
    iconName: "package"
    text: qsTr("解压")
    onClicked: browser.extractAll()
}
