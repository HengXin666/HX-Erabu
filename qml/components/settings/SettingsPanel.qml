// SettingsPanel: the Settings page as Arke lays it out (workspace/settings_panel.rs, settings_panel/registry.rs pages,
// rows.rs group): the pages down the left with the search box over them (search.rs), the chosen page's title and its
// groups on the right, each group a small heading over one card with hairlines between its rows (rows.rs:169-239).
// Typing in the search lists the rows of every page that match (search_page.rs), each under its page's name.
// The rows, pages and search are SettingsModel's (C++); each row draws itself (SettingRowItem).
//   SettingsPanel { onActionRequested: what => ...; onCloseRequested: ... }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: root
    color: Look.paper
    property alias page: rows.page
    signal actionRequested(string what)
    signal closeRequested()

    SettingsModel {
        id: rows
        page: "General"
    }

    // the keys come in with the page (Arke settings_panel.rs:103 escape → CloseSettings in the SettingsPage context):
    // shown, it takes the focus, so Esc closes it and Tab walks its controls instead of the file list behind it (#69)
    activeFocusOnTab: false
    Keys.onEscapePressed: root.closeRequested()
    onVisibleChanged: if (visible) root.forceActiveFocus()
    // eats the presses and wheel turns that miss a control, so nothing under the page gets them
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: root.forceActiveFocus(); onWheel: w => w.accepted = true }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- the pages (settings_panel.rs nav) ----
        ColumnLayout {
            // a layout in a layout fills by default: with the page's ListView (no implicit width) the only other filler,
            // the list of pages took the whole width and the page got 2 px, its rows drawn off to the right (#69)
            Layout.fillWidth: false
            Layout.preferredWidth: Look.widthForText(240)
            Layout.fillHeight: true
            // its rows are fixed-height, so its minimum is all of them: without this a window lower than the list of
            // pages made the whole row that tall, the page's ListView with it, and the page ran off the bottom with
            // nothing to scroll (#69). It gives way and clips instead; the page beside it scrolls.
            Layout.minimumHeight: 0
            clip: true
            Layout.margins: Look.s12
            spacing: Look.s4
            Text {
                text: qsTr("设置")
                color: Look.text
                font: Look.font(Look.fs20, true)
                Layout.bottomMargin: Look.s8
            }
            SearchField {
                id: search
                Layout.fillWidth: true
                size: "sm"
                placeholderText: qsTr("查找设置") // settings.search
                onTextChanged: rows.query = text
            }
            Item { Layout.preferredHeight: Look.s8 }
            Repeater {
                model: rows.pages
                delegate: SidebarItem {
                    required property var modelData
                    objectName: "settings-page-" + modelData.id
                    Layout.fillWidth: true
                    text: modelData.title
                    iconName: modelData.icon
                    selected: rows.query === "" && rows.page === modelData.id
                    onClicked: { search.text = ""; rows.page = modelData.id; }
                }
            }
            Item { Layout.fillHeight: true }
        }

        Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: Look.line }

        // ---- the page ----
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: rows
            topMargin: Look.s24
            bottomMargin: Look.s32
            leftMargin: Look.s32
            rightMargin: Look.s32
            ScrollBar.vertical: ScrollBar {}
            header: Text {
                width: list.width - list.leftMargin - list.rightMargin
                text: rows.query !== "" ? qsTr("“%1”的搜索结果").arg(rows.query)
                                         : (rows.pages.find(p => p.id === rows.page) || {}).title || ""
                color: Look.text
                font: Look.font(Look.fs24, true)
                bottomPadding: Look.s8
            }
            delegate: Column {
                id: cell
                required property int index
                required property string groupTitle
                required property bool groupStart
                required property string pageTitle
                width: list.width - list.leftMargin - list.rightMargin
                Text { // group heading (rows.rs:199-218)
                    visible: cell.groupStart && text !== ""
                    width: parent.width
                    text: rows.query !== "" ? cell.pageTitle + (cell.groupTitle ? " › " + cell.groupTitle : "") : cell.groupTitle
                    topPadding: Look.s16
                    bottomPadding: Look.s8
                    leftPadding: Look.s4
                    color: Look.textMuted
                    font: Look.font(Look.fs13, true)
                }
                Rectangle { // the group's card, drawn a row at a time: hairline between rows
                    width: parent.width
                    height: item.implicitHeight
                    color: Look.card
                    border.width: 1
                    border.color: Look.line
                    radius: cell.groupStart ? Look.r8 : 0
                    SettingRowItem {
                        id: item
                        anchors.left: parent.left
                        anchors.right: parent.right
                        row: rows.rowAt(cell.index)
                        onActionRequested: what => root.actionRequested(what)
                    }
                }
            }
            EmptyState {
                anchors.centerIn: parent
                visible: rows.count === 0 && rows.query !== ""
                title: qsTr("没有找到设置") // settings.search.none
            }
        }
    }
}
