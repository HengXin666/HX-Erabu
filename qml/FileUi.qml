// The file manager's menus and dialogs around the folder view, mounted here: the context menu
// (components/menu/FileContextMenu.qml), the operation dialogs and task center (components/ops/), properties, the
// compress dialog (Compressor), toasts with 撤销, batch rename and the user's commands, and the file-operation keys.
// The view (DetailList or ThumbnailGrid) is given as `view`; the window gives what the menu needs to know of it
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Item {
    id: ui
    property var view: null
    property var activate: null // function(row): what Enter / double-click does in Main.qml
    readonly property bool menuOpen: menu.visible
    // the window's side (Main.qml): the other pane's folder in a split window ("" none), whether it can split,
    // whether a path is a favorite
    property string peerFolder: ""
    property bool canSplit: false
    property bool hasTabs: false // the window has tabs: 在新标签页中打开 shows
    property var isPinned: null

    function paths() {
        if (!view)
            return [];
        return view.selection.map(i => Picker.files.get(i).path);
    }
    function state(list) {
        return { folder: Picker.folder, paths: list, showHidden: Picker.showHidden, sortKey: Picker.files.sortKey,
                 ascending: Picker.files.ascending, rowCount: Picker.files.count, hasTabs: hasTabs,
                 picking: !Picker.browsing, viewMode: Picker.view, peerFolder: peerFolder, canSplit: canSplit,
                 pinned: !!isPinned && isPinned(list.length === 1 ? list[0] : Picker.folder) };
    }
    function popup(index, x, y) {
        menu.entries = FileActions.menu(state(index < 0 ? [] : paths()));
        menu.popup(view, x, y);
    }
    function run(id) { return FileActions.run(id, state(paths())); }
    // the menu of given items (a folder of the path bar, a search result) at the window point x, y
    function popupPaths(list, x, y) {
        menu.model = FileActions.menu(state(list));
        const at = ui.mapFromItem(null, x, y);
        menu.popup(ui, at.x, at.y);
    }
    // file keys on the view; true when handled
    function key(e) {
        const ctrl = e.modifiers & Qt.ControlModifier, shift = e.modifiers & Qt.ShiftModifier, alt = e.modifiers & Qt.AltModifier;
        let id = "";
        // Arke's keys (crates/app/src/commands.rs:473-531): copy Ctrl+C / Ctrl+Insert, paste Ctrl+V / Shift+Insert,
        // delete Delete / Ctrl+D, copy_as_path Ctrl+Shift+C (the folder itself with nothing selected), new folder Ctrl+Shift+N
        const paste = (ctrl && !shift && !alt && e.key === Qt.Key_V) || (shift && !ctrl && !alt && e.key === Qt.Key_Insert);
        if ((ctrl && !shift && !alt && e.key === Qt.Key_C) || (ctrl && !shift && !alt && e.key === Qt.Key_Insert)) id = "copy";
        else if (ctrl && !shift && !alt && e.key === Qt.Key_X) id = "cut";
        else if (paste) { if (Picker.archive.active && !Picker.archive.changeable) return false; FileActions.paste(Picker.folder); return true; }
        else if (ctrl && shift && !alt && e.key === Qt.Key_C) id = "copyPath";
        else if (e.key === Qt.Key_Delete) id = shift ? "delete" : "trash";
        else if (ctrl && !shift && !alt && e.key === Qt.Key_D) id = "trash";
        else if (ctrl && shift && e.key === Qt.Key_N) { if (Picker.archive.active && !Picker.archive.changeable) return false; FileActions.create(Picker.folder, true); return true; }
        else if (alt && (e.key === Qt.Key_Return || e.key === Qt.Key_Enter)) id = "properties";
        if (id === "")
            return false;
        if ((id === "properties" || id === "copyPath") && paths().length === 0) {
            FileActions.run(id, state([]));
            return true;
        }
        return run(id);
    }
    function editCommands() { commands.show(state(paths())); }
    // hx-erabu --shot: the context menu on the first file (打开方式 highlighted; the shooter's Right key opens it), the
    // empty space's menu,
    // batch rename over the first files, the commands editor with two sample commands; "close" puts them away
    function shot(kind) {
        if (kind === "close") {
            menu.dismiss();
            batch.close();
            commands.close();
            return;
        }
        if (kind === "menuEmpty") { // the empty space's menu (Arke build.rs:728-811)
            if (view) view.clearSelection();
            popup(-1, 420, 260);
            return;
        }
        const rows = []; // the pictures
        for (let i = 0; i < Picker.files.count && rows.length < 4; ++i)
            if (/\.(jpg|png)$/.test(Picker.files.get(i).name)) rows.push(i);
        if (!view || rows.length === 0)
            return;
        const paths = rows.map(i => Picker.files.get(i).path);
        if (kind === "menu") {
            view.kit.set([rows[0]]);
            popup(rows[0], 240, 90);
            menu.currentIndex = (menu.model || []).findIndex(e => e && e.id === "openWith");
        } else if (kind === "rename") {
            view.kit.set(rows);
            batch.show(paths, 1);
        } else if (kind === "commands") {
            commands.show(state([paths[0]]));
            commands.rows = [{ name: qsTr("目录大小"), command: "konsole --hold -e du -sh {files}", targets: ["folder", "multi"],
                               mimeTypes: [], icon: "square-terminal" },
                             { name: qsTr("转成 WebP"), command: "cwebp -q 85 {file} -o {file}.webp", targets: ["file"],
                               mimeTypes: ["image/*"], icon: "image" }];
            commands.current = 1;
        }
    }
    // files let go on target (a folder, the trash): what Arke's drop policy says for the keys held
    function dropInto(list, target, kind) {
        const d = FileActions.dropDecision(list, target, { target: kind || "folder", modifiers: FileActions.keyboardModifiers() });
        if (d.op === "ask") dropMenu.ask(list, target, d.offers);
        else if (d.op === "transfer") FileActions.drop(list, target, d.transfer);
        else if (d.op === "recycle") FileActions.drop(list, target, "recycle");
        else if (d.op === "delete") FileActions.drop(list, target, "delete");
        return d.op !== "nothing";
    }
    function rowOf(path) { return Picker.files.indexOfName(path.slice(path.lastIndexOf("/") + 1)); }
    function invert() {
        const sel = {};
        view.selection.forEach(i => sel[i] = true);
        const rows = [];
        for (let i = 0; i < Picker.files.count; ++i)
            if (!sel[i]) rows.push(i);
        view.kit.set(rows);
    }

    FileContextMenu {
        id: menu
        accessHit: (path, letter, row, shift) => FileActions.accessHit(path, letter, row, shift)
        onRun: (id, shift) => FileActions.trigger(id, shift)
    }

    // after a job: reload the folder and select what it made (and rename a new folder or file in place)
    QtObject {
        id: pending
        property var names: []
        property bool rename: false
        function apply() {
            if (!ui.view || names.length === 0)
                return;
            const rows = Picker.files.rowsOfNames(names);
            if (rows.length < names.length && Picker.files.loading)
                return;
            ui.view.clearSelection();
            rows.forEach((r, k) => ui.view.select(r, k === 0 ? Qt.NoModifier : Qt.ControlModifier));
            if (rows.length > 0) {
                ui.view.positionViewAtIndex(rows[0], ListView.Contain);
                if (rename)
                    ui.view.renameIndex = rows[0];
            }
            names = [];
            rename = false;
        }
    }
    Connections {
        target: Picker.files
        // later: KeepSelection puts the old selection back on reordered() first
        function onSettled() { Qt.callLater(pending.apply); }
        function onListed() { Qt.callLater(pending.apply); }
        function onReordered() { Qt.callLater(pending.apply); }
    }

    Connections {
        target: FileActions
        function onChanged(folders, select, renameFirst) {
            if (folders.indexOf(Picker.folder) < 0 && !Picker.folder.startsWith("recent:"))
                return;
            pending.names = folders.indexOf(Picker.folder) >= 0 ? select : [];
            pending.rename = renameFirst;
            Picker.files.reload();
        }
        function onMessage(text, kind, undoable) {
            if (undoable)
                toaster.show(text, kind, 6000, qsTr("撤销"), () => FileActions.undo());
            else
                toaster.show(text, kind, kind === "error" ? 6000 : 2500);
        }
        function onViewRequested(id, list, arg) {
            switch (id) {
            case "open":
                if (list.length === 1 && ui.activate) ui.activate(ui.rowOf(list[0]));
                else Picker.accept(list);
                break;
            case "rename":
                // several: the first is renamed in place and names them all (FileActions.beginRename)
                if (ui.view && list.length > 0) ui.view.renameIndex = ui.rowOf(list[0]);
                break;
            case "confirmRenameExt":
                renameAsk.ask("ext", list[0], arg);
                break;
            case "confirmRenameTaken":
                renameAsk.ask("taken", list[0], arg, list[1]);
                break;
            case "confirmRenameMerge":
                renameAsk.ask("merge", list[0], arg, list[1]);
                break;
            case "renameAgain":
                renameAsk.reopen(ui.view, ui.rowOf(list[0]), arg);
                break;
            case "renameMany":
                batch.show(list);
                break;
            case "editCommands":
                commands.show(ui.state(list));
                break;
            case "selectAll":
                if (ui.view) ui.view.selectAll();
                break;
            case "invertSelection":
                if (ui.view) ui.invert();
                break;
            case "navigate":
                Picker.navigate(list[0]);
                break;
            case "reveal": {
                // the item in its folder, selected (Arke: 转到链接目标 → RevealPath)
                const cut = list[0].lastIndexOf("/");
                const parent = cut > 0 ? list[0].slice(0, cut) : "/";
                pending.names = [list[0].slice(cut + 1)];
                pending.rename = false;
                if (parent === Picker.folder) Qt.callLater(pending.apply);
                else Picker.navigate(parent);
                break;
            }
            case "view":
                Picker.view = arg;
                break;
            case "refresh":
                Picker.files.reload();
                break;
            case "sortBy":
                if (arg === "ascending" || arg === "descending") Picker.sortBy(Picker.files.sortKey, arg === "ascending");
                else Picker.sortBy(arg, arg === Picker.files.sortKey ? Picker.files.ascending : arg === "name" || arg === "type");
                break;
            case "showHidden":
                Prefs.show_hidden = !Picker.showHidden;
                break;
            case "properties":
                props.show(list);
                break;
            case "confirmDelete":
                del.ask("delete", list);
                break;
            case "confirmDeleteNoTrash":
                del.ask("noTrash", list);
                break;
            case "confirmRecycle":
                del.ask("recycle", list);
                break;
            }
        }
    }

    Shortcut { sequences: [StandardKey.Undo]; enabled: FileActions.canUndo; onActivated: FileActions.undo() }
    // F5 / Ctrl+R are the refresh command's (Main.qml CommandKeys): a second Shortcut on F5 would make it ambiguous
    Shortcut { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; enabled: FileActions.canRedo; onActivated: FileActions.redo() }
    // F2 on several items: the batch rename dialog, ahead of the view's own F2 (which renames the current row)
    Shortcut {
        sequence: "F2"
        enabled: !!ui.view && ui.view.activeFocus && ui.view.renameIndex < 0 && ui.view.selection.length > 1
        onActivated: ui.run("renameMany")
    }
    // ahead of the view's own Enter (which opens the file)
    Shortcut {
        sequences: ["Alt+Return", "Alt+Enter"]
        enabled: !!ui.view && ui.view.activeFocus && ui.view.renameIndex < 0
        onActivated: ui.key({ key: Qt.Key_Return, modifiers: Qt.AltModifier })
    }

    DeleteConfirm {
        id: del
        onRecycleRequested: list => FileActions.trash(list)
        onDeleteRequested: list => FileActions.deleteForGood(list)
    }
    RenameConfirm {
        id: renameAsk
        onAgreed: (path, name) => FileActions.renameAgreed(path, name)
        onMergeRequested: (path, name) => FileActions.mergeInto(path, name)
        onDeclined: (path, typed) => renameAsk.reopen(ui.view, ui.rowOf(path), typed)
    }
    ConflictDialog { resolver: FileActions.conflicts }
    // 回收站 (Arke recycle_bin.rs): over the view, until a place is chosen
    function openTrash() { trashPage.open(); }
    TrashPage {
        id: trashPage
        anchors.fill: parent
        visible: false
        z: 5
        bin: FileActions.trashBin
        onOpenFolder: path => Picker.navigate(path)
        onToast: (text, ok) => toaster.show(text, ok ? "success" : "error", 4000)
    }
    Connections {
        target: Picker
        function onFolderChanged() { trashPage.visible = false; }
    }
    DropMenu { id: dropMenu; onChosen: (list, target, how) => FileActions.drop(list, target, how) }

    // 属性: Arke's Properties window, one per request (components/preview/PropertiesDialog.qml)
    Component {
        id: propsWindow
        PropertiesDialog {
            id: propsDlg
            // 添加到收藏夹 / 从收藏夹移除 on the sidebar's favorites (Arke properties/commands.rs:216, view.rs:273)
            canFavorite: true
            isFavorite: propsDlg.paths.length === 1 && Sidebar.favoritePaths.indexOf(propsDlg.paths[0]) >= 0
            onFavoriteRequested: (p, add) => Sidebar.setFavorite(p, add)
            onOpenRequested: (p, isDir) => { if (isDir) Picker.navigate(p); else Picker.accept([p]); }
            onOpenInNewTabRequested: p => { if (typeof Picker.openTab === "function") Picker.openTab(p, false); else Picker.navigate(p); }
            onOpenWithRequested: p => FileActions.run("openWith/other", ui.state([p]))
            onCopyPathRequested: list => FileActions.run("copyPath", ui.state(list))
            onRevealRequested: p => { Picker.navigate(p.slice(0, p.lastIndexOf("/")) || "/"); Picker.reveal(p.slice(p.lastIndexOf("/") + 1)); }
        }
    }
    QtObject {
        id: props
        function show(list) {
            // an item inside an archive: what the archive's index says (archivedProps, Arke properties/archived.rs);
            // on the disk: the Properties window
            if (Picker.archive.active && Picker.archive.contains(list[0])) {
                archivedProps.show(list);
                return;
            }
            const w = propsWindow.createObject(null, { paths: list, transientParent: ui.Window.window });
            if (w) w.show();
        }
    }
    Dialog {
        id: archivedProps
        property var info: ({})
        property string sizeText: ""
        title: info.name || ""
        iconName: info.icon || "info"
        dialogWidth: 460
        function show(list) {
            info = Picker.archive.properties(list);
            sizeText = info.size || "";
            open();
        }
        onClosed: FileActions.stopMeasuring()
        Connections {
            target: FileActions
            function onPropertiesMeasured(bytes, files, folders) {
                archivedProps.sizeText = Qt.locale().formattedDataSize(bytes, 1, Locale.DataSizeTraditionalFormat)
                    + qsTr(" (%1 字节) · %2 个文件, %3 个文件夹").arg(Number(bytes).toLocaleString(Qt.locale(), "f", 0)).arg(files).arg(folders);
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.space1
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.type; key: qsTr("类型"); value: archivedProps.info.type || "" }
            KeyValueRow { Layout.fillWidth: true; key: qsTr("位置"); value: archivedProps.info.location || ""; mono: true; copyable: true }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.linkTarget; key: qsTr("指向"); value: archivedProps.info.linkTarget || ""; mono: true }
            KeyValueRow { Layout.fillWidth: true; key: qsTr("大小"); value: archivedProps.sizeText; wrap: true }
            // in an archive (Arke properties/archived.rs): what its index says
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.packed; key: qsTr("压缩后大小"); value: archivedProps.info.packed || "" }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.ratio; key: qsTr("比率"); value: archivedProps.info.ratio || "" }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.crc; key: "CRC-32"; value: archivedProps.info.crc || ""; mono: true }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.locked; key: ""; value: archivedProps.info.locked || "" }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.fixed; key: ""; value: archivedProps.info.fixed || "" }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.modified; key: qsTr("修改时间"); value: archivedProps.info.modified || "" }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.accessed; key: qsTr("访问时间"); value: archivedProps.info.accessed || "" }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.created; key: qsTr("创建时间"); value: archivedProps.info.created || "" }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.permissions; key: qsTr("权限"); value: archivedProps.info.permissions || ""; mono: true }
            KeyValueRow { Layout.fillWidth: true; visible: !!archivedProps.info.owner; key: qsTr("所有者"); value: archivedProps.info.owner || ""; mono: true }
        }
        buttons: [ Button { kind: "primary"; text: qsTr("关闭"); onClicked: archivedProps.close() } ]
    }

    TaskCenter {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space3
        actions: FileActions
    }

    CompressDialog {
        id: compressDialog
        formats: Compressor.formats
        exists: (f, n) => Compressor.exists(f, n)
        freeName: (f, n) => Compressor.freeName(f, n)
        onCompressRequested: r => Compressor.compress(r)
    }
    Connections {
        target: Compressor
        function onDialogRequested(list, folder, name) { compressDialog.show(list, folder, name); }
        function onMessage(text, kind) { toaster.show(text, kind, 6000); }
    }
    BatchRenameDialog { id: batch }
    CommandsDialog { id: commands }

    Toaster { id: toaster }
}
