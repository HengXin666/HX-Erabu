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
    // how the row gives way (explorer/fold.rs): the row's width, what never folds (Up, the divider, the view options,
    // the preview and split toggles, the app's own buttons, margins), one button and the Sort button as drawn
    Q_PROPERTY(qreal rowWidth MEMBER m_rowWidth NOTIFY changed)
    Q_PROPERTY(qreal fixedWidth MEMBER m_fixedWidth NOTIFY changed)
    Q_PROPERTY(qreal buttonWidth MEMBER m_buttonWidth NOTIFY changed)
    Q_PROPERTY(qreal sortWidth MEMBER m_sortWidth NOTIFY changed)
    Q_PROPERTY(qreal gap MEMBER m_gap NOTIFY changed)
    // the least the path box takes (its slot's minimum); set, the folder's buttons fold too when even that leaves no room
    Q_PROPERTY(qreal pathMinWidth MEMBER m_pathMinWidth NOTIFY changed)
    // the app's own buttons (PaneExtras, the split tools): with the path box at its least and still no room they go
    // behind a "⋯" of their own (extrasFolded) before Paste and New folder do
    Q_PROPERTY(qreal extrasWidth MEMBER m_extrasWidth NOTIFY changed)
    Q_PROPERTY(bool extrasFolded READ extrasFolded NOTIFY changed)
    Q_PROPERTY(QStringList shownActions READ shownActions NOTIFY changed) // `actions` less those folded into "⋯"
    Q_PROPERTY(bool sortFolded READ sortFolded NOTIFY changed)
    Q_PROPERTY(bool moreShown READ moreShown NOTIFY changed)

public:
    explicit PaneBarState(QObject *parent = nullptr);

    bool canUp() const;
    bool canRefresh() const;
    bool showPaste() const;
    bool showNewFolder() const;
    QStringList actions() const;
    QStringList shownActions() const { return fold().shown; }
    bool sortFolded() const { return fold().sortFolded; }
    bool moreShown() const { return fold().more; }
    bool extrasFolded() const { return fold().extras; }

    // fold.rs:41-55 `path_bar_width`: the share of the row the path bar keeps, 40 % between 240 and 520
    static qreal pathBarWidth(qreal row);

    // F6 / Shift+F6 (workspace/sidebar_keys.rs:569 `step_region`, Region::ORDER at :1095): the part of the window the
    // keyboard goes to from `now` ("list" | "sidebar" | "pathBar" | "toolbar" | "search"), skipping the sidebar when
    // it is hidden; Erabu has no tag corner or error toast to stop at
    Q_INVOKABLE static QString nextRegion(const QString &now, bool forward, bool sidebarShown);

signals:
    void changed();

private:
    struct Fold
    {
        QStringList shown;
        bool sortFolded = false;
        bool more = false;
        bool extras = false;
    };
    bool listsFolder() const;
    Fold fold() const;

    QString m_folder;
    int m_selection = 0;
    bool m_searching = false;
    bool m_inArchive = false;
    bool m_clipboard = false;
    bool m_peer = false;
    qreal m_rowWidth = 0;
    qreal m_fixedWidth = 0;
    qreal m_buttonWidth = 32;
    qreal m_sortWidth = 46;
    qreal m_gap = 4;
    qreal m_pathMinWidth = -1; // unset
    qreal m_extrasWidth = 0;
};

} // namespace erabu
