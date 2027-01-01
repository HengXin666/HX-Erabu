#include "DropPolicy.h"

#include <QCoreApplication>

namespace erabu::drop {

namespace {

QString name(Transfer t)
{
    return t == Transfer::Move ? QStringLiteral("move") : t == Transfer::Copy ? QStringLiteral("copy") : QStringLiteral("link");
}

QString labelOf(Transfer t)
{
    return t == Transfer::Move ? QStringLiteral("menu_move") : t == Transfer::Copy ? QStringLiteral("menu_copy") : QStringLiteral("menu_shortcut");
}

// what the program lets be done, else a copy (drop_policy.rs Allowed::pick)
Transfer pick(const Allowed &a, Transfer wanted)
{
    return a.has(wanted) ? wanted : Transfer::Copy;
}

Decision folder(const Input &in)
{
    Decision d;
    const bool ask = in.keys.alt || in.button == Button::Right;
    const bool onlyCopy = !in.allowed.moves && !in.allowed.links;
    if (!in.useful)
        return d;
    if (in.here) {
        // the folder the items are in: the menu offers a copy first and links, no move; Ctrl makes a copy beside
        // them; anything else does nothing
        if (ask) {
            d.op = Op::Ask;
            d.offers << QStringLiteral("copy");
            if (in.allowed.links)
                d.offers << QStringLiteral("link");
            d.accepts = true;
            d.label = QStringLiteral("will_ask");
            d.keysMatter = true;
            return d;
        }
        if (in.keys.ctrl && !in.keys.shift && in.allowed.copy) {
            d.op = Op::Transfer;
            d.transfer = Transfer::Copy;
            d.accepts = true;
            d.label = labelOf(Transfer::Copy);
            d.keysMatter = true;
        }
        return d;
    }
    const Transfer plain = in.dragDefault == DragDefault::Copy || !in.sameVolume ? Transfer::Copy : Transfer::Move;
    const Transfer byKeys = in.keys.ctrl && in.keys.shift ? Transfer::Link
                          : in.keys.ctrl                  ? Transfer::Copy
                          : in.keys.shift                 ? Transfer::Move
                                                          : plain;
    d.accepts = true;
    d.keysMatter = !onlyCopy;
    if (ask) {
        d.op = Op::Ask;
        const Transfer first = pick(in.allowed, plain);
        d.offers << name(first);
        for (Transfer t : {Transfer::Move, Transfer::Copy, Transfer::Link}) {
            if (t != first && in.allowed.has(t))
                d.offers << name(t);
        }
        d.label = QStringLiteral("will_ask");
        d.keysMatter = true;
        return d;
    }
    d.op = Op::Transfer;
    d.transfer = onlyCopy ? Transfer::Copy : pick(in.allowed, byKeys);
    d.label = labelOf(d.transfer);
    return d;
}

} // namespace

Decision decide(const Input &in)
{
    Decision d;
    switch (in.target) {
    case Target::Nothing:
        d.label = QStringLiteral("no_target");
        return d;
    case Target::Folder:
        return folder(in);
    case Target::Trash: {
        // only what is on disk and may be moved (a recycle is a move)
        if (!in.onDisk || !in.allowed.moves)
            return d;
        const bool ask = in.keys.alt || in.button == Button::Right;
        d.accepts = true;
        d.keysMatter = true;
        if (ask) {
            d.op = Op::Ask;
            d.offers = in.keys.shift ? QStringList{QStringLiteral("delete"), QStringLiteral("recycle")}
                                     : QStringList{QStringLiteral("recycle"), QStringLiteral("delete")};
            d.label = QStringLiteral("will_ask");
        } else if (in.keys.shift) {
            d.op = Op::DeletePermanently;
            d.label = QStringLiteral("purge");
        } else {
            d.op = Op::Recycle;
            d.label = QStringLiteral("recycle");
        }
        return d;
    }
    case Target::Program:
        if (!in.onDisk || !in.useful)
            return d;
        d.op = Op::OpenWith;
        d.accepts = true;
        d.label = QStringLiteral("open_with");
        return d;
    }
    return d;
}

QString keysHint(Target target)
{
    return target == Target::Trash ? QCoreApplication::translate("drop", "Shift 永久删除 · Alt 选择")
                                   : QCoreApplication::translate("drop", "Ctrl 复制 · Shift 移动 · Alt 选择");
}

} // namespace erabu::drop
