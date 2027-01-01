#include "PaneBarState.h"

#include <algorithm>

namespace erabu {

QStringList selectionOrder(bool peer, int count)
{
    if (peer)
        return {QStringLiteral("newFolder"), QStringLiteral("moveToPeer"), QStringLiteral("copyToPeer"), QStringLiteral("delete")};
    if (count == 1)
        return {QStringLiteral("newFolder"), QStringLiteral("open"), QStringLiteral("rename"), QStringLiteral("cut"),
                QStringLiteral("copy"), QStringLiteral("delete")};
    return {QStringLiteral("newFolder"), QStringLiteral("open"), QStringLiteral("cut"), QStringLiteral("copy"),
            QStringLiteral("delete")};
}

PaneBarState::PaneBarState(QObject *parent)
    : QObject(parent)
{
}

bool PaneBarState::canUp() const
{
    // a folder above; Erabu has no Home page above a drive's root (navigation.rs:971)
    return m_folder.startsWith(QLatin1Char('/')) && m_folder != QLatin1String("/");
}

bool PaneBarState::canRefresh() const
{
    return !m_folder.isEmpty();
}

bool PaneBarState::listsFolder() const
{
    // a folder's own items: not searched (context_bar.rs:251), not the recent files (no folder to make things in)
    return m_folder.startsWith(QLatin1Char('/')) && !m_searching;
}

bool PaneBarState::showPaste() const
{
    // context_bar.rs:245: a folder listed that takes what is on the clipboard; an archive that cannot change takes none
    return listsFolder() && !m_inArchive && m_clipboard;
}

bool PaneBarState::showNewFolder() const
{
    // context_bar.rs:259 `can_new_folder`
    return listsFolder() && !m_inArchive;
}

QStringList PaneBarState::actions() const
{
    if (m_searching || m_selection == 0) {
        QStringList out;
        if (showPaste())
            out.append(QStringLiteral("paste"));
        if (showNewFolder())
            out.append(QStringLiteral("newFolder"));
        return out;
    }
    QStringList out;
    const bool canNew = showNewFolder();
    for (const QString &act : selectionOrder(m_peer, m_selection)) {
        if (act == QLatin1String("newFolder") && !canNew)
            continue;
        // items of an archive that cannot change: only what leaves them alone (context_bar.rs:582-590)
        if (m_inArchive && act != QLatin1String("open") && act != QLatin1String("copy") && act != QLatin1String("copyToPeer"))
            continue;
        out.append(act);
    }
    return out;
}

qreal PaneBarState::pathBarWidth(qreal row)
{
    return std::clamp(row * 0.4, 240.0, 520.0);
}

PaneBarState::Fold PaneBarState::fold() const
{
    // fold.rs:18-38: in the room beside the path bar's share, Sort moves into "⋯" first, then the selection's buttons
    // one at a time in hide_order (the least used first, Delete last); with nothing selected Paste and New folder
    // never fold, and "⋯" sits among the view tools. Erabu has no view switcher (step 2) or split tools (step 4)
    Fold f;
    f.shown = actions();
    if (m_rowWidth <= 0)
        return f; // not laid out yet
    const qreal room = m_rowWidth - pathBarWidth(m_rowWidth) - m_fixedWidth - m_extrasWidth;
    const qreal button = m_buttonWidth + m_gap;
    auto needs = [&](qsizetype n, bool sort, bool more) {
        return n * button + (sort ? m_sortWidth + m_gap : 0) + (more ? button : 0);
    };
    if (needs(f.shown.size(), true, false) <= room)
        return f;
    f.sortFolded = true;
    f.more = true;
    if (m_selection > 0 && !m_searching) {
        // `actions()` already lists the selection's buttons in hide_order
        while (!f.shown.isEmpty() && needs(f.shown.size(), false, true) > room)
            f.shown.removeFirst();
    }
    // with all of that folded the path bar gives up its share (fold.rs:29 step 6): the layout lets it shrink, down to
    // its least width; a pane narrower still (a split window) folds what is left, Paste and New folder too, rather
    // than push the view tools past the pane's edge
    if (m_pathMinWidth >= 0) {
        qreal least = m_rowWidth - m_pathMinWidth - m_fixedWidth - m_extrasWidth;
        if (m_extrasWidth > 0 && needs(f.shown.size(), false, true) > least) {
            f.extras = true; // the app's own buttons behind their "⋯"
            least = m_rowWidth - m_pathMinWidth - m_fixedWidth - button;
        }
        while (!f.shown.isEmpty() && needs(f.shown.size(), false, true) > least)
            f.shown.removeFirst();
    }
    return f;
}

QString PaneBarState::nextRegion(const QString &now, bool forward, bool sidebarShown)
{
    static const QStringList order{QStringLiteral("list"), QStringLiteral("sidebar"), QStringLiteral("pathBar"),
                                   QStringLiteral("toolbar"), QStringLiteral("search")};
    qsizetype at = std::max<qsizetype>(0, order.indexOf(now));
    for (qsizetype i = 0; i < order.size(); ++i) {
        at = (at + (forward ? 1 : order.size() - 1)) % order.size();
        if (order.at(at) != QLatin1String("sidebar") || sidebarShown)
            return order.at(at);
    }
    return order.constFirst();
}

} // namespace erabu
