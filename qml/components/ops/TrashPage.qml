// The 回收站 page (Arke crates/app/src/recycle_bin.rs, recycle_bin/columns.rs, menu.rs, sort.rs): the trashed items
// with 原位置, 删除日期 and size, sortable; the search box filters by name and original location; 还原 / 永久删除 on
// the selection, 全部还原 and 清空回收站 on the whole bin, each asked first as Arke asks (recycle.confirm_*). The
// right-click menu: 还原, 永久删除, 打开原位置. `bin` is the TrashBin model (FileActions.trashBin); toast(text, ok)
// reports what happened; openFolder(path) goes to the original location
import QtQuick
import QtQuick.Layouts
import HxUi

Rectangle {
    id: page
    property var bin: null
    signal openFolder(string path)
    signal toast(string text, bool ok)
    signal closed()
    // look
    property int headerSpacing: Theme.space2

    color: Theme.background
    function open() { visible = true; bin.reload(); list.forceActiveFocus(); }
    function selected() { return bin.pathsOf(list.selection); }

    Connections {
        target: page.bin
        function onDone(text, ok) { page.toast(text, ok); }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space3
        spacing: page.headerSpacing
        RowLayout {
            Layout.fillWidth: true
            spacing: page.headerSpacing
            IconButton { iconName: "arrow-left"; tip: qsTr("返回"); onClicked: { page.visible = false; page.closed(); } }
            Text { text: qsTr("回收站"); color: Theme.foreground; font.pixelSize: Theme.fontTitle; font.bold: true }
            Item { Layout.fillWidth: true }
            SearchField {
                Layout.preferredWidth: 220
                placeholderText: qsTr("搜索回收站")
                onTextChanged: page.bin.filter = text
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space1
            Button { size: "sm"; iconName: "undo-2"; text: qsTr("还原"); enabled: list.selectionCount > 0; onClicked: page.bin.restore(page.selected()) }
            Button { size: "sm"; iconName: "circle-x"; text: qsTr("永久删除"); enabled: list.selectionCount > 0; onClicked: ask.show("purge", page.selected()) }
            Item { Layout.fillWidth: true }
            Button { size: "sm"; kind: "ghost"; text: qsTr("全部还原"); enabled: page.bin && page.bin.total > 0; onClicked: ask.show("restoreAll", []) }
            Button { size: "sm"; kind: "ghost"; text: qsTr("清空回收站"); enabled: page.bin && page.bin.total > 0; onClicked: ask.show("empty", []) }
        }
        DetailList {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: count > 0
            model: page.bin
            titleRole: "name"
            iconNameRole: "iconName"
            titleSortKey: "name"
            sortKey: page.bin ? page.bin.sortKey : ""
            ascending: page.bin ? page.bin.ascending : true
            columns: [ { role: "from", title: qsTr("原位置"), width: 220, sortKey: "from" },
                       { role: "deletedText", title: qsTr("删除日期"), width: 150, sortKey: "deleted" },
                       { role: "sizeText", title: qsTr("大小"), width: 90, align: "right", sortKey: "size" } ]
            onSortRequested: key => page.bin.sortBy(key)
            onContextRequested: (index, x, y) => { if (index >= 0) menu.popup(list, x, y); }
            Keys.onDeletePressed: if (list.selectionCount > 0) ask.show("purge", page.selected())
        }
        EmptyState {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: list.count === 0
            iconName: "trash-2"
            title: qsTr("回收站为空")
            text: qsTr("删除的文件会先放在这里，可以还原，也可以永久删除")
        }
        Text { text: page.bin ? page.bin.summary : ""; color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
    }

    Menu {
        id: menu
        model: [ { id: "restore", text: qsTr("还原"), icon: "undo-2" },
                 { id: "purge", text: qsTr("永久删除"), icon: "circle-x", danger: true },
                 { separator: true },
                 { id: "from", text: qsTr("打开原位置"), icon: "folder-open", enabled: list.selectionCount === 1 } ]
        onTriggered: id => {
            const sel = page.selected();
            if (id === "restore") page.bin.restore(sel);
            else if (id === "purge") ask.show("purge", sel);
            else if (id === "from") { page.visible = false; page.openFolder(page.bin.originalFolder(sel[0])); }
        }
    }

    ConfirmDialog {
        id: ask
        property string what: ""
        property var paths: []
        function show(w, p) { what = w; paths = p; open(); }
        title: what === "purge" ? qsTr("永久删除？") : what === "restoreAll" ? qsTr("全部还原？") : qsTr("清空回收站？")
        text: what === "purge" ? (paths.length === 1 ? qsTr("“%1”将永久删除，无法恢复。").arg(page.bin.data(page.bin.index(list.selection[0], 0), Qt.UserRole + 1))
                                                     : qsTr("%1 个项目将永久删除，无法恢复。").arg(paths.length))
            : what === "restoreAll" ? qsTr("%1 个项目将放回原位置。").arg(page.bin.total)
            : qsTr("其中的 %1 个项目将永久删除，无法恢复。").arg(page.bin.total)
        confirmText: what === "restoreAll" ? qsTr("全部还原") : what === "empty" ? qsTr("清空回收站") : qsTr("永久删除")
        danger: what !== "restoreAll"
        onAccepted: what === "purge" ? page.bin.purge(paths) : what === "restoreAll" ? page.bin.restoreAll() : page.bin.empty()
    }
}
