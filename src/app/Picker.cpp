#include "Picker.h"

#include "DesktopFiles.h"
#include "IconTheme.h"
#include "Mounts.h"

#include <QDBusConnection>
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

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>

Q_LOGGING_CATEGORY(lcPicker, "hx.erabu.picker")

namespace erabu {

namespace {

Picker *s_instance = nullptr;

QVariantMap placeItem(const QString &label, const QString &path, const QString &icon, const QString &kind)
{
    return {{QStringLiteral("label"), label}, {QStringLiteral("path"), path}, {QStringLiteral("icon"), icon},
            {QStringLiteral("kind"), kind}};
}

} // namespace

Picker::Picker(const QString &viewStoreFile, QObject *parent)
    : PickerHost(parent), m_open(&QDesktopServices::openUrl), m_store(viewStoreFile)
{
    m_theme = QSharedPointer<const IconTheme>::create(IconTheme::loadInstalled());
    m_files.setIconTheme(m_theme);
    // tag colors and the Details columns are kept with the window state (ViewStore "ui")
    m_tagColors.fromJson(m_store.uiObject(QStringLiteral("tags")));
    m_files.setTagColors(&m_tagColors);
    connect(&m_tagColors, &TagColors::changed, this, [this] { m_store.setUiObject(QStringLiteral("tags"), m_tagColors.toJson()); });
    m_columns.fromJson(m_store.uiObject(QStringLiteral("columns")));
    // folder_view.rs:506-525: a change to the columns in a folder gives the folder columns of its own
    connect(&m_columns, &ListColumns::edited, this, [this] {
        if (m_applyingColumns || folder().isEmpty() || folder().startsWith(QLatin1String("recent:")))
            return;
        m_view.columns = m_columns.toJson();
        m_store.setFolderView(folder(), m_view);
    });
    m_archive.setIconTheme(m_theme);
    m_archive.setOpener([this](const QUrl &url) { return m_open && m_open(url); });
    m_archive.setEntersHere([this](const QString &archive) { return browsing() && opensHere(archive); });
    connect(&m_archive, &ArchiveBrowser::navigateRequested, this, &Picker::navigate);
    // a zip's own columns after the others (prefs.rs Col::OF_ZIP)
    connect(&m_archive, &ArchiveBrowser::activeChanged, this, [this] { m_columns.setArchive(m_archive.active()); });
    m_defaultApp = [apps = std::shared_ptr<MimeApps>()](const QString &mime) mutable {
        if (!apps)
            apps = std::make_shared<MimeApps>(MimeApps::fromEnvironment());
        else
            apps->refresh();
        return apps->defaultFor(mime);
    };
    m_files.setShowHidden(kdeShowHidden());
    connect(&m_files, &FolderModel::folderChanged, this, &Picker::folderChanged);
    connect(&m_files, &FolderModel::showHiddenChanged, this, &Picker::showHiddenChanged);

    // kdeglobals and GTK's bookmarks are replaced by rename: watch their folders, then re-add the files
    m_configWatch.addPath(QFileInfo(kdeglobalsFile()).absolutePath());
    m_configWatch.addPath(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/gtk-3.0"));
    connect(&m_configWatch, &QFileSystemWatcher::directoryChanged, this, [this] {
        loadPlaces();
        if (!active())
            m_files.setShowHidden(kdeShowHidden());
    });
    loadPlaces();

    // a share gvfs mounts or unmounts changes no mount table: list again on each signal of gvfs's MountTracker,
    // as Arke does (crates/platform/src/linux/gvfs_devices.rs:323 `watch`, any signal of the interface, from any
    // sender and path). Event-only; with no session bus, or no gvfs on it, nothing ever arrives
    QDBusConnection::sessionBus().connect(QString(), QString(), QStringLiteral("org.gtk.vfs.MountTracker"), QString(),
                                          this, SLOT(gvfsMountsChanged()));

    m_mountsFd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (m_mountsFd >= 0) {
        m_mounts = new QSocketNotifier(m_mountsFd, QSocketNotifier::Exception, this);
        connect(m_mounts, &QSocketNotifier::activated, this, [this] {
            ::lseek(m_mountsFd, 0, SEEK_SET);
            char buf[4096];
            while (::read(m_mountsFd, buf, sizeof buf) > 0) {
            }
            loadDevices();
        });
    }
    loadDevices();
}

Picker::~Picker()
{
    if (m_mountsFd >= 0)
        ::close(m_mountsFd);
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

// Arke's favorites on Linux: the tiles are the user's own folders that exist (Desktop, Downloads, Documents,
// Pictures, Music, Videos; Arke settings/favorites.rs:13 `tiles`, platform/linux/shell.rs:94 `folder_places`),
// named as Arke names them (crates/app/locales/browse.yml place.*); the list under them takes the folders bookmarked
// in the file managers: GTK's bookmarks as Arke reads them (platform/linux/bookmarks.rs); Arke reads no KDE places
// file, so Dolphin's user-places.xbel is not listed
void Picker::loadPlaces()
{
    struct Known { QStandardPaths::StandardLocation loc; const char *label; const char *icon; };
    static const Known known[] = {
        {QStandardPaths::DesktopLocation, QT_TR_NOOP("桌面"), "monitor"},
        {QStandardPaths::DownloadLocation, QT_TR_NOOP("下载"), "download"},
        {QStandardPaths::DocumentsLocation, QT_TR_NOOP("文档"), "file-text"},
        {QStandardPaths::PicturesLocation, QT_TR_NOOP("图片"), "image"},
        {QStandardPaths::MusicLocation, QT_TR_NOOP("音乐"), "file-music"},
        {QStandardPaths::MoviesLocation, QT_TR_NOOP("视频"), "film"},
    };
    const QString home = QDir::homePath();
    QVariantList tiles;
    QStringList taken;
    for (const Known &k : known) {
        const QString p = QStandardPaths::writableLocation(k.loc);
        // a fresh account without xdg-user-dirs may have none; the home folder itself is never a tile
        if (p.isEmpty() || p == home || !QFileInfo(p).isDir() || taken.contains(p))
            continue;
        taken.append(p);
        tiles.append(placeItem(tr(k.label), p, QString::fromLatin1(k.icon), QStringLiteral("favorite")));
    }
    QVariantList rows;
    const auto addRow = [&](const QString &path, const QString &label, const QString &icon) {
        if (path.isEmpty() || taken.contains(path))
            return;
        taken.append(path);
        const QString name = label.isEmpty() ? (path == QLatin1String("/") ? path : path.section(QLatin1Char('/'), -1)) : label;
        rows.append(placeItem(name, path, icon, QStringLiteral("favorite")));
    };
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    for (const QString &p : readGtkBookmarks(config, home))
        addRow(p, QString(), QStringLiteral("folder"));
    if (tiles != m_favorites || rows != m_favoriteRows) {
        m_favorites = tiles;
        m_favoriteRows = rows;
        emit placesChanged();
    }
}

// This PC and Network as Arke lists them on Linux (app/src/platform/linux/shell.rs:134 `drive_places`, :170
// `share_places`; workspace/sidebar/tree.rs:1487 `in_this_pc`, :1503 `in_network_section`): This PC is the home
// folder named after itself, then the local drives with the root first as "文件系统"; Network has the network mounts
// named by their source and the SMB shares gvfs mounted as "<share> on <server>". A drive row carries its free space.
// Every local drive draws as a disk until UDisks tells removable ones apart (table A15, queued)
void Picker::loadDevices()
{
    const QString home = QDir::homePath();
    QVariantList pc;
    pc.append(placeItem(home == QLatin1String("/") ? tr("用户文件夹") : home.section(QLatin1Char('/'), -1), home,
                        QStringLiteral("house"), QStringLiteral("profile")));
    QVariantList net;
    for (const Drive &d : currentDrives(home)) {
        if (d.remote) {
            net.append(placeItem(d.label, d.path, QStringLiteral("server"), QStringLiteral("drive")));
            continue;
        }
        QVariantMap row = placeItem(d.root ? tr("文件系统") : (d.label.isEmpty() ? tr("本地磁盘") : d.label), d.path,
                                    QStringLiteral("hard-drive"), QStringLiteral("drive"));
        // free space as Arke words it (core/format.rs:69 `format_size_base`, workspace/sidebar/tree.rs:1323)
        if (d.total > 0) {
            row.insert(QStringLiteral("freeText"), formatSize(d.free));
            row.insert(QStringLiteral("used"), 1.0 - double(d.free) / double(d.total));
        }
        pc.append(row);
    }
    for (const Share &s : gvfsShares(gvfsRoot()))
        net.append(placeItem(tr("%1 上的 %2").arg(s.server, s.share), s.folder, QStringLiteral("network"), QStringLiteral("share")));
    if (pc != m_thisPc || net != m_network) {
        m_thisPc = pc;
        m_network = net;
        emit devicesChanged();
    }
}

void Picker::gvfsMountsChanged()
{
    loadDevices();
}

void Picker::toggleSection(const QString &section)
{
    m_store.setSectionCollapsed(section, !m_store.collapsedSections().contains(section));
    m_store.save();
    emit collapsedSectionsChanged();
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
    m_files.setTypeFilter(i >= 0 ? m_req.filters.at(i) : FileFilter{});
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
    if (v == m_view.view)
        return;
    m_view.view = v;
    m_store.setFolderView(folder(), m_view);
    emit viewChanged();
}

void Picker::showIcons(int size)
{
    size = std::clamp(size, 48, 256);
    if (m_view.view == QLatin1String("grid") && m_view.icon == size)
        return;
    m_view.view = QStringLiteral("grid");
    m_view.icon = size;
    m_store.setFolderView(folder(), m_view);
    emit viewChanged();
}

void Picker::setShowHidden(bool on)
{
    m_files.setShowHidden(on);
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
    m_files.sortBy(key, ascending);
    m_view.sort = key;
    m_view.ascending = ascending;
    m_store.setFolderView(folder(), m_view);
}

void Picker::setGrouped(bool on)
{
    if (on == m_view.grouped)
        return;
    m_view.grouped = on;
    m_files.setGrouped(on);
    m_store.setFolderView(folder(), m_view);
    emit viewChanged();
}

void Picker::applyColumns()
{
    // folder_view.rs: the folder's own columns, else the app-wide ones
    m_applyingColumns = true;
    m_columns.fromJson(m_view.columns.isEmpty() ? m_store.uiObject(QStringLiteral("columns")) : m_view.columns);
    m_applyingColumns = false;
}

} // namespace erabu
