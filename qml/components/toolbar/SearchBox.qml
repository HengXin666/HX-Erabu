// The search box as Arke draws it in the title row (crates/app/src/explorer/top_bar.rs, scope.rs, sort_filter.rs;
// docs/arke-parity/pathbar-toolbar.md, section S): a magnifier, the text, the scope chip naming where it searches
// ("Studio ▾", shown once it holds a query or searches wider than this folder), a × that clears it. The placeholder
// says the same: "搜索“Studio”（Ctrl+F）", "搜索“Studio”的子文件夹". Esc clears it and gives the list the keyboard, Down
// and Enter go to the list's first item, Alt+↓ (or Enter in the empty box) opens the search options: where to search
// and the filters (类型 / 大小 / 修改日期). All state is `search` (a SearchController); this file only draws it.
// Standalone: SearchBox { search: SearchController { folder: "/home" } } (tst_toolbar loads it so)
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

FocusScope {
    id: root
    property var search: null
    // ── looks (Arke: the search box at about 45 % of the title row, 280 to 600 px wide at rest; h_ctl 32) ──
    property int boxHeight: 32
    property int chipFont: Theme.fontSmall
    property color fill: Theme.dark ? Theme.muted : Theme.card
    readonly property bool typing: field.activeFocus
    // in a pane's path box (the tabs in the title bar; Arke top_bar.rs:5-25, :835 `path_search_close`, sort_filter.rs:
    // 486-497): a × always ends it and brings the path back (closed), and Esc with a query only empties it
    property bool inPath: false
    readonly property bool optionsOpen: options.opened

    signal toList()          // Down: the list takes the keyboard on its first item (sort_filter.rs:659)
    signal activateFirst()   // Enter with a query: the first item opens (sort_filter.rs:452-480)
    signal escaped()         // Esc: the list takes the keyboard (sort_filter.rs:486-497)
    signal closed()          // inPath: the × pressed, the search cleared; the path comes back, the list takes the keyboard

    function focusField() { field.forceActiveFocus(); field.selectAll(); }
    function openOptions(keys) { options.popup(chip.visible ? chip : magnifier, 0, root.height); if (keys) options.currentIndex = 0; }

    implicitHeight: boxHeight
    implicitWidth: 420
    // what the text needs with the magnifier, the scope chip and the clear button (top_bar.rs:343 `content`): the
    // title row grows the box to it while typing
    readonly property real contentWidth: 10 + 16 + 6 + textMetrics.advanceWidth + 12 + (chip.visible ? chip.implicitWidth + 6 : 0)
                                         + (field.text !== "" ? 24 + 6 : 0) + 4
    TextMetrics { id: textMetrics; font.pixelSize: Theme.fontBody; text: field.text }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusMd
        color: root.fill
        border.width: 1
        border.color: field.activeFocus ? Theme.ring : Theme.input
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 4
        spacing: 6
        Icon {
            id: magnifier
            name: root.search && root.search.running ? "loader-circle" : "search"
            size: 16
            color: Theme.mutedForeground
        }
        B.TextField {
            id: field
            objectName: "searchField"
            Layout.fillWidth: true
            Layout.fillHeight: true
            leftPadding: 0
            rightPadding: 0
            verticalAlignment: TextInput.AlignVCenter
            font.pixelSize: Theme.fontBody
            color: Theme.foreground
            selectionColor: Theme.brandSoft
            selectedTextColor: Theme.foreground
            placeholderText: root.search ? (width < placeholderMetrics.advanceWidth ? root.search.shortPlaceholder : root.search.placeholder) : ""
            placeholderTextColor: Theme.textFaint
            background: Item {}
            text: root.search ? root.search.text : ""
            onTextEdited: if (root.search) root.search.text = text
            TextMetrics { id: placeholderMetrics; font: field.font; text: root.search ? root.search.placeholder : "" }
            Keys.onPressed: e => {
                const s = root.search;
                if (e.key === Qt.Key_Escape) {
                    const held = s.text !== "" || s.showingResults;
                    s.reset();
                    if (root.inPath && held) { // the box stays, empty (sort_filter.rs:489-492)
                        e.accepted = true;
                        return;
                    }
                    root.escaped();
                    e.accepted = true;
                } else if (e.key === Qt.Key_Down && (e.modifiers & Qt.AltModifier)) {
                    root.openOptions(true);
                    e.accepted = true;
                } else if (e.key === Qt.Key_Down) {
                    root.toList();
                    e.accepted = true;
                } else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                    if (field.text === "") root.openOptions(true); // the empty box: into the options (#795)
                    else root.activateFirst();
                    e.accepted = true;
                }
            }
        }
        B.AbstractButton {
            id: chip
            // where it searches (scope.rs:1166 `scope_chip_label`); its menu is the search options (Alt+↓)
            visible: !!root.search && root.search.chipShown
            Layout.preferredHeight: 24
            Layout.maximumWidth: 180
            leftPadding: 8
            rightPadding: 6
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            background: Rectangle { radius: Theme.radiusSm; color: chip.hovered ? Theme.hover : Theme.brandSoft }
            contentItem: RowLayout {
                spacing: 4
                Icon { name: root.search && root.search.scope === "subfolders" ? "folder-tree" : "folder"; size: 12; color: Theme.mutedForeground }
                Text {
                    Layout.fillWidth: true
                    text: root.search ? root.search.chipLabel : ""
                    elide: Text.ElideMiddle
                    color: Theme.foreground
                    font.pixelSize: root.chipFont
                }
                Icon { name: "chevron-down"; size: 12; color: Theme.mutedForeground }
            }
            B.ToolTip.visible: hovered
            B.ToolTip.text: qsTr("搜索选项（Alt+↓）")
            B.ToolTip.delay: 600
            onClicked: root.openOptions(false)
        }
        IconButton {
            visible: field.text !== "" && !root.inPath
            size: 24
            iconSize: 13
            iconName: "x"
            tip: qsTr("清除")
            focusPolicy: Qt.NoFocus
            onClicked: { root.search.reset(); field.forceActiveFocus(); }
        }
        IconButton {
            objectName: "pathSearchClose"
            visible: root.inPath
            size: 24
            iconSize: 13
            iconName: "x"
            tip: qsTr("关闭搜索并显示路径")
            focusPolicy: Qt.NoFocus
            onClicked: { if (root.search) root.search.reset(); root.closed(); }
        }
    }

    // the search options (scope.rs:1-20): 搜索范围, then the filters as terms of the query (index_query.rs set_facet)
    Menu {
        id: options
        readonly property string scope: root.search ? root.search.scope : "here"
        readonly property string type: root.search ? (root.search.text, root.search.facetValue("type")) : ""
        readonly property string size: root.search ? (root.search.text, root.search.facetValue("size")) : ""
        readonly property string date: root.search ? (root.search.text, root.search.facetValue("date")) : ""
        model: [
            { id: "scope:here", text: qsTr("当前文件夹"), shortcut: qsTr("边输入边筛选"), checkable: true, checked: scope === "here" },
            { id: "scope:subfolders", text: qsTr("含子文件夹"), shortcut: "Alt+S", checkable: true, checked: scope === "subfolders" },
            { id: "scope:computer", text: qsTr("整台电脑"), shortcut: qsTr("尚未开启"), enabled: false },
            { separator: true },
            { text: qsTr("类型"), icon: "layers", children: [
                { id: "type:", text: qsTr("所有类型"), checkable: true, checked: type === "" },
                { id: "type:folder", text: qsTr("文件夹"), checkable: true, checked: type === "folder" },
                { id: "type:document", text: qsTr("文档"), checkable: true, checked: type === "document" },
                { id: "type:image", text: qsTr("图片"), checkable: true, checked: type === "image" },
                { id: "type:audio", text: qsTr("音频"), checkable: true, checked: type === "audio" },
                { id: "type:video", text: qsTr("视频"), checkable: true, checked: type === "video" },
                { id: "type:archive", text: qsTr("压缩包"), checkable: true, checked: type === "archive" },
                { id: "type:code", text: qsTr("代码"), checkable: true, checked: type === "code" },
                { id: "type:app", text: qsTr("应用程序"), checkable: true, checked: type === "app" } ] },
            { text: qsTr("大小"), icon: "hard-drive", children: [
                { id: "size:", text: qsTr("不限大小"), checkable: true, checked: size === "" },
                { id: "size:empty", text: qsTr("空文件"), checkable: true, checked: size === "empty" },
                { id: "size:>1mb", text: qsTr("大于 %1").arg("1 MB"), checkable: true, checked: size === ">1mb" },
                { id: "size:>100mb", text: qsTr("大于 %1").arg("100 MB"), checkable: true, checked: size === ">100mb" },
                { id: "size:>1gb", text: qsTr("大于 %1").arg("1 GB"), checkable: true, checked: size === ">1gb" } ] },
            { text: qsTr("修改日期"), icon: "calendar", children: [
                { id: "date:", text: qsTr("不限时间"), checkable: true, checked: date === "" },
                { id: "date:today", text: qsTr("今天"), checkable: true, checked: date === "today" },
                { id: "date:thisweek", text: qsTr("本周"), checkable: true, checked: date === "thisweek" },
                { id: "date:thismonth", text: qsTr("本月"), checkable: true, checked: date === "thismonth" },
                { id: "date:thisyear", text: qsTr("今年"), checkable: true, checked: date === "thisyear" } ] },
            { id: "clear", text: qsTr("清除筛选"), icon: "funnel", enabled: type !== "" || size !== "" || date !== "" }
        ]
        onTriggered: id => {
            const s = root.search;
            if (id.startsWith("scope:")) s.setScope(id.slice(6));
            else if (id === "clear") { s.setFacet("type", ""); s.setFacet("size", ""); s.setFacet("date", ""); }
            else { const at = id.indexOf(":"); s.setFacet(id.slice(0, at), id.slice(at + 1)); }
            field.forceActiveFocus();
        }
    }
}
