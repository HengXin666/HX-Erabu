// Several items selected: how many, files and folders, total size, the modified range and how many of each type
// (crates/app/src/explorer/preview.rs:1170-1262 selection_summary; KINDS_SHOWN 6). The data is PreviewController's
// `summary`.
//   SelectionSummary { summary: ctl.summary }
import QtQuick
import QtQuick.Layouts
import HxUi

ColumnLayout {
    id: s
    property var summary: ({})
    property color subtle: Theme.mutedForeground
    spacing: Theme.space2

    Text {
        Layout.fillWidth: true
        text: s.summary.title || ""
        color: Theme.foreground
        font.pixelSize: Theme.fontLarge
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    Text { text: s.summary.parts || ""; color: s.subtle; font.pixelSize: Theme.fontSmall }
    InfoTable { Layout.fillWidth: true; rows: s.summary.rows || [] }
    Text { Layout.topMargin: Theme.space2; text: qsTr("类型"); color: s.subtle; font.pixelSize: Theme.fontSmall }
    Repeater {
        model: s.summary.kinds || []
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: Theme.space2
            Image { source: modelData.icon; sourceSize: Qt.size(16, 16); Layout.preferredWidth: 16; Layout.preferredHeight: 16 }
            Text { Layout.fillWidth: true; text: modelData.label; elide: Text.ElideRight; color: Theme.foreground; font.pixelSize: Theme.fontSmall }
            Text { text: modelData.count; color: s.subtle; font.pixelSize: Theme.fontSmall }
        }
    }
    Text { visible: text !== ""; text: s.summary.other || ""; color: s.subtle; font.pixelSize: Theme.fontSmall }
}
