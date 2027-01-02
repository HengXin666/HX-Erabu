// HomePage: Home as Arke draws it (home.rs:5-26): the page title, then the favorites as large cards, the drives with
// their space, the network places and the recent files (at most RECENT_MAX 10), in a column at most 1000 px wide,
// centred (page_max_w). Each part can be hidden in Settings › Sidebar & Home (HomePart) and folded by its heading;
// with all hidden the page says so and offers the setting. The data is HomeModel's (recent files, folding, hiding)
// and the places the window lists (the window's Sidebar favorites / thisPc / network), given in.
// The keyboard (home.rs:16-23, #322): Tab brings it to the page and a ring (focus_ring, theme.rs:2158-2171) shows the
// picked card; the arrows move between the cards (HomeModel.stepTo, home.rs:219-281), Home / End to the first / last,
// Enter opens, Shift+F10 or Menu opens its menu; Left from a part's first card goes to its heading, where Left folds
// it, Right opens it or goes back to the cards, and Enter does either (fold_or_step, home.rs:1928-1942).
//   HomePage { favorites: win.favoritePlaces; drives: Sidebar.thisPc; network: Sidebar.network
//              onOpenPath: p => Picker.navigate(p); onOpenSettings: ... }
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Rectangle {
    id: root
    property var favorites: []
    property var drives: []
    property var network: []
    signal openPath(string path)
    signal openFile(string path)
    signal menuFor(string path, real x, real y)
    signal openSettings()
    color: "transparent"
    activeFocusOnTab: true
    onVisibleChanged: if (visible) forceActiveFocus()

    // the keyboard's spot (index into spots()) and whether its ring shows (home.rs Ring)
    property int cursor: -1
    property bool ring: false
    property Item pickedItem: null
    readonly property var sections: [favSec, driveSec, netSec, recentSec]
    readonly property var repeaters: [favRep, driveRep, netRep, recentRep]
    // the headings and cards as drawn, in reading order: { part, heading, folded, x, y, w, h } and the item of each
    function spots() {
        const out = [], items = [];
        for (let i = 0; i < sections.length; ++i) {
            const sec = sections[i];
            if (!sec.visible)
                continue;
            const add = (item, heading) => {
                const p = item.mapToItem(flick.contentItem, 0, 0);
                out.push({ part: sec.part, heading: heading, folded: heading && sec.folded, x: p.x, y: p.y, w: item.width, h: item.height });
                items.push(item);
            };
            add(sec.heading, true);
            if (!sec.folded)
                for (let k = 0; k < repeaters[i].count; ++k)
                    if (repeaters[i].itemAt(k)) add(repeaters[i].itemAt(k), false);
        }
        return { spots: out, items: items };
    }
    function firstStop(all) {
        for (let i = 0; i < all.spots.length; ++i)
            if (!all.spots[i].heading || all.spots[i].folded) return i;
        return -1;
    }
    function moveTo(all, ix) {
        if (ix < 0 || ix >= all.items.length)
            return;
        cursor = ix;
        ring = true;
        if (pickedItem && pickedItem.picked !== undefined) pickedItem.picked = false;
        pickedItem = all.items[ix];
        if (!all.spots[ix].heading) pickedItem.picked = true;
        const s = all.spots[ix]; // reveal_card: scroll just enough to show it
        if (s.y < flick.contentY) flick.contentY = Math.max(0, s.y - Look.s16);
        else if (s.y + s.h > flick.contentY + flick.height)
            flick.contentY = Math.min(flick.contentHeight - flick.height, s.y + s.h - flick.height + Look.s16);
    }
    Keys.onPressed: event => {
        const all = spots();
        const at = cursor >= 0 && cursor < all.spots.length && ring ? cursor : -1;
        const spot = at >= 0 ? all.spots[at] : null;
        const menuKey = event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier));
        const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
        if (event.key === Qt.Key_End) moveTo(all, all.spots.length - 1);
        else if (event.key === Qt.Key_Home) moveTo(all, firstStop(all));
        else if (enter && at < 0 && HomeModel.nothingShown) root.openSettings();
        else if (at < 0 && (enter || menuKey || [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].includes(event.key)))
            moveTo(all, firstStop(all)); // the first key only shows the ring, on the first card
        else if (enter) {
            if (spot.heading) HomeModel.fold(spot.part, !spot.folded);
            else all.items[at].open();
        } else if (menuKey) {
            if (!spot.heading) all.items[at].menu(all.items[at].width / 2, all.items[at].height / 2);
        } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            const fold = event.key === Qt.Key_Left;
            if (spot.heading && spot.folded !== fold) HomeModel.fold(spot.part, fold);
            else if (!(spot.heading && fold)) moveTo(all, HomeModel.stepTo(all.spots, at, fold ? "left" : "right"));
        } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
            moveTo(all, HomeModel.stepTo(all.spots, at, event.key === Qt.Key_Up ? "up" : "down"));
        else
            return;
        event.accepted = true;
    }
    onActiveFocusChanged: if (!activeFocus) ring = false

    readonly property bool shown: Prefs.changedCount >= 0
    function hidden(part) { return shown && HomeModel.isHidden(part); }
    Component.onCompleted: HomeModel.places = favorites || []
    onFavoritesChanged: HomeModel.places = favorites || []

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + Look.s32 * 2
        clip: true
        ScrollBar.vertical: ScrollBar {}

        Rectangle { // the ring on the keyboard's spot: a line in the text colour just inside its edge
            readonly property var at: root.ring && root.activeFocus && root.pickedItem && root.pickedItem.visible
                ? root.pickedItem.mapToItem(flick.contentItem, 0, 0) : null
            visible: at !== null
            z: 10
            x: at ? at.x : 0
            y: at ? at.y : 0
            width: root.pickedItem ? root.pickedItem.width : 0
            height: root.pickedItem ? root.pickedItem.height : 0
            radius: Look.r8
            color: "transparent"
            border.width: 2
            border.color: Look.text
        }

        ColumnLayout {
            id: column
            width: Math.min(Look.px(1000), flick.width - Look.s32 * 2)
            x: (flick.width - width) / 2
            y: Look.s32
            spacing: Look.s24

            Text { text: qsTr("主页"); color: Look.text; font: Look.font(Look.fs24, true) }

            HomeSection {
                id: favSec
                Layout.fillWidth: true
                visible: !root.hidden("favorites") && (root.favorites || []).length > 0
                part: "favorites"; title: qsTr("收藏夹"); count: (root.favorites || []).length
                Flow {
                    width: parent.width
                    spacing: Look.s8
                    Repeater {
                        id: favRep
                        model: root.favorites
                        delegate: QuickCard {
                            required property var modelData
                            label: modelData.label; iconName: modelData.icon || "folder"; path: modelData.path
                            onOpen: root.openPath(path)
                            onMenu: (x, y) => root.menuFor(path, x, y)
                        }
                    }
                }
            }
            HomeSection {
                id: driveSec
                Layout.fillWidth: true
                visible: !root.hidden("drives") && (root.drives || []).length > 0
                part: "drives"; title: qsTr("驱动器"); count: (root.drives || []).length
                Flow {
                    width: parent.width
                    spacing: Look.s8
                    Repeater {
                        id: driveRep
                        model: root.drives
                        delegate: PlaceCard {
                            required property var modelData
                            label: modelData.label; iconName: modelData.icon || "hard-drive"; path: modelData.path
                            freeText: modelData.freeText || ""
                            used: modelData.used !== undefined ? modelData.used : -1
                            onOpen: root.openPath(path)
                            onMenu: (x, y) => root.menuFor(path, x, y)
                        }
                    }
                }
            }
            HomeSection {
                id: netSec
                Layout.fillWidth: true
                visible: !root.hidden("network") && (root.network || []).length > 0
                part: "network"; title: qsTr("网络位置"); count: (root.network || []).length
                Flow {
                    width: parent.width
                    spacing: Look.s8
                    Repeater {
                        id: netRep
                        model: root.network
                        delegate: PlaceCard {
                            required property var modelData
                            label: modelData.label; iconName: modelData.icon || "globe"; path: modelData.path
                            onOpen: root.openPath(path)
                            onMenu: (x, y) => root.menuFor(path, x, y)
                        }
                    }
                }
            }
            HomeSection {
                id: recentSec
                Layout.fillWidth: true
                visible: !root.hidden("recent")
                part: "recent"; title: qsTr("最近使用的文件"); count: HomeModel.recentFiles.length
                Column {
                    width: parent.width
                    Repeater {
                        id: recentRep
                        model: HomeModel.recentFiles
                        delegate: RecentRow {
                            required property var modelData
                            width: parent.width
                            name: modelData.name; folder: modelData.folder; ago: modelData.ago; icon: modelData.icon; path: modelData.path
                            onOpen: root.openFile(path)
                            onMenu: (x, y) => root.menuFor(path, x, y)
                        }
                    }
                    Text { // the list is empty
                        visible: !HomeModel.loading && HomeModel.recentFiles.length === 0
                        text: qsTr("还没有最近使用的文件")
                        color: Look.textSubtle
                        font: Look.font(Look.fs13)
                    }
                }
            }
            EmptyState { // every part hidden (home.rs:11-12)
                Layout.fillWidth: true
                visible: HomeModel.nothingShown
                iconName: "house"
                title: qsTr("主页上的内容都已隐藏")
                actionText: qsTr("打开设置")
                onAction: root.openSettings()
            }
        }
    }
}
