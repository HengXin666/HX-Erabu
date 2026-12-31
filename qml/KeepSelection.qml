// Keeps a view's selection and current row on the same files while the rows move under it. DetailList and
// ThumbnailGrid select by row; a FolderModel update moves rows (a sort switch, files added or removed on disk, the
// rest of a big folder arriving), so the names are taken on aboutToReorder() and selected again on reordered().
//   KeepSelection { view: loader.item; model: Picker.files }
// moving is true during such an update: a view's onCurrentIndexChanged should not act on it as a user's choice.
import QtQuick

QtObject {
    id: root
    property var view: null  // DetailList or ThumbnailGrid: selection, selectionCount, count, currentIndex, select()
    property var model: null // FolderModel
    property bool moving: false

    property var names: []
    property string current: ""
    property bool all: false

    property Connections watcher: Connections {
        target: root.model
        function onAboutToReorder() {
            const v = root.view;
            root.moving = true;
            root.names = [];
            root.current = "";
            root.all = false;
            if (!v || (v.selectionCount === 0 && v.currentIndex < 0))
                return;
            // everything selected: everything again (files that arrive meanwhile too), without a name list as long as
            // the folder
            root.all = v.selectionCount > 1 && v.selectionCount === v.count;
            if (!root.all)
                root.names = root.model.namesOf(v.selection);
            if (v.currentIndex >= 0)
                root.current = root.model.namesOf([v.currentIndex])[0] || "";
        }
        function onReordered() {
            const v = root.view;
            if (v && (root.all || root.names.length > 0 || root.current !== "")) {
                if (root.all) {
                    v.selectAll();
                } else {
                    const rows = root.model.rowsOfNames(root.names);
                    v.clearSelection();
                    rows.forEach((r, k) => v.select(r, k === 0 ? Qt.NoModifier : Qt.ControlModifier));
                }
                v.currentIndex = root.current === "" ? -1 : root.model.indexOfName(root.current);
            }
            root.moving = false;
        }
    }
}
