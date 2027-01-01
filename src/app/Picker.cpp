#include "Picker.h"

#include "DesktopFiles.h"
#include "FolderCompare.h"
#include "IconTheme.h"

#include "PeerFolder.h"

#include <QDesktopServices>
#include <QMimeDatabase>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QStyleHints>
#include <QUrl>

#include <algorithm>

Q_LOGGING_CATEGORY(lcPicker, "hx.erabu.picker")

namespace erabu {

namespace {

Picker *s_instance = nullptr;

} // namespace

Picker::Picker(const QString &viewStoreFile, QObject *parent)
    : PickerHost(parent), m_open(&QDesktopServices::openUrl), m_store(viewStoreFile)
{
    m_theme = QSharedPointer<const IconTheme>::create(IconTheme::loadInstalled());
    // tag colors are kept with the window state (ViewStore "ui"), one set for both sides
    m_tagColors.fromJson(m_store.uiObject(QStringLiteral("tags")));
    connect(&m_tagColors, &TagColors::changed, this, [this] { m_store.setUiObject(QStringLiteral("tags"), m_tagColors.toJson()); });
    m_panes[0] = new Pane(0, this);
    m_panes[1] = new Pane(1, this);
    setupPane(m_panes[0]);
    setupPane(m_panes[1]);
    connect(m_panes[0]->files(), &FolderModel::showHiddenChanged, this, &Picker::showHiddenChanged);
    for (Pane *p : m_panes) {
        connect(p->files(), &FolderModel::settled, this, &Picker::refreshCompare);
        connect(p->files(), &FolderModel::listed, this, &Picker::refreshCompare);
        connect(p->files(), &FolderModel::folderChanged, this, &Picker::refreshCompare);
    }
    connect(&m_layout, &PanesController::splitChanged, this, &Picker::refreshCompare);
    // the comparison's marks as a column of each side's Details view
    connect(this, &Picker::compareChanged, this, [this] {
        for (Pane *p : m_panes)
            p->columns()->setComparing(m_comparing);
    });
    // each side lists the folder of the tab it shows; the side in use is "the folder" of the toolbar, menus, keys
    connect(&m_layout, &PanesController::sideFolderChanged, this, &Picker::show);
    connect(&m_layout, &PanesController::activeSideChanged, this, [this] {
        emit paneChanged();
        emit viewChanged();
        emit folderChanged();
    });
    // Back / Forward become possible or not without the folder changing (a tab reopened on the same folder)
    connect(&m_layout, &PanesController::folderChanged, this, &Picker::folderChanged);
    // the last tab closed: the window closes, as Arke's does by default (tabs.rs close_tab)
    connect(&m_layout, &PanesController::lastTabClosed, this, [this] {
        if (browsing())
            reject();
    });
    m_defaultApp = [apps = std::shared_ptr<MimeApps>()](const QString &mime) mutable {
        if (!apps)
            apps = std::make_shared<MimeApps>(MimeApps::fromEnvironment());
        else
            apps->refresh();
        return apps->defaultFor(mime);
    };
    // the other side's folder for the rows that put what they make there (解压到另一个窗格, menu/archive.rs
    // peer_on_disk): the side showing `folder` and the split's other side
    setPeerFolderLookup([this](const QString &folder) -> QString {
        if (!m_layout.split())
            return {};
        for (int s = 0; s < 2; ++s) {
            const Pane *p = m_panes[s];
            if (p->folder() == folder || (p->archive()->active() && p->archive()->contains(folder)))
                return m_panes[1 - s]->folder();
        }
        return {};
    });

    // kdeglobals is replaced by rename: watch its folder, then read "show hidden files" again
    m_configWatch.addPath(QFileInfo(kdeglobalsFile()).absolutePath());
    connect(&m_configWatch, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!active())
            setShowHidden(kdeShowHidden());
    });
}

Picker::~Picker()
{
    setPeerFolderLookup({}); // the lookup asks this window's sides
}

void Picker::setInstance(Picker *p)
{
    s_instance = p;
}

Picker *Picker::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void Picker::setWindow(QQuickWindow *window)
{
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = window;
    if (!m_window)
        return;
    m_window->installEventFilter(this);
    connect(m_window, &QQuickWindow::frameSwapped, this, [this] {
        if (!m_openClock.isValid())
            return;
        m_lastOpenMs = m_openClock.nsecsElapsed() / 1e6;
        m_openClock.invalidate();
        qCInfo(lcPicker) << "first frame" << m_lastOpenMs << "ms";
        emit shown(m_lastOpenMs);
    });
}

// As Arke: the side buttons go back / forward anywhere in the window, before any item can take them, and act on
// release; a release whose press this window did not see does nothing. The Browser Back / Forward keys do the same
// wherever the keyboard is
bool Picker::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_window)
        return false;
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseButtonRelease: {
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (button != Qt::BackButton && button != Qt::ForwardButton)
            return false;
        if (event->type() == QEvent::MouseButtonPress) {
            m_navPressed |= button;
        } else if (event->type() == QEvent::MouseButtonRelease && m_navPressed.testFlag(button)) {
            m_navPressed &= ~Qt::MouseButtons(button);
            button == Qt::BackButton ? back() : forward();
        }
        return true;
    }
    case QEvent::KeyPress:
        switch (static_cast<QKeyEvent *>(event)->key()) {
        case Qt::Key_Back:
            back();
            return true;
        case Qt::Key_Forward:
            forward();
            return true;
        default:
            return false;
        }
    default:
        return false;
    }
}

QString Picker::homePath() const
{
    return QDir::homePath();
}

bool Picker::systemDark() const
{
    return kdeDark();
}

bool kdeDark()
{
    // KDE's window background decides; Qt's colour scheme hint is unknown without the Plasma platform theme
    const QString bg = readKdeConfig(kdeglobalsFile(), QStringLiteral("Colors:Window"), QStringLiteral("BackgroundNormal"));
    const QStringList rgb = bg.split(QLatin1Char(','));
    if (rgb.size() >= 3)
        return 0.299 * rgb[0].toInt() + 0.587 * rgb[1].toInt() + 0.114 * rgb[2].toInt() < 128;
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

QString Picker::mode() const
{
    switch (m_req.mode) {
    case PickMode::Open: return QStringLiteral("open");
    case PickMode::Save: return QStringLiteral("save");
    case PickMode::SaveFiles: return QStringLiteral("saveFiles");
    }
    return QStringLiteral("open");
}

QString Picker::title() const
{
    if (!m_req.title.isEmpty())
        return m_req.title;
    if (m_req.mode != PickMode::Open)
        return tr("保存");
    return m_req.directory ? tr("选择文件夹") : tr("打开");
}

QString Picker::acceptLabel() const
{
    QString l = m_req.acceptLabel;
    l.remove(QLatin1Char('_')); // GTK mnemonics
    if (!l.isEmpty())
        return l;
    if (m_req.mode != PickMode::Open)
        return tr("保存");
    return m_req.directory ? tr("选择") : tr("打开");
}

QStringList Picker::filters() const
{
    QStringList out;
    for (const FileFilter &f : m_req.filters)
        out.append(f.name);
    return out;
}

void Picker::setCurrentFilter(int i)
{
    if (i == m_filter || i < -1 || i >= m_req.filters.size())
        return;
    m_filter = i;
    for (Pane *p : m_panes)
        p->files()->setTypeFilter(i >= 0 ? m_req.filters.at(i) : FileFilter{});
    if (m_req.mode == PickMode::Save && i >= 0) {
        // swap the typed name's extension for the new filter's, as KDE and GTK do
        const QString ext = m_req.filters.at(i).firstExtension();
        const QFileInfo fi(m_name);
        if (!ext.isEmpty() && !fi.suffix().isEmpty())
            setCurrentName(fi.completeBaseName() + QLatin1Char('.') + ext);
    }
    emit currentFilterChanged();
}

QVariantList Picker::choices() const
{
    QVariantList out;
    for (const Choice &c : m_choices) {
        QVariantList opts;
        for (const auto &[id, label] : c.options)
            opts.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("label"), label}});
        out.append(QVariantMap{{QStringLiteral("id"), c.id},
                               {QStringLiteral("label"), c.label},
                               {QStringLiteral("options"), opts},
                               {QStringLiteral("selected"), c.selected},
                               {QStringLiteral("checkbox"), c.isCheckbox()}});
    }
    return out;
}

void Picker::setChoice(const QString &id, const QString &value)
{
    for (Choice &c : m_choices) {
        if (c.id == id && c.selected != value) {
            c.selected = value;
            emit choicesChanged();
        }
    }
}

void Picker::setCurrentName(const QString &n)
{
    if (n == m_name)
        return;
    m_name = n;
    emit currentNameChanged();
}

void Picker::setView(const QString &v)
{
    FolderView view = pane()->viewSettings();
    if (v == view.view)
        return;
    view.view = v;
    m_store.setFolderView(folder(), view);
    pane()->setViewSettings(view);
    emit viewChanged();
}

void Picker::showIcons(int size)
{
    size = std::clamp(size, 48, 256);
    FolderView view = pane()->viewSettings();
    if (view.view == QLatin1String("grid") && view.icon == size)
        return;
    view.view = QStringLiteral("grid");
    view.icon = size;
    m_store.setFolderView(folder(), view);
    pane()->setViewSettings(view);
    emit viewChanged();
}

void Picker::setShowHidden(bool on)
{
    for (Pane *p : m_panes)
        p->files()->setShowHidden(on);
}

void Picker::setArchivesAsFolders(bool on)
{
    if (on == archivesAsFolders())
        return;
    m_store.setPref(QStringLiteral("archivesAsFolders"), on);
    m_store.save();
    emit archivesAsFoldersChanged();
}

bool Picker::opensHere(const QString &archive) const
{
    if (archivesAsFolders() || !m_defaultApp)
        return true;
    const QString mime = QMimeDatabase().mimeTypeForFile(archive).name();
    const std::optional<DesktopApp> app = m_defaultApp(mime);
    return !app || app->id == QLatin1String("hx-erabu.desktop") || app->mimeTypes.contains(QLatin1String("inode/directory"));
}

void Picker::sortBy(const QString &key, bool ascending)
{
    FolderView view = pane()->viewSettings();
    pane()->files()->sortBy(key, ascending);
    view.sort = key;
    view.ascending = ascending;
    m_store.setFolderView(folder(), view);
    pane()->setViewSettings(view);
}

void Picker::setupPane(Pane *p)
{
    p->files()->setIconTheme(m_theme);
    p->archive()->setIconTheme(m_theme);
    p->archive()->setOpener([this](const QUrl &url) { return m_open && m_open(url); });
    p->archive()->setEntersHere([this](const QString &archive) { return browsing() && opensHere(archive); });
    // a folder asked for from inside an archive of this side: this side comes in use and goes there
    connect(p->archive(), &ArchiveBrowser::navigateRequested, this, [this, p](const QString &path) {
        m_layout.activateSide(p->side());
        navigate(path);
    });
    p->files()->setShowHidden(kdeShowHidden());
    p->files()->setTagColors(&m_tagColors);
    // each side its own Details columns (Arke: each Explorer its own), the app-wide ones to begin with
    p->columns()->fromJson(m_store.uiObject(QStringLiteral("columns")));
    // folder_view.rs:506-525: a change to the columns in a folder gives the folder columns of its own
    connect(p->columns(), &ListColumns::edited, this, [this, p] {
        const QString f = p->folder();
        if (p->applyingColumns() || f.isEmpty() || f.startsWith(QLatin1String("recent:")))
            return;
        p->viewSettings().columns = p->columns()->toJson();
        m_store.setFolderView(f, p->viewSettings());
    });
    // a zip's own columns after the others (prefs.rs Col::OF_ZIP)
    connect(p->archive(), &ArchiveBrowser::activeChanged, this, [p] { p->columns()->setArchive(p->archive()->active()); });
    connect(p->files(), &FolderModel::folderChanged, this, [this, p] {
        if (p == pane())
            emit folderChanged();
    });
}

bool Picker::openBeside(const QStringList &paths)
{
    QStringList folders;
    for (const QString &p : paths)
        if (QFileInfo(p).isDir())
            folders.append(QFileInfo(p).absoluteFilePath());
    if (folders.isEmpty() || folders.size() > 2)
        return false;
    m_layout.openBeside(folders);
    return true;
}

void Picker::toggleCompare()
{
    if (m_comparing) {
        endCompare();
        return;
    }
    if (!m_layout.split() || m_panes[0]->folder().isEmpty() || m_panes[1]->folder().isEmpty())
        return;
    m_comparing = true;
    m_compareFolders[0] = m_panes[0]->folder();
    m_compareFolders[1] = m_panes[1]->folder();
    refreshCompare();
}

void Picker::endCompare()
{
    if (!m_comparing)
        return;
    m_comparing = false;
    m_panes[0]->files()->setMarks({});
    m_panes[1]->files()->setMarks({});
    emit compareChanged();
}

void Picker::refreshCompare()
{
    if (!m_comparing)
        return;
    // going elsewhere on either side, or back to one side, ends it (the test in Arke's tabs.rs)
    if (!m_layout.split() || m_panes[0]->folder() != m_compareFolders[0] || m_panes[1]->folder() != m_compareFolders[1]) {
        endCompare();
        return;
    }
    QList<compare::Item> rows[2];
    for (int s = 0; s < 2; ++s) {
        const FolderModel *m = m_panes[s]->files();
        for (int i = 0; i < m->rowCount(); ++i) {
            const QModelIndex ix = m->index(i);
            const QDateTime t = m->data(ix, FolderModel::ModifiedRole).toDateTime();
            rows[s].append({m->data(ix, FolderModel::NameRole).toString(), m->data(ix, FolderModel::IsDirRole).toBool(),
                            m->data(ix, FolderModel::SizeRole).toLongLong(), t.isValid() ? t.toMSecsSinceEpoch() : -1});
        }
    }
    const compare::Result r = compare::compare(rows[0], rows[1]);
    m_panes[0]->files()->setMarks(r.left);
    m_panes[1]->files()->setMarks(r.right);
    emit compareChanged();
}

QVariantList Picker::compareCounts() const
{
    return {m_comparing ? m_panes[0]->files()->markCount() : 0, m_comparing ? m_panes[1]->files()->markCount() : 0};
}

void Picker::setGrouped(bool on)
{
    Pane *p = pane();
    if (on == p->grouped())
        return;
    p->viewSettings().grouped = on;
    p->files()->setGrouped(on);
    if (!p->folder().isEmpty() && !p->folder().startsWith(QLatin1String("recent:")))
        m_store.setFolderView(p->folder(), p->viewSettings());
    emit p->viewChanged();
    emit viewChanged();
}

void Picker::applyColumns(Pane *p)
{
    // folder_view.rs: the folder's own columns, else the app-wide ones
    p->setApplyingColumns(true);
    p->columns()->fromJson(p->viewSettings().columns.isEmpty() ? m_store.uiObject(QStringLiteral("columns")) : p->viewSettings().columns);
    p->setApplyingColumns(false);
}

} // namespace erabu
