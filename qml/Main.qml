// The picker window: places and folder tree on the left, the folder as a list or grid, an optional preview,
// and the name / filter / choices row with the accept button. Created once and kept hidden between requests.
// Browsing (hx-erabu without --portal) is the same window as a file manager: activating a file opens it with
// its default app (Picker.accept), the bottom row is a status line, Esc does not close
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

AppWindow {
    id: win
    property bool previewOn: false
    property string forcedTheme: ""
    readonly property var selectedPaths: {
        const v = view.item;
        if (!v)
            return [];
        return v.selection.map(i => Picker.files.get(i).path);
    }
    readonly property var currentEntry: view.item && view.item.currentIndex >= 0 ? Picker.files.get(view.item.currentIndex) : null

    function acceptNow() {
        if (Picker.mode === "save") {
            const target = Picker.savePath(Picker.currentName);
            if (target !== "" && Picker.exists(target) && !overwrite.visible) {
                overwrite.text = qsTr("“%1” 已经存在, 替换它吗?").arg(target.slice(target.lastIndexOf("/") + 1));
                overwrite.open();
                return;
            }
        }
        const r = Picker.accept(selectedPaths);
        if (r === "navigated" && view.item)
            view.item.forceActiveFocus();
    }
    // files let go on the view: into the folder row under them (i >= 0) or this folder; Shift moves
    function dropFiles(i, urls, action) {
        const paths = urls.map(u => decodeURIComponent(u.toString().replace(/^file:\/\//, ""))).filter(p => p.startsWith("/"));
        if (i < 0 && view.item && view.item.draggingOut)
            return; // our own files let go beside themselves
        const target = i >= 0 ? Picker.files.get(i).path : Picker.folder;
        FileActions.transfer(paths, target, action === Qt.MoveAction);
    }
    function selectForShot(i) { if (view.item) view.item.select(i, 0); }
    // Space: Quick Look on the current file; inside an archive it is taken out to the cache first
    function peekCurrent() {
        const e = currentEntry;
        if (!e || e.isDir)
            return;
        if (Picker.archive.active)
            Picker.archive.preview(e.path);
        else
            peek.show(e.path, e.path, e.mime, e.sizeText);
    }
    function openVault() { vaultDialog.open(); }
    function shotUi(kind) { fileUi.shot(kind); }
    function activate(index) {
        const e = Picker.files.get(index);
        if (e.isDir)
            Picker.navigate(e.path);
        else if (Picker.mode === "save") {
            Picker.currentName = e.name;
            acceptNow();
        } else if (view.item && view.item.isSelected(index))
            acceptNow();
        else
            Picker.accept([e.path]);
    }

    width: 1040
    height: 660
    minimumWidth: 640
    minimumHeight: 420
    visible: false
    readonly property string browseTitle: Picker.folder.startsWith("recent:") ? qsTr("最近")
        : Picker.folder === "/" ? "/" : Picker.folder.slice(Picker.folder.lastIndexOf("/") + 1)
    title: Picker.browsing ? browseTitle + " — HX-Erabu" : Picker.title
    titleText: Picker.browsing ? browseTitle : Picker.title
    shadow: true
    color: "transparent"
    Component.onCompleted: Theme.mode = Picker.systemDark ? "dark" : "light"
    onForcedThemeChanged: Theme.mode = forcedTheme

    onClosing: close => { if (Picker.active) Picker.reject(); }

    Shortcut { sequences: [StandardKey.Cancel]; enabled: Picker.active && !Picker.browsing && !path.editing; onActivated: Picker.reject() }
    Shortcut { sequence: "Ctrl+L"; onActivated: path.edit() }
    Shortcut { sequence: "Ctrl+H"; onActivated: Picker.showHidden = !Picker.showHidden }
    Shortcut { sequence: "Ctrl+F"; onActivated: search.focusField() }
    Shortcut { sequence: "Alt+Up"; enabled: !search.activeFocus && !nameField.activeFocus && !path.editing; onActivated: Picker.up() }
    // Backspace goes up only from the files, as Arke's FileList binding
    Shortcut { sequence: "Backspace"; enabled: !!view.item && view.item.activeFocus && view.item.renameIndex < 0; onActivated: Picker.up() }
    Shortcut { sequence: "Alt+Left"; onActivated: Picker.back() }
    Shortcut { sequence: "Alt+Right"; onActivated: Picker.forward() }
    Shortcut { sequence: "Ctrl+1"; onActivated: Picker.view = "list" }
    Shortcut { sequence: "Ctrl+2"; onActivated: Picker.view = "grid" }
    Shortcut { sequence: "F3"; onActivated: win.previewOn = !win.previewOn }

    Connections {
        target: Picker
        function onActiveChanged() {
            if (!Picker.active)
                return;
            search.text = "";
            if (Picker.mode === "save") { nameField.forceActiveFocus(); nameField.selectBase(); }
            else if (view.item) view.item.forceActiveFocus();
        }
        function onFolderChanged() { places.revealFolder(); }
        function onReveal(name) { pendingReveal.name = name; pendingReveal.tryNow(); }
    }
    Connections {
        target: Picker.archive
        function onPreviewReady(path, localFile) {
            const i = Picker.files.indexOfName(path.slice(path.lastIndexOf("/") + 1));
            const e = i >= 0 ? Picker.files.get(i) : null;
            peek.show(path, localFile, e ? e.mime : "", e ? e.sizeText : "");
        }
        function onNotice(text) { win.toast(text, "error"); }
        function onChooseDestination(archive, selected) { destDialog.archive = archive; destDialog.selected = selected; destDialog.open(); }
        function onPromptChanged() { askDialog.sync(); }
    }
    Connections { target: ArchiveTasks; function onPromptChanged() { askDialog.sync(); } }
    QtObject {
        id: pendingReveal
        property string name: ""
        function tryNow() {
            if (name === "" || !view.item) return;
            const i = Picker.files.indexOfName(name);
            if (i < 0) return;
            view.item.select(i, 0);
            view.item.positionViewAtIndex(i, ListView.Contain);
            name = "";
        }
    }
    Connections { target: Picker.files; function onListed() { pendingReveal.tryNow(); } }
    KeepSelection { id: keep; view: view.item; model: Picker.files }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Toolbar {
            id: toolbar
            Layout.fillWidth: true
            pathBar: path
            searchField: search
            onSettingsRequested: fileUi.editCommands()
            PathBar {
                id: path
                Layout.fillWidth: true
                segments: toolbar.segments
                rootLabel: toolbar.rootLabel
                rootIcon: toolbar.rootIcon
                completer: typed => Picker.complete(typed)
                onActivated: p => Picker.navigate(p)
            }
            SearchField {
                id: search
                Layout.preferredWidth: 200
                size: "sm"
                placeholderText: qsTr("筛选当前文件夹")
                onTextChanged: Picker.files.filterText = text
                Keys.onDownPressed: if (view.item) view.item.forceActiveFocus()
                Keys.onReturnPressed: if (Picker.files.count > 0) win.activate(0)
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            PlacesPane {
                id: places
                Layout.preferredWidth: 240
                Layout.fillHeight: true
            }
            Rectangle { Layout.fillHeight: true; width: 1; color: Theme.border }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Loader {
                    id: view
                    anchors.fill: parent
                    anchors.margins: Picker.view === "grid" ? Theme.space2 : 0
                    sourceComponent: Picker.view === "grid" ? gridView : listView
                    onLoaded: pendingReveal.tryNow()
                    // file keys the view leaves unhandled (Ctrl+C / X / V, Delete, Alt+Enter ...)
                    Keys.onPressed: e => e.accepted = fileUi.key(e)
                }
                EmptyState {
                    anchors.centerIn: parent
                    visible: Picker.files.count === 0 && !Picker.files.loading
                    iconName: Picker.files.error !== "" ? "circle-alert" : (search.text !== "" ? "search" : "folder-open")
                    title: Picker.files.error === "denied" ? qsTr("没有权限读取这个文件夹")
                         : Picker.files.error === "not-found" ? qsTr("文件夹不存在")
                         : Picker.files.error === "not-archive" ? qsTr("这不是能打开的压缩包")
                         : Picker.files.error !== "" ? Picker.files.error
                         : search.text !== "" ? qsTr("没有匹配 “%1” 的文件").arg(search.text) : qsTr("空文件夹")
                    text: Picker.files.hiddenCount > 0 && !Picker.showHidden ? qsTr("%1 个隐藏项, Ctrl+H 显示").arg(Picker.files.hiddenCount) : ""
                }
                FileUi {
                    id: fileUi
                    anchors.fill: parent
                    view: view.item
                    activate: i => win.activate(i)
                }
                DropArea {
                    anchors.fill: parent
                    enabled: !view.item || !view.item.acceptDrops
                    keys: ["text/uri-list"]
                    onDropped: drop => {
                        if (!drop.hasUrls) return;
                        const p = decodeURIComponent(drop.urls[0].toString().replace(/^file:\/\//, ""));
                        Picker.navigate(p);
                        drop.accept(Qt.CopyAction);
                    }
                }
            }

            Rectangle { visible: win.previewOn; Layout.fillHeight: true; width: 1; color: Theme.border }
            Preview {
                visible: win.previewOn
                Layout.preferredWidth: 280
                Layout.fillHeight: true
                entry: win.currentEntry
            }
        }

        Rectangle { visible: tasks.visible; Layout.fillWidth: true; height: 1; color: Theme.border }
        TaskPanel {
            id: tasks
            visible: Picker.browsing && ArchiveTasks.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space2
            Layout.rightMargin: Theme.space2
            model: ArchiveTasks
            summary: ArchiveTasks.summary
            overallProgress: ArchiveTasks.running > 0 ? ArchiveTasks.overallProgress : -1
            maxListHeight: 180
            onPauseRequested: i => ArchiveTasks.pause(i)
            onResumeRequested: i => ArchiveTasks.resume(i)
            onCancelRequested: i => ArchiveTasks.cancel(i)
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

        BottomBar {
            id: bottom
            Layout.fillWidth: true
            nameField: nameField
            selectionCount: view.item ? view.item.selectionCount : 0
            onAccepted: win.acceptNow()
            TextField {
                id: nameField
                visible: Picker.mode === "save"
                Layout.fillWidth: true
                size: "sm"
                placeholderText: qsTr("文件名")
                text: Picker.currentName
                onTextEdited: Picker.currentName = text
                Keys.onReturnPressed: win.acceptNow()
                Keys.onEnterPressed: win.acceptNow()
                function selectBase() {
                    const dot = text.lastIndexOf(".");
                    select(0, dot > 0 ? dot : text.length);
                }
            }
        }
    }

    Component {
        id: listView
        DetailList {
            model: Picker.files
            iconRole: "icon"
            titleRole: "name"
            dimRole: "dim"
            titleSortKey: "name"
            sortKey: Picker.files.sortKey
            ascending: Picker.files.ascending
            multiSelect: Picker.multiple
            columns: Picker.archive.active
                ? [{ role: "sizeText", title: qsTr("大小"), width: 96, align: "right", sortKey: "size" },
                   { role: "packedText", title: qsTr("压缩后"), width: 96, align: "right" },
                   { role: "ratioText", title: qsTr("比例"), width: 64, align: "right" },
                   { role: "modifiedText", title: qsTr("修改时间"), width: 148, sortKey: "modified" }]
                : [{ role: "sizeText", title: qsTr("大小"), width: 96, align: "right", sortKey: "size" },
                   { role: "modifiedText", title: qsTr("修改时间"), width: 148, sortKey: "modified" }]
            spaceSelects: !Picker.browsing
            Keys.onSpacePressed: event => { if (Picker.browsing) win.peekCurrent(); else event.accepted = false; }
            dragData: rows => ({ "text/uri-list": rows.map(i => Picker.files.get(i).url.toString()).join("\r\n") })
            // a column picked anew starts as Arke's starts_ascending (crates/core/src/sort.rs:50-57): name and type A to Z,
            // dates and sizes newest / largest first; a click on the sorted column flips it
            onSortRequested: (key, asc) => Picker.sortBy(key, key === Picker.files.sortKey ? asc : key === "name" || key === "type")
            onActivated: i => win.activate(i)
            renamable: !Picker.folder.startsWith("recent:") && !Picker.archive.active
            folderRole: "isDir"
            typeAheadRole: "name"
            onContextRequested: (i, x, y) => fileUi.popup(i, x, y)
            onRenameCommitted: (i, text) => FileActions.rename(Picker.files.get(i).path, text)
            acceptDrops: !Picker.folder.startsWith("recent:") && !Picker.archive.active
            onDropOnIndex: (i, urls, action) => win.dropFiles(i, urls, action)
            onCurrentIndexChanged: if (!keep.moving && Picker.mode === "save" && currentIndex >= 0 && !Picker.files.get(currentIndex).isDir) Picker.currentName = Picker.files.get(currentIndex).name
        }
    }
    Component {
        id: gridView
        ThumbnailGrid {
            model: Picker.files
            sourceRole: "source"
            titleRole: "name"
            compactRole: "compact"
            cellSize: 120
            aspect: 1
            fillMode: Image.PreserveAspectFit
            multiSelect: Picker.multiple
            spaceSelects: !Picker.browsing
            Keys.onSpacePressed: event => { if (Picker.browsing) win.peekCurrent(); else event.accepted = false; }
            onActivated: i => win.activate(i)
            renamable: !Picker.folder.startsWith("recent:") && !Picker.archive.active
            folderRole: "isDir"
            typeAheadRole: "name"
            onContextRequested: (i, x, y) => fileUi.popup(i, x, y)
            onRenameCommitted: (i, text) => FileActions.rename(Picker.files.get(i).path, text)
            acceptDrops: !Picker.folder.startsWith("recent:") && !Picker.archive.active
            onDropOnIndex: (i, urls, action) => win.dropFiles(i, urls, action)
            onCurrentIndexChanged: if (!keep.moving && Picker.mode === "save" && currentIndex >= 0 && !Picker.files.get(currentIndex).isDir) Picker.currentName = Picker.files.get(currentIndex).name
        }
    }

    ConfirmDialog {
        id: overwrite
        title: qsTr("替换文件?")
        confirmText: qsTr("替换")
        danger: true
        onAccepted: Picker.accept([])
    }

    PreviewOverlay {
        id: peek
        property string path: ""
        property string file: ""
        property string mime: ""
        readonly property bool isImage: mime.startsWith("image/")
        readonly property bool isText: mime.startsWith("text/") || ["application/json", "application/xml", "application/x-shellscript", "application/javascript"].includes(mime)
        function show(p, f, m, size) {
            path = p; file = f; mime = m;
            title = p.slice(p.lastIndexOf("/") + 1);
            subtitle = size || "";
            iconName = isImage ? "image" : "file-text";
            textView.text = isText ? Picker.archive.readText(f) : "";
            open();
        }
        contentPadding: !isImage
        onOpenRequested: { close(); Picker.accept([path]); }
        Image {
            anchors.fill: parent
            visible: peek.isImage
            source: peek.isImage && peek.file !== "" ? "file://" + encodeURI(peek.file) : ""
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            autoTransform: true
        }
        Flickable {
            anchors.fill: parent
            visible: peek.isText
            clip: true
            contentHeight: textView.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            Text {
                id: textView
                width: parent.width
                color: Theme.foreground
                font.family: Theme.fontMono
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
            }
        }
        EmptyState {
            anchors.centerIn: parent
            visible: !peek.isImage && !peek.isText
            iconName: "file"
            title: qsTr("这种文件没有预览")
            text: qsTr("按 打开 用它的程序打开")
        }
    }

    // the question an archive is waiting on: a password when every remembered one failed (browsing or an
    // extract task), or an existing file while extracting
    Dialog {
        id: askDialog
        readonly property bool browsingAsks: Picker.archive.prompt.kind !== undefined
        readonly property var prompt: browsingAsks ? Picker.archive.prompt : ArchiveTasks.prompt
        property bool answering: false
        title: prompt.kind === "conflict" ? qsTr("文件已存在") : prompt.kind === "limit" ? qsTr("可能是压缩炸弹") : qsTr("需要解压密码")
        dialogWidth: 460
        function sync() {
            if (prompt.kind !== undefined && !opened) open();
            else if (prompt.kind === undefined && opened) { answering = true; close(); answering = false; }
        }
        function answerPassword(pw) {
            if (browsingAsks) Picker.archive.answerPassword(pw); else ArchiveTasks.answerPassword(pw);
        }
        onOpened: askPrompt.focusField()
        // Esc or a click outside: give up this password / skip this file / stop at the limit
        onClosed: {
            if (answering || prompt.kind === undefined) return;
            if (prompt.kind === "conflict") ArchiveTasks.answerConflict("skip", false);
            else if (prompt.kind === "limit") ArchiveTasks.answerLimit(false);
            else answerPassword("");
        }
        ArchivePrompt {
            id: askPrompt
            Layout.fillWidth: true
            prompt: askDialog.prompt
            onPasswordGiven: pw => askDialog.answerPassword(pw)
            onConflictAnswered: (choice, forAll) => ArchiveTasks.answerConflict(choice, forAll)
            onLimitAnswered: goOn => ArchiveTasks.answerLimit(goOn)
        }
    }

    Dialog {
        id: destDialog
        property string archive: ""
        property int selected: 0 // entries picked inside the archive; 0 = all of it
        title: selected > 0 ? qsTr("把选中的 %1 项解压到…").arg(selected) : qsTr("解压到…")
        text: archive.slice(archive.lastIndexOf("/") + 1)
        onAboutToShow: dest.text = Picker.archive.active ? Picker.archive.archive.slice(0, Picker.archive.archive.lastIndexOf("/")) : Picker.folder
        TextField {
            id: dest
            Layout.fillWidth: true
            iconName: "folder-open"
            onAccepted: go.clicked()
        }
        buttons: [Button { text: qsTr("取消"); kind: "ghost"; onClicked: destDialog.close() },
                  Button { id: go; text: qsTr("解压"); kind: "primary"; enabled: dest.text !== ""
                           onClicked: { Picker.archive.extractInto(destDialog.archive, dest.text); destDialog.close(); } }]
    }

    VaultDialog { id: vaultDialog }
}
