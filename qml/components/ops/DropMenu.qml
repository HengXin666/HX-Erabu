// The drop menu (Arke drop_policy.rs Op::Ask, dnd.rs): Alt held on letting go asks what to do, its first item what
// the same drop would do with no key, then the other transfers the files allow, a line and 取消 (dnd.menu_cancel).
// ask(paths, target, offers) with offers [{ id: move | copy | link | recycle | delete, text }]; chosen(paths, target, id)
import QtQuick
import HxUi

Menu {
    id: menu
    property var paths: []
    property string target: ""
    signal chosen(var paths, string target, string how)
    function ask(list, folder, offers) {
        paths = list;
        target = folder;
        model = offers.concat([{ separator: true }, { id: "cancel", text: qsTr("取消") }]);
        popup();
    }
    onTriggered: id => { if (id !== "cancel") chosen(paths, target, id); }
}
