// One side of the window as it is listed: its folder (FolderModel), the archive it may be inside (ArchiveBrowser) and
// the view settings of that folder. The window has two, left and right (Picker.paneAt(0 / 1)); each lists the folder
// of the tab its side shows (PanesController), so the two sides keep their own listing, selection and scroll, as
// Arke's two Explorers do (crates/app/src/workspace/sides.rs). Which tab and where Back goes is PanesController's.
#pragma once

#include "ArchiveBrowser.h"
#include "FolderModel.h"
#include "ListColumns.h"
#include "ViewStore.h"

#include <QObject>
#include <QQmlEngine>

namespace erabu {

class Pane : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Picker.paneAt(side)")
    Q_PROPERTY(int side READ side CONSTANT)
    Q_PROPERTY(erabu::FolderModel *files READ files CONSTANT)
    Q_PROPERTY(erabu::ArchiveBrowser *archive READ archive CONSTANT)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QString view READ view NOTIFY viewChanged)
    Q_PROPERTY(int iconSize READ iconSize NOTIFY viewChanged)
    // this side's Details columns (DetailsView.columnSet) and grouping, each side its own
    Q_PROPERTY(erabu::ListColumns *columns READ columns CONSTANT)
    Q_PROPERTY(bool grouped READ grouped NOTIFY viewChanged)

public:
    explicit Pane(int side, QObject *parent = nullptr)
        : QObject(parent), m_side(side)
    {
        connect(&m_files, &FolderModel::folderChanged, this, &Pane::folderChanged);
    }

    int side() const { return m_side; }
    FolderModel *files() { return &m_files; }
    ArchiveBrowser *archive() { return &m_archive; }
    ListColumns *columns() { return &m_columns; }
    bool grouped() const { return m_view.grouped; }
    // true while the folder's own columns are put in (not the user's edit)
    bool applyingColumns() const { return m_applyingColumns; }
    void setApplyingColumns(bool on) { m_applyingColumns = on; }
    QString folder() const { return m_files.folder(); }
    QString view() const { return m_view.view; }
    int iconSize() const { return m_view.icon; }
    FolderView &viewSettings() { return m_view; }
    void setViewSettings(const FolderView &v)
    {
        m_view = v;
        emit viewChanged();
    }
    // nothing listed: no folder, no archive, no watcher (a hidden window, a side closed)
    void clear()
    {
        m_archive.leave();
        m_files.setFolder({});
        m_files.setFilterText({});
    }

signals:
    void folderChanged();
    void viewChanged();

private:
    int m_side;
    FolderModel m_files;
    ArchiveBrowser m_archive{&m_files}; // browsing only: folders inside archives
    FolderView m_view;
    ListColumns m_columns;
    bool m_applyingColumns = false;
};

} // namespace erabu
