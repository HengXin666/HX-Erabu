// What letting go of a drag does (Arke crates/app/src/explorer/drop_policy.rs decide, the rules in its header): on a
// folder, no key moves on the same volume and copies across (DragDefault::Copy: always copies); Ctrl copies, Shift
// moves, Ctrl+Shift makes links; Alt or the right button asks with the drop menu, its first item what no key would
// do. A folder takes no drop into the folder the items are in already (except Ctrl: a copy beside them; Alt / right:
// the menu with a copy first and links, no move) nor into one of the dragged folders. On the trash: recycled, Shift
// deletes for good (after the usual question), Alt / right asks. On a program: opened with it, keys aside. Files
// that can only be copied (another program's, allowed = copy) are copied whatever the keys. Ported: folders, the
// trash and programs; the shelf, tags, favorites' insert marks, servers, phones, archives and Windows' shell drops are
// not (docs/arke-parity/menu-ops.md)
#pragma once

#include <QString>
#include <QStringList>

namespace erabu {

namespace drop {

enum class Target { Nothing, Folder, Trash, Program };
enum class Button { Left, Right, Touch };
enum class DragDefault { Explorer, Copy };
enum class Transfer { Move, Copy, Link };

struct Allowed
{
    bool copy = true, moves = true, links = true;
    bool has(Transfer t) const { return t == Transfer::Move ? moves : t == Transfer::Copy ? copy : links; }
};

struct Keys
{
    bool ctrl = false, shift = false, alt = false;
};

struct Input
{
    Target target = Target::Folder;
    Keys keys;
    Button button = Button::Left;
    DragDefault dragDefault = DragDefault::Explorer;
    Allowed allowed;
    bool sameVolume = true; // the items and the folder are on one volume
    bool here = false;      // the folder is where the items are already
    bool useful = true;     // a folder: not into one of the dragged folders; a program: not onto itself
    bool onDisk = true;     // the items are files on disk (a program can be given them, the trash take them)
};

enum class Op { Nothing, Transfer, Ask, Recycle, DeletePermanently, OpenWith };

struct Decision
{
    Op op = Op::Nothing;
    Transfer transfer = Transfer::Copy; // Op::Transfer
    // Op::Ask: what the menu offers, first its default ("move", "copy", "link", "recycle", "delete")
    QStringList offers;
    bool accepts = false;               // the place takes the drag (highlight, can drop)
    bool keysMatter = false;            // the drag card shows the keys hint
    QString label;                      // dnd.* key of the card's line: menu_move, menu_copy, menu_shortcut, will_ask, ...
};

Decision decide(const Input &in);
// the keys hint the card shows (dnd.keys / dnd.keys_delete)
QString keysHint(Target target);

} // namespace drop

} // namespace erabu
