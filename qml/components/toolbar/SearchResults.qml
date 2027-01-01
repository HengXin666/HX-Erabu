// What a subfolder search found, shown in place of the folder (Arke explorer/search.rs, scope.rs:17-19; the list
// keeps the search's own order): each item with the folder it is in, its size and date; "正在搜索…" while the walk
// runs, a line when nothing matched, when the folder could not be searched or the first 5000 are shown.
// "相近结果" (explorer/similar.rs; search.similar): closed, a row under the list that looks for them when pressed
// (Enter / Space on it too); open, the row stays under the list as a heading (the Details list has no rows to put it
// between, as Arke's List view); nothing matched as typed, a note above them.
// `results` is a SearchController's results, `search` the controller. activated(path, isDir) opens one
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

Item {
    id: root
    property var search: null
    readonly property var results: search ? search.results : null
    readonly property alias list: list
    signal activated(string path, bool isDir)
    signal contextRequested(string path, real x, real y)

    readonly property string similar: search ? search.similar : ""
    property int rowHeight: 32

    Rectangle {
        // list.similar_only (locales/browse.yml:3497)
        id: onlyNote
        objectName: "similarOnlyNote"
        visible: root.similar === "only" && !!root.results && root.results.count > 0
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: visible ? root.rowHeight : 0
        color: Theme.muted
        Text {
            anchors.fill: parent
            anchors.leftMargin: 16
            verticalAlignment: Text.AlignVCenter
            text: qsTr("没有完全匹配的项目，改为显示相近结果")
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
        }
    }
    B.AbstractButton {
        // list.similar (locales/browse.yml:3479): closed, pressing it looks for them; open, a heading
        id: similarRow
        objectName: "similarRow"
        visible: root.similar === "closed" || root.similar === "open"
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: visible ? root.rowHeight : 0
        enabled: root.similar === "closed"
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        onClicked: if (root.search) root.search.openSimilar()
        background: Rectangle {
            color: similarRow.hovered && similarRow.enabled ? Theme.hover : "transparent"
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.border }
            FocusRing { shown: similarRow.visualFocus; radius: 0 }
        }
        contentItem: Row {
            leftPadding: 16
            spacing: 6
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: root.similar === "open" ? "chevron-down" : "chevron-right"
                size: 14
                color: Theme.mutedForeground
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("相近结果")
                color: Theme.mutedForeground
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    DetailList {
        id: list
        objectName: "searchResults"
        anchors.top: onlyNote.bottom
        anchors.bottom: similarRow.top
        anchors.left: parent.left
        anchors.right: parent.right
        model: root.results
        iconRole: "icon"
        titleRole: "name"
        columns: [{ role: "location", title: qsTr("位置"), width: 220 },
                  { role: "sizeText", title: qsTr("大小"), width: 96, align: "right" },
                  { role: "modifiedText", title: qsTr("修改日期"), width: 148 }]
        onActivated: i => { const e = root.results.get(i); root.activated(e.path, e.isDir); }
        onContextRequested: (i, x, y) => { if (i >= 0) { const p = list.mapToItem(null, x, y); root.contextRequested(root.results.get(i).path, p.x, p.y); } }
        dragData: rows => ({ "text/uri-list": rows.map(i => root.results.get(i).url.toString()).join("\r\n") })
    }
    EmptyState {
        anchors.centerIn: parent
        visible: !!root.search && (root.results.count === 0)
        iconName: root.search && root.search.failed ? "circle-alert" : "search"
        title: !root.search ? ""
             : root.search.running ? qsTr("正在搜索…")
             : root.search.failed ? qsTr("无法搜索“%1”").arg(root.search.chipLabel)
             : qsTr("没有匹配的项目") // locales/browse.yml:3424 list.no_match
        text: root.search && root.search.failed ? qsTr("文件夹已移动或删除、所在的驱动器或服务器没有连接，或者你没有访问权限") : ""
    }
    Text {
        // the walk stops at the first 5000 matches (core/src/search.rs:63 MAX_HITS)
        visible: !!root.search && root.search.full
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottomMargin: 8
        text: qsTr("最匹配的 %1 个").arg(5000) // locales/browse.yml:730 scope.top_hits
        color: Theme.mutedForeground
        font.pixelSize: Theme.fontSmall
    }
}
