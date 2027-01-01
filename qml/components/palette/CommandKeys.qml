// CommandKeys: binds every command's keys, as Arke binds them from its command list (commands.rs, key map): the keys
// come from Commands (the user's or the defaults, Settings › Keyboard shortcuts), so a change there rebinds at once.
// The window gives what each command does:
//   CommandKeys { handlers: ({ refresh: { run: () => Picker.files.reload(), enabled: () => !Picker.archive.active } }) }
// A command without a handler has no keys bound and is left out of the palette (Commands.available).
import QtQuick
import HxErabu

Item {
    id: root
    // id -> { run: function, enabled: function (optional) } or a function
    property var handlers: ({})
    // the keys are not the commands' while a text field or a key recorder has them
    property bool suspended: false
    readonly property var ids: Object.keys(handlers)

    function runCommand(id) {
        const h = handlers[id];
        if (!h)
            return false;
        const enabled = typeof h === "function" || !h.enabled || h.enabled();
        if (!enabled)
            return false;
        (typeof h === "function" ? h : h.run)();
        return true;
    }

    Component.onCompleted: Commands.available = ids
    onIdsChanged: Commands.available = ids
    Connections {
        target: Commands
        function onTriggered(id) { root.runCommand(id); }
    }
    Repeater {
        model: root.ids
        // by the delegate's id: inside the Shortcut (not an Item) "parent" would be the delegate's parent
        delegate: Item {
            id: cmd
            required property string modelData
            readonly property var h: root.handlers[modelData]
            Shortcut {
                sequences: Commands.revision >= 0 ? Commands.bindings(cmd.modelData) : []
                enabled: !root.suspended && sequences.length > 0
                         && (typeof cmd.h === "function" || !cmd.h.enabled || cmd.h.enabled())
                context: Qt.WindowShortcut
                onActivated: Commands.run(cmd.modelData)
            }
        }
    }
}
