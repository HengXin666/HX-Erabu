#include "Picker.h"

#include "DesktopFiles.h"
#include "IconTheme.h"
#include "Mounts.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QGuiApplication>
#include <QLocale>
#include <QLoggingCategory>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QStyleHints>
#include <QUrl>

#include <fcntl.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcPicker, "hx.erabu.picker")

namespace erabu {

namespace {

Picker *s_instance = nullptr;

// Lucide names for the freedesktop icons KDE stores with each place
QString lucideFor(const QString &icon, const QString &path)
{
    static const QHash<QString, QString> map = {
        {QStringLiteral("user-home"), QStringLiteral("house")},           {QStringLiteral("user-desktop"), QStringLiteral("monitor")},
        {QStringLiteral("folder-documents"), QStringLiteral("file-text")}, {QStringLiteral("folder-download"), QStringLiteral("download")},
        {QStringLiteral("folder-downloads"), QStringLiteral("download")}, {QStringLiteral("folder-pictures"), QStringLiteral("image")},
        {QStringLiteral("folder-images"), QStringLiteral("image")},       {QStringLiteral("folder-music"), QStringLiteral("file-music")},
        {QStringLiteral("folder-videos"), QStringLiteral("film")},        {QStringLiteral("folder-root"), QStringLiteral("hard-drive")},
        {QStringLiteral("drive-harddisk"), QStringLiteral("hard-drive")}, {QStringLiteral("user-trash"), QStringLiteral("trash")},
        {QStringLiteral("folder-cloud"), QStringLiteral("cloud")},        {QStringLiteral("network-workgroup"), QStringLiteral("network")},
    };
    if (path == QLatin1String("/"))
        return QStringLiteral("hard-drive");
    return map.value(icon, QStringLiteral("folder"));
}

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
    m_archive.setIconTheme(m_theme);
    m_archive.setOpener([this](const QUrl &url) { return m_open && m_open(url); });
    connect(&m_archive, &ArchiveBrowser::navigateRequested, this, &Picker::navigate);
    m_files.setShowHidden(kdeShowHidden());
    connect(&m_files, &FolderModel::folderChanged, this, &Picker::folderChanged);
    connect(&m_files, &FolderModel::showHiddenChanged, this, &Picker::showHiddenChanged);

    // places and kdeglobals are replaced by rename: watch their folders, then re-add the files
    for (const QString &f : {placesFile(), kdeglobalsFile()})
        m_configWatch.addPath(QFileInfo(f).absolutePath());
    m_configWatch.addPath(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/gtk-3.0"));
    // gvfs's folder: a share mounted or gone changes its entries, not the mount table
    m_configWatch.addPath(gvfsRoot());
    connect(&m_configWatch, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) {
        if (dir == gvfsRoot()) {
            loadDevices();
            return;
        }
        loadPlaces();
        if (!active())
            m_files.setShowHidden(kdeShowHidden());
    });
    loadPlaces();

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
    m_window = window;
    if (!m_window)
        return;
    connect(m_window, &QQuickWindow::frameSwapped, this, [this] {
        if (!m_openClock.isValid())
            return;
        m_lastOpenMs = m_openClock.nsecsElapsed() / 1e6;
        m_openClock.invalidate();
        qCInfo(lcPicker) << "first frame" << m_lastOpenMs << "ms";
        emit shown(m_lastOpenMs);
    });
}

// Arke's favorites on Linux: the tiles are the user's own folders that exist (Desktop, Downloads, Documents,
// Pictures, Music, Videos; Arke settings/favorites.rs:13 `tiles`, platform/linux/shell.rs:94 `folder_places`),
// named as Arke names them (crates/app/locales/browse.yml place.*); the list under them takes the folders bookmarked
// in the file managers: GTK's bookmarks as Arke reads them (platform/linux/bookmarks.rs) and, the KDE equivalent,
// the places the user added in Dolphin (user-places.xbel without its system items)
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
    for (const Place &p : readPlaces(placesFile()))
        if (!p.system)
            addRow(p.path, p.label, lucideFor(p.icon, p.path));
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
        if (d.total > 0) {
            row.insert(QStringLiteral("freeText"), QLocale().formattedDataSize(d.free, 1, QLocale::DataSizeTraditionalFormat));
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

void Picker::setShowHidden(bool on)
{
    m_files.setShowHidden(on);
}

void Picker::sortBy(const QString &key, bool ascending)
{
    m_files.sortBy(key, ascending);
    m_view.sort = key;
    m_view.ascending = ascending;
    m_store.setFolderView(folder(), m_view);
}

} // namespace erabu
