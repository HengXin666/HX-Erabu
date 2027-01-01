// The questions a rename can ask (Arke crates/app/src/explorer/ops/rename.rs, ops/taken_name.rs, confirm.rs):
//   ask("ext", path, name)     要更改扩展名吗？ (Settings warn_extension_change)  → agreed(path, name)
//   ask("taken", path, free)   重命名文件: the first free name "X (2).txt" instead  → agreed(path, free)
//   ask("merge", path, name)   合并文件夹: the folder's items into the one named so → mergeRequested(path, name)
// Saying no: declined(path, typed), typed = the name typed in the box (ask's 4th argument, else name), which
// reopen(view, row, typed) puts back in the box (Arke ops/rename.rs:36-57 RenameAgain, poll_rename_again: 804-845)
import QtQuick
import HxUi

ConfirmDialog {
    id: dlg
    property string kind: "ext"
    property string path: ""
    property string name: ""
    property string typed: ""
    signal agreed(string path, string name)
    signal mergeRequested(string path, string name)
    signal declined(string path, string name)

    function ask(k, p, n, t) { kind = k; path = p; name = n; typed = t || n; open(); }
    // the rename box on `row` again, holding `text` with its base selected; only while the user is where the rename
    // left them (rename.rs undisturbed_since: nothing else renamed, the selection still that item)
    function reopen(view, row, text) {
        if (!view || row < 0 || view.renameIndex >= 0)
            return false;
        if (view.selection && view.selection.length > 0 && (view.selection.length !== 1 || view.selection[0] !== row))
            return false;
        view.renameIndex = row;
        const kids = view.contentItem ? view.contentItem.children : [];
        for (let i = 0; i < kids.length; ++i) {
            if (typeof kids[i].begin === "function" && kids[i].open === true) { // HX-UI InlineRename, just begun
                kids[i].begin(text, true);
                return true;
            }
        }
        return false;
    }
    readonly property string leaf: path.slice(path.lastIndexOf("/") + 1)

    title: kind === "ext" ? qsTr("要更改扩展名吗？") : kind === "taken" ? qsTr("重命名文件") : qsTr("合并文件夹")
    text: kind === "ext" ? qsTr("改为“%1”后，文件可能无法用原来的程序打开。").arg(name)
        : kind === "taken" ? qsTr("要将“%1”重命名为“%2”吗？此位置已有同名文件。").arg(leaf).arg(name)
        : qsTr("此目标位置已包含名为“%1”的文件夹。如果有同名文件，会先询问你如何处理。要合并这两个文件夹吗？").arg(name)
    confirmText: kind === "merge" ? qsTr("合并") : qsTr("重命名")
    onAccepted: kind === "merge" ? mergeRequested(path, name) : agreed(path, name)
    onRejected: declined(path, typed)
}
