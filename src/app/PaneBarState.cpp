#include "PaneBarState.h"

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

} // namespace erabu
