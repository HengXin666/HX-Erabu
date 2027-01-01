// The detail columns of a pane: a zip has its own two after the others (Arke prefs.rs Col::OF_ZIP, details.rs
// detail_columns: 压缩后大小, 比率); anything else has size and date. Widths are here to change in one place.
//   ArchiveColumns { id: cols; zip: Picker.archive.zip }   DetailList { columns: cols.columns }
import QtQuick

QtObject {
    property bool zip: false
    property int sizeWidth: 96
    property int dateWidth: 148
    property int ratioWidth: 64
    readonly property var columns: zip
        ? [{ role: "sizeText", title: qsTr("大小"), width: sizeWidth, align: "right", sortKey: "size" },
           { role: "modifiedText", title: qsTr("修改时间"), width: dateWidth, sortKey: "modified" },
           { role: "packedText", title: qsTr("压缩后大小"), width: sizeWidth, align: "right" },
           { role: "ratioText", title: qsTr("比率"), width: ratioWidth, align: "right" }]
        : [{ role: "sizeText", title: qsTr("大小"), width: sizeWidth, align: "right", sortKey: "size" },
           { role: "modifiedText", title: qsTr("修改时间"), width: dateWidth, sortKey: "modified" }]
}
