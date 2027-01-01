// The questions before deleting (Arke crates/app/src/explorer/confirm.rs, zh-CN of locales/operations.yml, trash.yml):
//   ask("recycle", paths)   移到回收站？ (Settings confirm_recycle)          → recycleRequested(paths)
//   ask("delete", paths)    永久删除? (Shift+Delete, always asked)         → deleteRequested(paths)
//   ask("noTrash", paths)   items on a drive without a trash: 永久删除     → deleteRequested(paths)
// Keys as confirm.rs:57-62: Y confirms (with Shift still held too; not where 取消 is the default), N cancels.
import QtQuick
import HxUi

ConfirmDialog {
    id: dlg
    property string kind: "delete"
    property var paths: []
    signal recycleRequested(var paths)
    signal deleteRequested(var paths)

    function leaf(p) { return p.slice(p.lastIndexOf("/") + 1); }
    function ask(k, list) { kind = k; paths = list; open(); }

    title: kind === "recycle" ? qsTr("移到回收站？") : kind === "noTrash" ? qsTr("这个位置没有回收站") : qsTr("永久删除?")
    text: {
        const one = paths.length === 1;
        if (kind === "recycle")
            return one ? qsTr("“%1”将移到回收站。").arg(leaf(paths[0])) : qsTr("%1 个项目将移到回收站。").arg(paths.length);
        if (kind === "noTrash")
            return one ? qsTr("“%1”所在的磁盘没有回收站，将永久删除，无法恢复。").arg(leaf(paths[0]))
                       : qsTr("有 %1 个项目所在的磁盘没有回收站，将永久删除，无法恢复。").arg(paths.length);
        return (one ? qsTr("“%1”").arg(leaf(paths[0])) : qsTr("%1 项").arg(paths.length)) + qsTr(" 将被永久删除, 无法恢复。");
    }
    confirmText: kind === "recycle" ? qsTr("移到回收站") : qsTr("永久删除")
    danger: kind !== "recycle"
    onAccepted: kind === "recycle" ? recycleRequested(paths) : deleteRequested(paths)

    Shortcut { enabled: dlg.visible && dlg.kind !== "noTrash"; sequences: ["Y", "Shift+Y"]; onActivated: { dlg.close(); dlg.accepted(); } }
    Shortcut { enabled: dlg.visible; sequences: ["N", "Shift+N"]; onActivated: { dlg.close(); dlg.rejected(); } }
}
