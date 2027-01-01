// Which buttons the pane row shows and whether they can be pressed, as Arke's explorer/view/context_bar.rs decides
// (docs/arke-parity/pathbar-toolbar.md, section T): with nothing selected Paste (files on the clipboard) and New
// folder (a folder of its own listed, not searched, not an archive that cannot change), with a selection its
// buttons in hide_order (context_bar.rs:1206); Up where there is a folder above (navigation.rs:971). The view
// (qml/components/toolbar/PaneRow.qml) binds the inputs and draws what `actions` lists
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QStringList>

namespace erabu {

// context_bar.rs:1206 `hide_order`: the selection's buttons, the first to fold into "⋯" first
QStringList selectionOrder(bool peer, int count);

class PaneBarState : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString folder MEMBER m_folder NOTIFY changed)
    Q_PROPERTY(int selectionCount MEMBER m_selection NOTIFY changed)
    Q_PROPERTY(bool searching MEMBER m_searching NOTIFY changed)        // subfolder results shown
    Q_PROPERTY(bool inArchive MEMBER m_inArchive NOTIFY changed)        // browsing inside an archive (read only here)
    Q_PROPERTY(bool clipboardHasFiles MEMBER m_clipboard NOTIFY changed)
    Q_PROPERTY(bool peer MEMBER m_peer NOTIFY changed)                  // split view, the other side on another folder
    Q_PROPERTY(bool canUp READ canUp NOTIFY changed)
    Q_PROPERTY(bool canRefresh READ canRefresh NOTIFY changed)
    Q_PROPERTY(bool showPaste READ showPaste NOTIFY changed)
    Q_PROPERTY(bool showNewFolder READ showNewFolder NOTIFY changed)
    Q_PROPERTY(QStringList actions READ actions NOTIFY changed)         // the row's buttons, in the order drawn

public:
    explicit PaneBarState(QObject *parent = nullptr);

    bool canUp() const;
    bool canRefresh() const;
    bool showPaste() const;
    bool showNewFolder() const;
    QStringList actions() const;

signals:
    void changed();

private:
    bool listsFolder() const;

    QString m_folder;
    int m_selection = 0;
    bool m_searching = false;
    bool m_inArchive = false;
    bool m_clipboard = false;
    bool m_peer = false;
};

} // namespace erabu
