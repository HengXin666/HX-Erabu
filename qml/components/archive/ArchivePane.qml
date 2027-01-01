// What a pane in an archive tells its window, by its ArchiveBrowser's signals: a file taken out for the preview,
// something that went wrong, something worth knowing (Arke archive.opened_copy), and the folder 解压到… asks for.
// One per pane, so each pane of a split window answers for its own archive.
//   ArchivePane { browser: Picker.archive; onPreviewReady: ...; onNotice: t => win.toast(t, "error") }
import QtQuick

QtObject {
    id: root
    property var browser: null
    signal previewReady(string path, string localFile)
    signal notice(string text)
    signal told(string text)
    signal chooseDestination(string archive, int selected)
    property Connections _c: Connections {
        target: root.browser
        ignoreUnknownSignals: true
        function onPreviewReady(path, localFile) { root.previewReady(path, localFile); }
        function onNotice(text) { root.notice(text); }
        function onTold(text) { root.told(text); }
        function onChooseDestination(archive, selected) { root.chooseDestination(archive, selected); }
    }
}
