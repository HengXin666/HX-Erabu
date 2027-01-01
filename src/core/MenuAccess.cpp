#include "MenuAccess.h"

#include "StandardMenu.h"

namespace erabu {

int accessPosition(QChar letter, const QString &label, const QString &skip, bool after)
{
    if (after || letter.isNull())
        return -1;
    const qsizetype holeAt = skip.isEmpty() ? -1 : label.indexOf(skip);
    const QChar low = letter.toLower();
    for (qsizetype i = 0; i < label.size(); ++i) {
        if (holeAt >= 0 && i >= holeAt && i < holeAt + skip.size())
            continue;
        if (label.at(i).toLower() == low)
            return int(i);
    }
    return -1;
}

void assignAccess(QList<MenuEntry> &entries, bool after)
{
    QList<QChar> taken;
    for (MenuEntry &e : entries) {
        if (e.separator)
            continue;
        if (e.actions) {
            for (MenuEntry &b : e.children) {
                if (!b.access.isNull())
                    b.accessAt = accessPosition(b.access, b.text, {}, after);
            }
            continue;
        }
        if (!e.children.isEmpty())
            assignAccess(e.children, after);
        if (e.access.isNull())
            continue;
        const QChar key = e.access.toLower();
        if (taken.contains(key)) {
            e.access = QChar();
            continue;
        }
        taken.append(key);
        e.access = e.access.toUpper();
        e.accessAt = accessPosition(e.access, e.text, {}, after);
    }
}

QString accessText(const MenuEntry &e)
{
    if (e.access.isNull() || e.accessAt >= 0)
        return e.text;
    return e.text + QLatin1Char('(') + e.access + QLatin1Char(')');
}

AccessHit accessHit(const QList<MenuEntry> &entries, int highlighted, QChar typed, bool shift)
{
    const QChar key = typed.toLower();
    QList<int> rows;
    QStringList buttons;
    for (int i = 0; i < entries.size(); ++i) {
        const MenuEntry &e = entries.at(i);
        if (e.separator)
            continue;
        if (e.actions) {
            for (const MenuEntry &b : e.children) {
                if (b.enabled && !b.access.isNull() && b.access.toLower() == key)
                    buttons.append(b.id);
            }
        } else if (e.enabled && !e.access.isNull() && e.access.toLower() == key) {
            rows.append(i);
        }
    }
    AccessHit hit;
    if (rows.isEmpty() && buttons.size() == 1) {
        hit.kind = AccessHit::Run;
        hit.id = buttons.constFirst();
    } else if (rows.size() == 1 && buttons.isEmpty()) {
        const MenuEntry &e = entries.at(rows.constFirst());
        hit.row = rows.constFirst();
        if (e.children.isEmpty()) {
            hit.kind = AccessHit::Run;
            hit.id = e.id;
        } else {
            hit.kind = AccessHit::Open;
        }
    } else if (!rows.isEmpty()) {
        hit.kind = AccessHit::Move;
        hit.row = rows.constFirst();
        for (int r : rows) {
            if (highlighted >= 0 && r > highlighted) {
                hit.row = r;
                break;
            }
        }
    }
    if (hit.kind == AccessHit::Run)
        hit.id = clickCommand(hit.id, shift);
    return hit;
}

QString clickCommand(const QString &id, bool shift)
{
    return shift && id == QLatin1String(action::Trash) ? QString::fromLatin1(action::Delete) : id;
}

} // namespace erabu
