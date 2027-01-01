#include "SidebarModel.h"

#include "DesktopFiles.h"
#include "Disks.h"
#include "MimeApps.h"
#include "NaturalSort.h"
#include "NetMounts.h"
#include "NetPlaces.h"
#include "Trash.h"
#include "UDisksModel.h"

#include <QCoreApplication>
#include <utility>
#include <QDBusConnection>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QClipboard>
#include <QProcess>
#include <QSaveFile>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>

namespace erabu {

namespace {

SidebarModel *s_instance = nullptr;

QString tr(const char *text)
{
    return QCoreApplication::translate("erabu::Places", text);
}

// the sections in Arke's built-in order (layout.rs:145 Region::Sidebar), without the Shelf and the tabs, which
// HX-Erabu has elsewhere or not at all
const QStringList builtinSections{QStringLiteral("home"), QStringLiteral("favorites"), QStringLiteral("recycleBin"),
                                  QStringLiteral("thisPc"), QStringLiteral("network")};

QString sectionTitle(const QString &s)
{
    if (s == QLatin1String("home"))
        return tr("主页");
    if (s == QLatin1String("favorites"))
        return tr("收藏夹");
    if (s == QLatin1String("thisPc"))
        return tr("此电脑");
    if (s == QLatin1String("network"))
        return tr("网络");
    if (s == QLatin1String("recycleBin"))
        return tr("回收站");
    return s;
}

// a section's icon (Arke sections.rs:245 `section_icon`)
QString sectionIcon(const QString &s)
{
    if (s == QLatin1String("home"))
        return QStringLiteral("house");
    if (s == QLatin1String("favorites"))
        return QStringLiteral("pin");
    if (s == QLatin1String("thisPc"))
        return QStringLiteral("hard-drive");
    if (s == QLatin1String("network"))
        return QStringLiteral("globe");
    return QStringLiteral("trash-2");
}

QVariantMap entry(const QString &id, const QString &text, const QString &icon = QString())
{
    QVariantMap e{{QStringLiteral("id"), id}, {QStringLiteral("text"), text}};
    if (!icon.isEmpty())
        e.insert(QStringLiteral("icon"), icon);
    return e;
}

QVariantMap separator()
{
    return {{QStringLiteral("separator"), true}};
}

QString nameOf(const QString &path)
{
    if (path == QLatin1String("/"))
        return path;
    return path.section(QLatin1Char('/'), -1);
}

bool under(const QString &path, const QString &top)
{
    return path == top || (top == QLatin1String("/") ? path.startsWith(top) : path.startsWith(top + QLatin1Char('/')));
}

// the freedesktop icons KDE gives its places, as the Lucide glyphs the rest of the sidebar draws
QString lucideOf(const QString &theme)
{
    static const QHash<QString, QString> map{
        {QStringLiteral("user-home"), QStringLiteral("house")},
        {QStringLiteral("user-desktop"), QStringLiteral("monitor")},
        {QStringLiteral("folder-documents"), QStringLiteral("file-text")},
        {QStringLiteral("folder-downloads"), QStringLiteral("download")},
        {QStringLiteral("folder-download"), QStringLiteral("download")},
        {QStringLiteral("folder-music"), QStringLiteral("file-music")},
        {QStringLiteral("folder-pictures"), QStringLiteral("image")},
        {QStringLiteral("folder-images"), QStringLiteral("image")},
        {QStringLiteral("folder-videos"), QStringLiteral("film")},
        {QStringLiteral("folder-video"), QStringLiteral("film")},
        {QStringLiteral("inode-directory"), QStringLiteral("folder")},
        {QStringLiteral("folder"), QStringLiteral("folder")},
        {QStringLiteral("folder-network"), QStringLiteral("globe")},
        {QStringLiteral("network-workgroup"), QStringLiteral("network")},
        {QStringLiteral("folder-remote"), QStringLiteral("server")},
        {QStringLiteral("user-trash"), QStringLiteral("trash-2")},
        {QStringLiteral("document-open-recent"), QStringLiteral("clock")},
        {QStringLiteral("folder-open-recent"), QStringLiteral("clock")},
    };
    return map.value(theme);
}

struct Listed
{
    QString dir;
    QStringList dirs;
    QSet<QString> leaves;
};

// the subfolders of `dir` in the file list's order, and (on a local disk only: elsewhere it can be slow) which of
// them have none of their own (Arke tree.rs:1438 `list_subfolders`). A background thread
Listed listFolder(const QString &dir, bool hidden, bool local)
{
    Listed out;
    out.dir = dir;
    QDir::Filters f = QDir::Dirs | QDir::NoDotAndDotDot;
    if (hidden)
        f |= QDir::Hidden;
    QStringList names = QDir(dir).entryList(f, QDir::NoSort);
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return naturalCompare(a, b) < 0; });
    for (const QString &n : std::as_const(names)) {
        const QString p = dir == QLatin1String("/") ? QLatin1Char('/') + n : dir + QLatin1Char('/') + n;
        out.dirs.append(p);
        if (local && out.dirs.size() <= 400) {
            QDirIterator it(p, f);
            if (!it.hasNext())
                out.leaves.insert(p);
        }
    }
    return out;
}

} // namespace

SidebarModel::Config SidebarModel::Config::fromEnvironment()
{
    Config c;
    c.stateFile = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/hx-erabu/sidebar.json");
    c.placesFile = UserPlaces::defaultFile();
    c.gtkConfig = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    c.home = QDir::homePath();
    c.gvfsRoot = erabu::gvfsRoot();
    c.trashDir = Trash::homeTrash() + QStringLiteral("/files");
    struct K { QStandardPaths::StandardLocation loc; const char *label; const char *icon; const char *xdg; };
    // Arke platform/linux/shell.rs:94 `folder_places`, names from locales/browse.yml place.*
    static const K known[] = {
        {QStandardPaths::DesktopLocation, QT_TRANSLATE_NOOP("erabu::Places", "桌面"), "monitor", "Desktop"},
        {QStandardPaths::DownloadLocation, QT_TRANSLATE_NOOP("erabu::Places", "下载"), "download", "Downloads"},
        {QStandardPaths::DocumentsLocation, QT_TRANSLATE_NOOP("erabu::Places", "文档"), "file-text", "Documents"},
        {QStandardPaths::PicturesLocation, QT_TRANSLATE_NOOP("erabu::Places", "图片"), "image", "Pictures"},
        {QStandardPaths::MusicLocation, QT_TRANSLATE_NOOP("erabu::Places", "音乐"), "file-music", "Music"},
        {QStandardPaths::MoviesLocation, QT_TRANSLATE_NOOP("erabu::Places", "视频"), "film", "Videos"},
    };
    for (const K &k : known) {
        const QString p = QStandardPaths::writableLocation(k.loc);
        // a fresh account without xdg-user-dirs may have none; the home folder itself is never one
        if (p.isEmpty() || p == c.home || !QFileInfo(p).isDir())
            continue;
        c.known.append({p, tr(k.label), QString::fromLatin1(k.icon), QString::fromLatin1(k.xdg)});
    }
    const QString home = c.home;
    c.drives = [home] { return currentStorageDrives(home); };
    const QString gvfs = c.gvfsRoot;
    c.shares = [gvfs] { return gvfsShares(gvfs); };
    return c;
}

SidebarModel::SidebarModel(QObject *parent)
    : SidebarModel(Config::fromEnvironment(), parent)
{
}

SidebarModel::SidebarModel(Config config, QObject *parent)
    : QAbstractListModel(parent), m_cfg(std::move(config)), m_store(m_cfg.stateFile)
{
    s_instance = this;
    // the folded sections were kept with the folder views before (PR #55): carried over once
    if (m_cfg.system && m_store.uiValue(QStringLiteral("collapsed")).isUndefined()) {
        const QStringList old = ViewStore(ViewStore::defaultFile()).collapsedSections();
        if (!old.isEmpty())
            setList("collapsed", old);
    }
    m_fav.fromJson(m_store.uiValue(QStringLiteral("favorites")).toObject());
    m_rebuildSoon.setSingleShot(true);
    m_rebuildSoon.setInterval(0);
    connect(&m_rebuildSoon, &QTimer::timeout, this, &SidebarModel::rebuild);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) {
        if (dir == QFileInfo(m_cfg.placesFile).absolutePath() || dir == m_cfg.gtkConfig + QStringLiteral("/gtk-3.0")) {
            loadPlaces();
            return;
        }
        // a folder open in the tree changed: listed again (Arke tree.rs:1715 `tree_names_changed`)
        if (m_listings.contains(dir)) {
            m_listings.remove(dir);
            m_rebuildSoon.start();
        }
    });
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this](const QString &) { loadPlaces(); });

    if (m_cfg.system) {
        QDir().mkpath(QFileInfo(m_cfg.placesFile).absolutePath());
        m_watch.addPath(QFileInfo(m_cfg.placesFile).absolutePath());
        if (QFileInfo::exists(m_cfg.gtkConfig + QStringLiteral("/gtk-3.0")))
            m_watch.addPath(m_cfg.gtkConfig + QStringLiteral("/gtk-3.0"));
        // the mount table changed: the kernel marks /proc/self/mountinfo (Arke mount_watch.rs:5)
        m_mountsFd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
        if (m_mountsFd >= 0) {
            m_mountsNote = new QSocketNotifier(m_mountsFd, QSocketNotifier::Exception, this);
            connect(m_mountsNote, &QSocketNotifier::activated, this, [this] {
                ::lseek(m_mountsFd, 0, SEEK_SET);
                char buf[4096];
                while (::read(m_mountsFd, buf, sizeof buf) > 0) {
                }
                loadDevices();
            });
        }
        m_disks = new Disks(this);
        connect(m_disks, &Disks::changed, this, &SidebarModel::loadDevices);
        connect(m_disks, &Disks::mounted, this, [this](const QString &block, const QString &point, const QString &error) {
            if (!error.isEmpty()) {
                emit notice(tr("无法挂载：%1").arg(error), QStringLiteral("error"), false);
                m_pendingOpen.clear();
                return;
            }
            loadDevices();
            if (m_pendingOpen == block) {
                m_pendingOpen.clear();
                emit openRequested(point);
            }
        });
        connect(m_disks, &Disks::unmounted, this, [this](const QString &point, const QString &error) {
            if (!error.isEmpty())
                emit notice(tr("无法卸载 %1：%2").arg(nameOf(point), error), QStringLiteral("error"), false);
            loadDevices();
        });
        connect(m_disks, &Disks::ejected, this, [this](const QString &point, bool optical, const QString &error) {
            QString name = nameOf(point);
            for (const Place &p : std::as_const(m_devices))
                if (p.path == point)
                    name = p.label;
            // Arke sidebar/actions.rs:22 `eject_done_notice`
            if (!error.isEmpty())
                emit notice(tr("无法弹出 %1：%2").arg(name, error), QStringLiteral("error"), false);
            else
                emit notice(optical ? tr("已弹出 %1").arg(name) : tr("现在可以安全地移除 %1 了").arg(name), QStringLiteral("success"), false);
            loadDevices();
        });
    }
    // a share gvfs mounts or unmounts changes no mount table: listed again on any signal of gvfs's MountTracker, from any
    // sender and path (Arke gvfs_devices.rs:323 `watch`); with no session bus, nothing ever arrives
    QDBusConnection::sessionBus().connect(QString(), QString(), QStringLiteral("org.gtk.vfs.MountTracker"), QString(), this,
                                          SLOT(reload()));
    m_net = new NetMounts(m_cfg.gvfsRoot, this);
    m_net->setEnabled(m_cfg.system);
    connect(m_net, &NetMounts::busyChanged, this, [this] { m_rebuildSoon.start(); });
    connect(m_net, &NetMounts::mounted, this, [this](const QUrl &url, const QString &folder, const QString &error, bool login) {
        emit networkDone(url.toString(), error);
        loadDevices();
        if (!error.isEmpty()) {
            if (login)
                emit signInRequested(url.toString(), url.userName(), error);
            else if (m_pendingOpen == url.toString())
                emit notice(tr("无法打开 %1：%2").arg(url.toDisplayString(), error), QStringLiteral("error"), false);
            if (m_pendingOpen == url.toString())
                m_pendingOpen.clear();
            return;
        }
        if (m_pendingOpen == url.toString()) {
            m_pendingOpen.clear();
            emit openRequested(folder);
        }
    });
    connect(m_net, &NetMounts::unmounted, this, [this](const QUrl &url, const QString &error) {
        if (!error.isEmpty())
            emit notice(tr("无法断开 %1：%2").arg(netLabel(url), error), QStringLiteral("error"), false);
        loadDevices();
    });
    loadPlaces();
    loadDevices();
    rebuild();
}

SidebarModel::~SidebarModel()
{
    if (m_mountsFd >= 0)
        ::close(m_mountsFd);
    if (s_instance == this)
        s_instance = nullptr;
}

SidebarModel *SidebarModel::instance()
{
    return s_instance;
}

SidebarModel *SidebarModel::create(QQmlEngine *, QJSEngine *)
{
    if (s_instance) {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    return new SidebarModel();
}

// --- state ---

QStringList SidebarModel::sectionOrder() const
{
    QStringList order;
    for (const QJsonValue &v : m_store.uiValue(QStringLiteral("sections")).toArray())
        if (builtinSections.contains(v.toString()) && !order.contains(v.toString()))
            order.append(v.toString());
    for (const QString &s : builtinSections)
        if (!order.contains(s))
            order.insert(std::min<qsizetype>(builtinSections.indexOf(s), order.size()), s);
    return order;
}

static QStringList stringList(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray())
        out.append(x.toString());
    return out;
}

QStringList SidebarModel::hiddenSections() const
{
    return stringList(m_store.uiValue(QStringLiteral("hiddenSections")));
}

QStringList SidebarModel::collapsed() const
{
    return stringList(m_store.uiValue(QStringLiteral("collapsed")));
}

QStringList SidebarModel::hiddenPlaces() const
{
    return stringList(m_store.uiValue(QStringLiteral("hiddenPlaces")));
}

void SidebarModel::setList(const char *key, const QStringList &list)
{
    m_store.setUiValue(QLatin1String(key), list.isEmpty() ? QJsonValue() : QJsonValue(QJsonArray::fromStringList(list)));
}

void SidebarModel::saveState()
{
    const QJsonObject fav = m_fav.toJson();
    m_store.setUiValue(QStringLiteral("favorites"), fav.isEmpty() ? QJsonValue() : QJsonValue(fav));
    m_store.save();
}

bool SidebarModel::follow() const
{
    // off unless turned on (Arke settings.rs:1551)
    return m_store.uiValue(QStringLiteral("follow")).toBool(false);
}

int SidebarModel::width() const
{
    return std::clamp(m_store.uiValue(QStringLiteral("width")).toInt(240), 160, 480);
}

void SidebarModel::setWidth(int w)
{
    w = std::clamp(w, 160, 480);
    if (w == width())
        return;
    m_store.setUiValue(QStringLiteral("width"), w == 240 ? QJsonValue() : QJsonValue(w));
    m_store.save();
    emit widthChanged();
}

bool SidebarModel::railed() const
{
    return m_store.uiValue(QStringLiteral("railed")).toBool(false);
}

void SidebarModel::setRailed(bool on)
{
    if (on == railed())
        return;
    m_store.setUiValue(QStringLiteral("railed"), on ? QJsonValue(true) : QJsonValue());
    m_store.save();
    emit railedChanged();
}

bool SidebarModel::peek() const
{
    return m_store.uiValue(QStringLiteral("peek")).toBool(false);
}

void SidebarModel::setPeek(bool on)
{
    if (on == peek())
        return;
    m_store.setUiValue(QStringLiteral("peek"), on ? QJsonValue(true) : QJsonValue());
    m_store.save();
    emit peekChanged();
}

bool SidebarModel::recycleInFoot() const
{
    return !m_store.uiValue(QStringLiteral("recyclePinned")).toBool(false);
}

void SidebarModel::setCurrent(const QString &path)
{
    if (path == m_current)
        return;
    m_current = path;
    emit currentChanged();
    if (follow())
        followCurrent();
    m_rebuildSoon.start();
}

void SidebarModel::setShowHidden(bool on)
{
    if (on == m_showHidden)
        return;
    m_showHidden = on;
    // listed under the old rules: listed again (Arke tree.rs:1833 `tree_rehide`)
    m_listings.clear();
    emit showHiddenChanged();
    m_rebuildSoon.start();
}

// --- places ---

void SidebarModel::loadPlaces()
{
    QFile f(m_cfg.placesFile);
    m_hasPlacesFile = f.open(QIODevice::ReadOnly);
    UserPlaces p;
    if (!m_hasPlacesFile || !p.parse(f.readAll()))
        p = UserPlaces();
    m_places = p;
    if (m_cfg.system && m_hasPlacesFile && !m_watch.files().contains(m_cfg.placesFile))
        m_watch.addPath(m_cfg.placesFile);
    QStringList all, defaults;
    for (const UserPlaces::Entry &e : favoriteEntries())
        all.append(e.localPath());
    for (const Config::Known &k : std::as_const(m_cfg.known))
        defaults.append(k.path);
    m_fav.setFavorites(all, defaults);
    emit tilesChanged();
    m_rebuildSoon.start();
}

// the favorites: the places file's local folders Dolphin shows (not hidden, not another program's), without the home
// folder, which is This PC's; without a places file, Arke's own: the known folders and GTK's bookmarks
// (platform/linux/bookmarks.rs)
QList<UserPlaces::Entry> SidebarModel::favoriteEntries() const
{
    QList<UserPlaces::Entry> out;
    if (!m_hasPlacesFile) {
        for (const Config::Known &k : m_cfg.known) {
            UserPlaces::Entry e;
            e.href = placesHrefOf(k.path);
            e.title = k.xdgTitle;
            e.system = true;
            out.append(e);
        }
        // GTK's bookmarks as Arke reads them (platform/linux/bookmarks.rs)
        for (const QString &p : readGtkBookmarks(m_cfg.gtkConfig, m_cfg.home)) {
            if (p == m_cfg.home || std::any_of(out.cbegin(), out.cend(), [&](const UserPlaces::Entry &o) { return o.localPath() == p; }))
                continue;
            UserPlaces::Entry e;
            e.href = placesHrefOf(p);
            out.append(e);
        }
        return out;
    }
    for (const UserPlaces::Entry &e : m_places.entries()) {
        if (e.device || e.hidden)
            continue;
        if (!e.onlyInApp.isEmpty() && e.onlyInApp != QLatin1String("hx-erabu"))
            continue;
        const QString p = e.localPath();
        if (p.isEmpty() || p == m_cfg.home)
            continue;
        out.append(e);
    }
    return out;
}

QList<UserPlaces::Entry> SidebarModel::remoteEntries() const
{
    QList<UserPlaces::Entry> out;
    for (const UserPlaces::Entry &e : m_places.entries())
        if (e.isRemote() && !e.hidden && (e.onlyInApp.isEmpty() || e.onlyInApp == QLatin1String("hx-erabu")))
            out.append(e);
    return out;
}

// the places file is written for the first change when there was none: the favorites as they were shown, so none goes
void SidebarModel::ensurePlacesFile()
{
    if (m_hasPlacesFile)
        return;
    UserPlaces p;
    p.parse(QByteArray());
    p.add(placesHrefOf(m_cfg.home), nameOf(m_cfg.home), QStringLiteral("user-home"));
    for (const UserPlaces::Entry &e : favoriteEntries()) {
        QString icon = QStringLiteral("inode-directory");
        for (const Config::Known &k : std::as_const(m_cfg.known))
            if (k.path == e.localPath())
                icon = k.icon == QLatin1String("monitor") ? QStringLiteral("user-desktop")
                       : QStringLiteral("folder-") + k.xdgTitle.toLower();
        p.add(e.href, e.title.isEmpty() ? nameOf(e.localPath()) : e.title, icon);
    }
    m_places = p;
    m_hasPlacesFile = true;
}

bool SidebarModel::savePlaces()
{
    QDir().mkpath(QFileInfo(m_cfg.placesFile).absolutePath());
    QSaveFile f(m_cfg.placesFile);
    if (!f.open(QIODevice::WriteOnly) || f.write(m_places.toXml()) < 0 || !f.commit()) {
        emit notice(tr("无法写入 %1").arg(m_cfg.placesFile), QStringLiteral("error"), false);
        return false;
    }
    // the saved network locations are rows of their own (loadDevices): both read again, and shown at once
    loadPlaces();
    loadDevices();
    rebuild();
    return true;
}

QString SidebarModel::favoriteDefault(const QString &path) const
{
    for (const Config::Known &k : m_cfg.known)
        if (k.path == path)
            return k.label;
    return nameOf(path);
}

// what a favorite is called: the name it has in the places file, except KDE's own English names of the known
// folders, which read as Arke names them
QString SidebarModel::favoriteLabel(const UserPlaces::Entry &e) const
{
    const QString p = e.localPath();
    for (const Config::Known &k : m_cfg.known)
        if (k.path == p && (e.title.isEmpty() || e.title == k.xdgTitle))
            return k.label;
    return e.title.isEmpty() ? nameOf(p) : e.title;
}

QString SidebarModel::favoriteIcon(const QString &path, const QString &themeIcon, QString *theme) const
{
    for (const Config::Known &k : m_cfg.known)
        if (k.path == path && (themeIcon.isEmpty() || !lucideOf(themeIcon).isEmpty()))
            return k.icon;
    if (themeIcon.isEmpty())
        return QStringLiteral("folder");
    const QString glyph = lucideOf(themeIcon);
    if (!glyph.isEmpty())
        return glyph;
    if (theme)
        *theme = themeIcon; // an icon of its own (Arke #1205): drawn from the theme or the picture
    return QStringLiteral("folder");
}

QString SidebarModel::udiOf(const QString &device) const
{
    const QString real = QFileInfo(device).canonicalFilePath();
    const QString name = (real.isEmpty() ? device : real).section(QLatin1Char('/'), -1);
    return name.isEmpty() ? QString() : QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + name;
}

void SidebarModel::loadDevices()
{
    QList<Place> out;
    // This PC: the user folder named after itself (Arke shell.rs:94), then the drives, root first as "文件系统"
    Place home;
    home.path = m_cfg.home;
    home.label = m_cfg.home == QLatin1String("/") ? tr("用户文件夹") : nameOf(m_cfg.home);
    home.icon = QStringLiteral("house");
    home.section = QStringLiteral("thisPc");
    home.profile = true;
    out.append(home);
    const UdModel disks = m_disks ? m_disks->model() : UdModel();
    QSet<QString> mountedBlocks;
    const QList<Drive> drives = m_cfg.drives ? m_cfg.drives() : QList<Drive>();
    for (const Drive &d : drives) {
        Place p;
        p.path = d.path;
        p.device = d.device;
        p.remote = d.remote;
        p.drive = true;
        p.free = d.free;
        p.total = d.total;
        p.section = d.remote ? QStringLiteral("network") : QStringLiteral("thisPc");
        p.icon = d.remote ? QStringLiteral("server") : QStringLiteral("hard-drive");
        p.label = d.root ? tr("文件系统") : d.label.isEmpty() ? tr("本地磁盘") : d.label;
        if (!d.remote) {
            const DiskClass c = diskClass(d.device);
            p.ejectable = c.ejectable();
            p.optical = c.optical;
            if (const UdBlock *b = disks.blockAt(d.path)) {
                p.block = b->path;
                mountedBlocks.insert(b->path);
                // mounted by UDisks for the user (/run/media): can be unmounted from here as Dolphin does
                p.udisksMounted = under(d.path, QStringLiteral("/run/media")) || under(d.path, QStringLiteral("/media"));
            }
        }
        out.append(p);
    }
    // the file systems not mounted yet, which Dolphin lists under Devices and mounts on a click
    for (const UdBlock &b : disks.unmounted()) {
        if (mountedBlocks.contains(b.path))
            continue;
        Place p;
        p.block = b.path;
        p.device = b.device;
        p.label = volumeName(b);
        p.icon = QStringLiteral("hard-drive");
        p.section = QStringLiteral("thisPc");
        p.mounted = false;
        p.drive = true;
        if (const UdDrive *d = disks.driveOf(b))
            p.ejectable = d->ejectable || d->removable;
        out.append(p);
    }
    // Network: the SMB shares gvfs mounted, named "<share> on <server>" (Arke shell.rs:170 `share_places`), unless one
    // is a saved location, which lists it
    const QList<UserPlaces::Entry> saved = remoteEntries();
    const QList<Share> shares = m_cfg.shares ? m_cfg.shares() : QList<Share>();
    for (const Share &s : shares) {
        QUrl url;
        url.setScheme(QStringLiteral("smb"));
        url.setHost(s.server);
        url.setPath(QLatin1Char('/') + s.share);
        const bool listed = std::any_of(saved.cbegin(), saved.cend(), [&](const UserPlaces::Entry &e) {
            const QUrl u(e.href);
            return u.scheme() == QLatin1String("smb") && u.host().compare(s.server, Qt::CaseInsensitive) == 0
                   && u.path().section(QLatin1Char('/'), 1, 1).compare(s.share, Qt::CaseInsensitive) == 0;
        });
        if (listed)
            continue;
        Place p;
        p.path = s.folder;
        p.url = url.toString();
        p.label = tr("%1 上的 %2").arg(s.server, s.share);
        p.icon = QStringLiteral("server");
        p.section = QStringLiteral("network");
        p.remote = true;
        p.share = true;
        out.append(p);
    }
    // the saved locations, contacted only once opened
    for (const UserPlaces::Entry &e : saved) {
        const QUrl url(e.href);
        Place p;
        p.url = e.href;
        p.path = m_net ? m_net->folderOf(url) : QString();
        p.mounted = !p.path.isEmpty();
        p.label = e.title.isEmpty() ? netLabel(url) : e.title;
        p.icon = QStringLiteral("server");
        p.section = QStringLiteral("network");
        p.remote = true;
        p.bookmark = true;
        out.append(p);
    }
    m_devices = out;
    m_rebuildSoon.start();
    emit devicesChanged();
}

QVariantList SidebarModel::roots(const QString &section) const
{
    QVariantList out;
    const QJsonObject names = m_store.uiValue(QStringLiteral("placeNames")).toObject();
    for (const Place &p : m_devices) {
        if (p.section != section || !p.mounted || p.path.isEmpty())
            continue;
        const QString id = p.path; // as the rows key a mounted place (placeNames)
        QVariantMap m{{QStringLiteral("label"), names.value(id).toString(p.label)},
                      {QStringLiteral("path"), p.path},
                      {QStringLiteral("icon"), p.icon},
                      {QStringLiteral("kind"), p.profile ? QStringLiteral("profile") : QStringLiteral("drive")}};
        if (p.total > 0)
            m.insert(QStringLiteral("freeText"), formatSize(p.free));
        out.append(m);
    }
    return out;
}

void SidebarModel::reload()
{
    loadPlaces();
    loadDevices();
}

// --- rows ---

void SidebarModel::rebuild()
{
    QList<Row> rows;
    const QStringList folded = collapsed();
    const QStringList hidden = hiddenSections();
    const QStringList hiddenPlace = hiddenPlaces();
    const bool networkHidden = hidden.contains(QStringLiteral("network"));
    // devices Dolphin hides (a <separator> with IsHidden in the places file) stay hidden here too
    QSet<QString> hiddenUdi;
    for (const UserPlaces::Entry &e : m_places.entries())
        if (e.device && e.hidden)
            hiddenUdi.insert(e.udi);

    const auto heading = [&](const QString &s) {
        Row h;
        h.kind = QStringLiteral("heading");
        h.key = QStringLiteral("h:") + s;
        h.section = s;
        h.label = sectionTitle(s);
        h.icon = sectionIcon(s);
        h.collapsed = folded.contains(s);
        h.addButton = s == QLatin1String("network");
        rows.append(h);
        return h.collapsed;
    };
    const auto placeRows = [&](const QString &section) {
        for (const Place &p : std::as_const(m_devices)) {
            // network drives go under Network, unless Network is hidden (Arke tree.rs:1487 `in_this_pc`)
            const QString in = p.remote && p.drive && networkHidden ? QStringLiteral("thisPc") : p.section;
            if (in != section)
                continue;
            const QString id = p.path.isEmpty() ? (p.block.isEmpty() ? p.url : p.block) : p.path;
            if (hiddenPlace.contains(id) || (!p.device.isEmpty() && hiddenUdi.contains(udiOf(p.device))))
                continue;
            Row r;
            r.kind = QStringLiteral("place");
            r.key = (section == QLatin1String("network") ? QStringLiteral("n:") : QStringLiteral("p:")) + id;
            r.section = section;
            r.label = m_store.uiValue(QStringLiteral("placeNames")).toObject().value(id).toString(p.label);
            r.path = p.path;
            r.icon = p.icon;
            r.url = p.url;
            r.block = p.block;
            r.mounted = p.mounted;
            r.remote = p.remote;
            r.drive = p.drive;
            r.ejectable = p.ejectable;
            r.busy = (!p.url.isEmpty() && m_net && m_net->busy(QUrl(p.url))) || (!p.block.isEmpty() && m_pendingOpen == p.block);
            r.tooltip = p.mounted ? (p.url.isEmpty() ? p.path : QUrl(p.url).toDisplayString()) : p.device;
            // free space on the right, a usage bar under the name (Arke tree.rs:1303 `render_device`)
            if (p.total > 0) {
                r.freeText = formatSize(p.free);
                r.used = std::clamp(1.0 - double(p.free) / double(p.total), 0.0, 1.0);
                r.tooltip = tr("%1 可用，共 %2").arg(formatSize(p.free), formatSize(p.total));
            }
            r.expandable = p.mounted && !p.path.isEmpty();
            r.expanded = r.expandable && m_openPc.contains(QStringLiteral("t:") + r.key + QLatin1Char('|') + p.path);
            if (r.expanded && m_listings.value(p.path).done && m_listings.value(p.path).dirs.isEmpty())
                r.expandable = r.expanded = false;
            rows.append(r);
            if (r.expanded)
                addTree(rows, r, false);
        }
    };
    const auto favoriteRow = [&](const QString &path, const QString &group) {
        Row r;
        r.kind = QStringLiteral("place");
        r.key = QStringLiteral("f:") + path;
        r.section = QStringLiteral("favorites");
        r.path = path;
        r.favorite = true;
        r.group = group;
        r.tree = true;
        for (const UserPlaces::Entry &e : favoriteEntries())
            if (e.localPath() == path) {
                r.label = favoriteLabel(e);
                r.icon = favoriteIcon(path, e.icon, &r.themeIcon);
            }
        r.tooltip = path;
        r.gone = !QFileInfo(path).isDir();
        r.expandable = !r.gone;
        r.expanded = r.expandable && m_openFav.contains(QStringLiteral("t:") + r.key + QLatin1Char('|') + path);
        if (m_listings.value(path).done && m_listings.value(path).dirs.isEmpty())
            r.expandable = r.expanded = false;
        rows.append(r);
        if (r.expanded)
            addTree(rows, r, true);
    };

    for (const QString &s : sectionOrder()) {
        if (hidden.contains(s))
            continue;
        if (s == QLatin1String("home")) {
            Row r;
            r.kind = QStringLiteral("home");
            r.key = QStringLiteral("home");
            r.section = s;
            r.label = sectionTitle(s);
            r.icon = sectionIcon(s);
            rows.append(r);
        } else if (s == QLatin1String("recycleBin")) {
            if (recycleInFoot())
                continue;
            Row r;
            r.kind = QStringLiteral("recycle");
            r.key = QStringLiteral("recycle");
            r.section = s;
            r.label = sectionTitle(s);
            r.icon = sectionIcon(s);
            r.path = m_cfg.trashDir;
            rows.append(r);
        } else if (s == QLatin1String("favorites")) {
            if (heading(s))
                continue;
            if (!m_fav.tiles().isEmpty()) {
                Row t;
                t.kind = QStringLiteral("tiles");
                t.key = QStringLiteral("tiles");
                t.section = s;
                rows.append(t);
            }
            for (const QString &p : m_fav.list())
                favoriteRow(p, QString());
            for (const Favorites::Group &g : m_fav.groups()) {
                Row r;
                r.kind = QStringLiteral("group");
                r.key = QStringLiteral("g:") + g.name;
                r.section = s;
                r.label = g.name;
                r.group = g.name;
                r.collapsed = g.folded;
                r.count = int(g.items.size());
                rows.append(r);
                if (g.folded)
                    continue;
                for (const QString &p : g.items)
                    favoriteRow(p, g.name);
                if (g.items.isEmpty()) {
                    Row e;
                    e.kind = QStringLiteral("groupEmpty");
                    e.key = QStringLiteral("ge:") + g.name;
                    e.section = s;
                    e.group = g.name;
                    e.label = tr("将收藏拖到此处");
                    rows.append(e);
                }
            }
        } else if (s == QLatin1String("thisPc")) {
            if (heading(s))
                continue;
            placeRows(s);
        } else if (s == QLatin1String("network")) {
            // collapsed to its heading, adding a location stays one click away (tree.rs:1275)
            if (heading(s))
                continue;
            placeRows(s);
        }
    }

    // the current folder's row: a favorite that is it, else its row in the tree (Arke #1486)
    bool marked = false;
    for (Row &r : rows)
        if (!marked && r.section == QLatin1String("favorites") && !r.path.isEmpty() && r.path == m_current)
            r.marked = marked = true;
    for (Row &r : rows)
        if (!marked && !r.path.isEmpty() && r.path == m_current && r.kind != QLatin1String("tiles"))
            r.marked = marked = true;
    if (!marked)
        for (Row &r : rows)
            if (r.kind == QLatin1String("home") && m_current.startsWith(QLatin1String("recent:")))
                r.marked = true;
    publish(rows);
    emit tilesChanged();
}

void SidebarModel::addTree(QList<Row> &rows, const Row &parent, bool favorite)
{
    // the place the tree hangs from: a folder's key is t:<place's key>|<path>
    const QString root = parent.kind == QLatin1String("folder") ? parent.key.mid(2).section(QLatin1Char('|'), 0, 0) : parent.key;
    const auto it = m_listings.constFind(parent.path);
    if (it == m_listings.cend() || !it->done) {
        list(parent.path);
        Row l;
        l.kind = QStringLiteral("loading");
        l.key = QStringLiteral("l:") + root + QLatin1Char('|') + parent.path;
        l.section = parent.section;
        l.depth = parent.depth + 1;
        l.label = tr("正在加载…");
        rows.append(l);
        return;
    }
    if (m_cfg.system && !m_watch.directories().contains(parent.path) && m_watch.directories().size() < 256
        && !under(parent.path, m_cfg.gvfsRoot))
        m_watch.addPath(parent.path);
    QSet<QString> &open = favorite ? m_openFav : m_openPc;
    for (const QString &dir : it->dirs) {
        Row r;
        r.kind = QStringLiteral("folder");
        r.key = QStringLiteral("t:") + root + QLatin1Char('|') + dir;
        r.section = parent.section;
        r.group = parent.group;
        r.depth = parent.depth + 1;
        r.path = dir;
        r.label = nameOf(dir);
        r.icon = QStringLiteral("folder");
        r.tree = favorite;
        r.remote = parent.remote;
        r.tooltip = dir;
        r.expandable = !it->leaves.contains(dir);
        r.expanded = r.expandable && open.contains(r.key);
        const Listing sub = m_listings.value(dir);
        if (sub.done && sub.dirs.isEmpty())
            r.expandable = r.expanded = false;
        rows.append(r);
        if (r.expanded)
            addTree(rows, r, favorite);
    }
}

void SidebarModel::list(const QString &dir)
{
    if (m_listings.contains(dir))
        return;
    m_listings.insert(dir, Listing{});
    bool local = !under(dir, m_cfg.gvfsRoot);
    for (const Place &p : std::as_const(m_devices))
        if (p.remote && !p.path.isEmpty() && under(dir, p.path))
            local = false;
    const bool hidden = m_showHidden;
    auto *w = new QFutureWatcher<Listed>(this);
    connect(w, &QFutureWatcher<Listed>::finished, this, [this, w] {
        w->deleteLater();
        const Listed l = w->result();
        auto it = m_listings.find(l.dir);
        if (it == m_listings.end())
            return; // forgotten meanwhile (the hiding rules changed): listed again under the new ones
        it->done = true;
        it->dirs = l.dirs;
        it->leaves = l.leaves;
        m_rebuildSoon.start();
    });
    w->setFuture(QtConcurrent::run(listFolder, dir, hidden, local));
}

void SidebarModel::followCurrent()
{
    // the tree opens from the innermost place that holds the folder down to its parent (Arke tree.rs:1533
    // `follow_chain`); nothing closes
    const QString here = m_current;
    const Place *best = nullptr;
    for (const Place &p : std::as_const(m_devices))
        if (p.section == QLatin1String("thisPc") && p.mounted && !p.path.isEmpty() && under(here, p.path) && here != p.path
            && (!best || p.path.size() > best->path.size()))
            best = &p;
    if (!best)
        return;
    const QString rootKey = QStringLiteral("t:p:") + best->path + QLatin1Char('|');
    m_openPc.insert(rootKey + best->path);
    QString at = best->path;
    const QStringList rest = here.mid(best->path.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (qsizetype i = 0; i + 1 < rest.size(); ++i) {
        at = at == QLatin1String("/") ? QLatin1Char('/') + rest[i] : at + QLatin1Char('/') + rest[i];
        m_openPc.insert(rootKey + at);
    }
}

void SidebarModel::publish(QList<Row> rows)
{
    // the rows that stayed keep their delegates: only the run between the common start and end is replaced
    qsizetype head = 0;
    while (head < rows.size() && head < m_rows.size() && rows[head].key == m_rows[head].key)
        ++head;
    qsizetype tail = 0;
    while (tail < rows.size() - head && tail < m_rows.size() - head
           && rows[rows.size() - 1 - tail].key == m_rows[m_rows.size() - 1 - tail].key)
        ++tail;
    const auto differs = [](const Row &a, const Row &b) {
        return a.label != b.label || a.path != b.path || a.icon != b.icon || a.themeIcon != b.themeIcon || a.depth != b.depth
               || a.expandable != b.expandable || a.expanded != b.expanded || a.freeText != b.freeText || a.used != b.used
               || a.tooltip != b.tooltip || a.marked != b.marked || a.mounted != b.mounted || a.busy != b.busy
               || a.collapsed != b.collapsed || a.count != b.count || a.gone != b.gone || a.url != b.url;
    };
    const qsizetype oldMid = m_rows.size() - head - tail;
    const qsizetype newMid = rows.size() - head - tail;
    if (oldMid > 0) {
        beginRemoveRows({}, int(head), int(head + oldMid - 1));
        m_rows.remove(head, oldMid);
        endRemoveRows();
    }
    if (newMid > 0) {
        beginInsertRows({}, int(head), int(head + newMid - 1));
        for (qsizetype i = 0; i < newMid; ++i)
            m_rows.insert(head + i, rows[head + i]);
        endInsertRows();
    }
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        if (differs(m_rows[i], rows[i])) {
            m_rows[i] = rows[i];
            emit dataChanged(index(int(i)), index(int(i)));
        } else {
            m_rows[i] = rows[i];
        }
    }
    m_index.clear();
    for (qsizetype i = 0; i < m_rows.size(); ++i)
        m_index.insert(m_rows[i].key, int(i));
}

int SidebarModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant SidebarModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    switch (role) {
    case KindRole: return r.kind;
    case KeyRole: return r.key;
    case SectionRole: return r.section;
    case LabelRole:
    case Qt::DisplayRole: return r.label;
    case PathRole: return r.path;
    case IconRole: return r.icon;
    case ThemeIconRole: return r.themeIcon;
    case DepthRole: return r.depth;
    case ExpandableRole: return r.expandable;
    case ExpandedRole: return r.expanded;
    case FreeTextRole: return r.freeText;
    case UsedRole: return r.used;
    case TooltipRole: return r.tooltip;
    case MarkedRole: return r.marked;
    case FavoriteRole: return r.favorite;
    case MountedRole: return r.mounted;
    case BusyRole: return r.busy;
    case CollapsedRole: return r.collapsed;
    case CountRole: return r.count;
    case AddButtonRole: return r.addButton;
    case GroupRole: return r.group;
    default: return {};
    }
}

QHash<int, QByteArray> SidebarModel::roleNames() const
{
    return {{KindRole, "kind"},         {KeyRole, "key"},           {SectionRole, "section"},
            {LabelRole, "label"},       {PathRole, "path"},         {IconRole, "icon"},
            {ThemeIconRole, "themeIcon"}, {DepthRole, "depth"},     {ExpandableRole, "expandable"},
            {ExpandedRole, "expanded"}, {FreeTextRole, "freeText"}, {UsedRole, "used"},
            {TooltipRole, "tooltip"},   {MarkedRole, "marked"},     {FavoriteRole, "favorite"},
            {MountedRole, "mounted"},   {BusyRole, "busy"},         {CollapsedRole, "collapsed"},
            {CountRole, "count"},       {AddButtonRole, "addButton"}, {GroupRole, "group"}};
}

QVariantList SidebarModel::tiles() const
{
    QVariantList out;
    for (const QString &p : m_fav.tiles()) {
        const Row r = tileRow(p);
        out.append(QVariantMap{{QStringLiteral("key"), r.key},
                               {QStringLiteral("path"), r.path},
                               {QStringLiteral("label"), r.label},
                               {QStringLiteral("icon"), r.icon},
                               {QStringLiteral("themeIcon"), r.themeIcon},
                               {QStringLiteral("gone"), r.gone},
                               // Arke sidebar.tile_tooltip
                               {QStringLiteral("tooltip"), r.path}});
    }
    return out;
}

SidebarModel::Row SidebarModel::tileRow(const QString &path) const
{
    Row r;
    r.kind = QStringLiteral("tile");
    r.key = QStringLiteral("tile:") + path;
    r.section = QStringLiteral("favorites");
    r.path = path;
    r.favorite = true;
    for (const UserPlaces::Entry &e : favoriteEntries())
        if (e.localPath() == path) {
            r.label = favoriteLabel(e);
            r.icon = favoriteIcon(path, e.icon, &r.themeIcon);
        }
    r.gone = !QFileInfo(path).isDir();
    return r;
}

const SidebarModel::Row *SidebarModel::rowOf(const QString &key) const
{
    const auto it = m_index.constFind(key);
    return it == m_index.cend() ? nullptr : &m_rows[*it];
}

int SidebarModel::indexOfKey(const QString &key) const
{
    return m_index.value(key, -1);
}

QVariantMap SidebarModel::row(const QString &key) const
{
    Row r;
    if (key.startsWith(QLatin1String("tile:")))
        r = tileRow(key.mid(5));
    else if (const Row *x = rowOf(key))
        r = *x;
    else
        return {};
    return {{QStringLiteral("kind"), r.kind},   {QStringLiteral("key"), r.key},     {QStringLiteral("label"), r.label},
            {QStringLiteral("path"), r.path},   {QStringLiteral("section"), r.section}, {QStringLiteral("depth"), r.depth},
            {QStringLiteral("favorite"), r.favorite}, {QStringLiteral("group"), r.group}};
}

// --- what the rows do ---

void SidebarModel::toggleSection(const QString &section)
{
    QStringList now = collapsed();
    if (now.contains(section))
        now.removeAll(section);
    else
        now.append(section);
    setList("collapsed", now);
    m_store.save();
    // This PC opened again catches up with the current folder (sections.rs:137)
    if (section == QLatin1String("thisPc") && follow())
        followCurrent();
    rebuild();
}

void SidebarModel::activate(const QString &key)
{
    if (key.startsWith(QLatin1String("tile:"))) {
        const Row r = tileRow(key.mid(5));
        emit openRequested(r.path);
        return;
    }
    const Row *r = rowOf(key);
    if (!r)
        return;
    if (r->kind == QLatin1String("heading"))
        toggleSection(r->section);
    else if (r->kind == QLatin1String("home"))
        emit homeRequested();
    else if (r->kind == QLatin1String("group")) {
        m_fav.toggleGroup(r->group);
        saveState();
        rebuild();
    } else if (r->kind == QLatin1String("recycle"))
        emit trashRequested();
    else if (r->kind == QLatin1String("place") || r->kind == QLatin1String("folder"))
        openPlace(*r);
}

void SidebarModel::openPlace(const Row &r)
{
    if (!r.mounted) {
        mountAndOpen(r);
        return;
    }
    if (!r.path.isEmpty())
        emit openRequested(r.path);
}

void SidebarModel::mountAndOpen(const Row &r)
{
    if (!r.url.isEmpty()) {
        m_pendingOpen = r.url;
        m_net->mount(QUrl(r.url));
        return;
    }
    if (!r.block.isEmpty() && m_disks) {
        m_pendingOpen = r.block;
        m_disks->mount(r.block);
        rebuild();
    }
}

void SidebarModel::toggle(const QString &key)
{
    const Row *r = rowOf(key);
    if (!r)
        return;
    if (r->kind == QLatin1String("heading") || r->kind == QLatin1String("group")) {
        activate(key);
        return;
    }
    setExpanded(key, !r->expanded);
}

bool SidebarModel::springExpand(const QString &key)
{
    const Row *r = rowOf(key);
    if (!r || r->expanded || !r->expandable || !r->mounted || r->kind == QLatin1String("heading")
        || r->kind == QLatin1String("group"))
        return false;
    setExpanded(key, true);
    m_sprung.append(key);
    return true;
}

void SidebarModel::springSettle(bool dropped)
{
    const QStringList sprung = std::exchange(m_sprung, {});
    if (dropped)
        return;
    for (auto it = sprung.crbegin(); it != sprung.crend(); ++it)
        setExpanded(*it, false);
}

void SidebarModel::setExpanded(const QString &key, bool open)
{
    const Row *r = rowOf(key);
    if (!r)
        return;
    if (r->kind == QLatin1String("heading")) {
        if (open == r->collapsed)
            toggleSection(r->section);
        return;
    }
    if (r->kind == QLatin1String("group")) {
        if (open == r->collapsed)
            activate(key);
        return;
    }
    if (!r->mounted) {
        if (open)
            mountAndOpen(*r);
        return;
    }
    if (!r->expandable || open == r->expanded)
        return;
    QSet<QString> &set = r->tree ? m_openFav : m_openPc;
    const QString openKey = r->kind == QLatin1String("folder") ? r->key : QStringLiteral("t:") + r->key + QLatin1Char('|') + r->path;
    if (open) {
        set.insert(openKey);
        list(r->path);
    } else {
        set.remove(openKey);
        // what was open under it closes with it
        const QString below = openKey.section(QLatin1Char('|'), 0, 0) + QLatin1Char('|')
                              + (r->path == QLatin1String("/") ? QString() : r->path) + QLatin1Char('/');
        set.removeIf([&](const QString &k) { return k.startsWith(below); });
    }
    rebuild();
}

// --- menus ---

QVariantList SidebarModel::menu(const QString &key) const
{
    if (key.isEmpty())
        return spaceMenu();
    // the column of icons' own menu (Arke rail.rs:817 `peek_menu`, locales/workspace.yml sidebar.peek_on/off)
    if (key == QLatin1String("rail"))
        return {entry(QStringLiteral("peek"),
                      peek() ? tr("鼠标停在侧边栏上时不要展开") : tr("鼠标停在侧边栏上时展开"),
                      QStringLiteral("panel-left"))};
    Row r;
    if (key.startsWith(QLatin1String("tile:")))
        r = tileRow(key.mid(5));
    else if (const Row *x = rowOf(key))
        r = *x;
    else
        return {};
    if (r.kind == QLatin1String("heading") || r.kind == QLatin1String("home"))
        return sectionMenu(r.section);
    if (r.kind == QLatin1String("recycle")) {
        // Arke favorites.rs:646 `recycle_menu`
        QVariantList m;
        if (m_canTabs)
            m.append(entry(QStringLiteral("newTab"), tr("在新标签页中打开"), QStringLiteral("plus")));
        m.append(entry(QStringLiteral("restoreAll"), tr("全部还原"), QStringLiteral("undo-2")));
        m.append(entry(QStringLiteral("emptyTrash"), tr("清空回收站"), QStringLiteral("trash")));
        m.append(separator());
        m += sectionMenu(QStringLiteral("recycleBin"));
        return m;
    }
    if (r.kind == QLatin1String("group"))
        return {entry(QStringLiteral("renameGroup"), tr("重命名"), QStringLiteral("pencil")),
                entry(QStringLiteral("deleteGroup"), tr("删除分组"), QStringLiteral("trash"))};
    if (r.kind == QLatin1String("place") || r.kind == QLatin1String("folder") || r.kind == QLatin1String("tile"))
        return folderMenu(r);
    return spaceMenu();
}

// Arke menu.rs:730 `folder_menu`: open in new tab / window / split | favorites (add or remove, move, group, rename,
// icon) | the place's own (hide, unmount, eject, forget) | terminal, file manager, paste, copy, copy path,
// properties | a tree folder's cut, copy, rename, delete
QVariantList SidebarModel::folderMenu(const Row &r) const
{
    QVariantList m;
    const bool favorite = r.favorite && r.depth == 0;
    const bool top = r.depth == 0;
    const bool placeRow = top && !favorite && r.kind == QLatin1String("place");
    if (!r.mounted) {
        // a volume not mounted, a location not connected: Dolphin's "挂载" (the owner's own feature)
        m.append(entry(QStringLiteral("mount"), r.url.isEmpty() ? tr("挂载") : tr("连接"), QStringLiteral("hard-drive")));
        if (!r.url.isEmpty())
            m.append(entry(QStringLiteral("rename"), tr("重命名"), QStringLiteral("pencil")));
        if (!r.url.isEmpty())
            m.append(entry(QStringLiteral("forget"), tr("从列表中移除"), QStringLiteral("circle-x")));
        else
            m.append(entry(QStringLiteral("hide"), tr("从侧边栏隐藏"), QStringLiteral("eye-off")));
        if (!r.url.isEmpty())
            m.append(entry(QStringLiteral("copyPath"), tr("复制路径"), QStringLiteral("clipboard")));
        return m;
    }
    if (m_canTabs)
        m.append(entry(QStringLiteral("newTab"), tr("在新标签页中打开"), QStringLiteral("plus")));
    if (m_canWindows)
        m.append(entry(QStringLiteral("newWindow"), tr("在新窗口中打开"), QStringLiteral("external-link")));
    if (m_canSplit)
        m.append(entry(QStringLiteral("split"), tr("在拆分窗格中打开"), QStringLiteral("panel-right")));
    if (!m.isEmpty())
        m.append(separator());

    // favorites: "Add" and "Remove" take the same row, so it stays put either way
    const bool isFav = favorite || m_fav.tiles().contains(r.path) || m_fav.list().contains(r.path)
                       || !m_fav.groupOf(r.path).isEmpty();
    if (!r.remote || !r.path.isEmpty())
        m.append(entry(QStringLiteral("pin"), isFav ? tr("从收藏夹中移除") : tr("添加到收藏夹"), QStringLiteral("pin")));
    if (favorite && m_fav.onTiles(r.path))
        m.append(entry(QStringLiteral("toList"), tr("移到下面的列表"), QStringLiteral("list")));
    else if (favorite && !m_fav.asList() && m_fav.tiles().size() < Favorites::max)
        m.append(entry(QStringLiteral("toTiles"), tr("移到磁贴"), QStringLiteral("layout-grid")));
    if (favorite) {
        // "Move to group ›" (groups.rs:619 `group_rows`)
        QVariantList groups;
        const QString in = m_fav.groupOf(r.path);
        for (const Favorites::Group &g : m_fav.groups()) {
            QVariantMap e = entry(QStringLiteral("group:") + g.name, g.name);
            e.insert(QStringLiteral("checkable"), true);
            e.insert(QStringLiteral("checked"), g.name == in);
            groups.append(e);
        }
        if (!in.isEmpty())
            groups.append(entry(QStringLiteral("group:"), tr("不分组")));
        groups.append(entry(QStringLiteral("newGroup"), tr("新建分组…")));
        QVariantMap sub = entry(QString(), tr("移到分组"), QStringLiteral("folder"));
        sub.insert(QStringLiteral("children"), groups);
        m.append(sub);
        // how the favorite looks (menu.rs:577 `look_rows`)
        m.append(entry(QStringLiteral("renameFavorite"), tr("重命名"), QStringLiteral("pencil")));
        m.append(entry(QStringLiteral("chooseIcon"), tr("更改图标…"), QStringLiteral("image")));
        int at = m_places.indexOfHref(placesHrefOf(r.path));
        if (at >= 0) {
            const UserPlaces::Entry e = m_places.entries().at(at);
            QString theme;
            favoriteIcon(r.path, e.icon, &theme);
            if (!theme.isEmpty())
                m.append(entry(QStringLiteral("resetIcon"), tr("还原默认图标"), QStringLiteral("rotate-ccw")));
        }
    } else if (placeRow && (!r.url.isEmpty() || r.remote)) {
        m.append(entry(QStringLiteral("rename"), tr("重命名"), QStringLiteral("pencil")));
    }
    // a place of This PC off the sidebar on its own (#670); "显示隐藏的项目" puts it back
    if (placeRow && r.section == QLatin1String("thisPc"))
        m.append(entry(QStringLiteral("hide"), tr("从侧边栏隐藏"), QStringLiteral("eye-off")));

    if (placeRow) {
        for (const Place &p : std::as_const(m_devices)) {
            if (p.path != r.path || p.path.isEmpty())
                continue;
            if (p.share || (p.bookmark && p.mounted))
                m.append(entry(QStringLiteral("disconnect"), tr("断开网络驱动器"), QStringLiteral("unplug")));
            if (p.ejectable && !p.remote)
                m.append(entry(QStringLiteral("log-out"), tr("弹出"), QStringLiteral("log-out")));
            else if (p.udisksMounted)
                m.append(entry(QStringLiteral("unmount"), tr("卸载"), QStringLiteral("log-out")));
            if (p.bookmark)
                m.append(entry(QStringLiteral("forget"), tr("从列表中移除"), QStringLiteral("circle-x")));
            break;
        }
    }
    m.append(separator());

    const bool gone = r.gone;
    if (!gone) {
        m.append(entry(QStringLiteral("terminal"), tr("在终端中打开"), QStringLiteral("terminal")));
        m.append(entry(QStringLiteral("otherFileManager"), tr("在文件管理器中打开"), QStringLiteral("folder-open")));
        if (m_canPaste)
            m.append(entry(QStringLiteral("paste"), tr("粘贴"), QStringLiteral("clipboard-paste")));
        // the folder itself to paste a copy of it; not a whole drive or share (menu.rs:922)
        if (!(placeRow && (r.drive || r.remote)))
            m.append(entry(QStringLiteral("copy"), tr("复制"), QStringLiteral("copy")));
    }
    m.append(entry(QStringLiteral("copyPath"), tr("复制路径"), QStringLiteral("clipboard")));
    if (!gone)
        m.append(entry(QStringLiteral("properties"), tr("属性"), QStringLiteral("info")));
    // a folder of the tree itself, as the file list's commands do (menu.rs:953)
    if (r.kind == QLatin1String("folder")) {
        m.append(separator());
        m.append(entry(QStringLiteral("cut"), tr("剪切"), QStringLiteral("scissors")));
        m.append(entry(QStringLiteral("renameFolder"), tr("重命名"), QStringLiteral("pencil")));
        QVariantMap del = entry(QStringLiteral("delete"), tr("删除"), QStringLiteral("trash"));
        del.insert(QStringLiteral("danger"), true);
        m.append(del);
    }
    // a favorite whose folder is gone keeps the rows that don't need it (menu.rs:561 `works_without_folder`)
    if (favorite && gone) {
        QVariantList keep;
        static const QStringList ok{QStringLiteral("pin"),        QStringLiteral("toList"),         QStringLiteral("toTiles"),
                                    QString(),                    QStringLiteral("renameFavorite"), QStringLiteral("chooseIcon"),
                                    QStringLiteral("resetIcon"), QStringLiteral("copyPath")};
        for (const QVariant &v : std::as_const(m)) {
            const QVariantMap e = v.toMap();
            if (!e.value(QStringLiteral("separator")).toBool() && ok.contains(e.value(QStringLiteral("id")).toString()))
                keep.append(e);
        }
        return keep;
    }
    return m;
}

// Arke sections.rs:282 `item_menu`: the Favorites heading's own rows, then Hide, Move up / down, the Recycle Bin's
// bottom-row switch, then the menu of the empty space
QVariantList SidebarModel::sectionMenu(const QString &section) const
{
    QVariantList m;
    if (section == QLatin1String("favorites")) {
        if (!m_fav.asList() || m_fav.hasRowForTiles()) {
            QVariantMap e = entry(QStringLiteral("asList"), tr("全部以列表显示"), QStringLiteral("list"));
            e.insert(QStringLiteral("checkable"), true);
            e.insert(QStringLiteral("checked"), m_fav.asList());
            m.append(e);
        }
        // Desktop, Downloads and the others taken off come back from here (#1081)
        bool missing = false;
        for (const Config::Known &k : m_cfg.known) {
            const QList<UserPlaces::Entry> all = favoriteEntries();
            missing = missing || std::none_of(all.cbegin(), all.cend(), [&](const UserPlaces::Entry &e) { return e.localPath() == k.path; });
        }
        if (missing)
            m.append(entry(QStringLiteral("defaults"), tr("加回默认文件夹"), QStringLiteral("rotate-ccw")));
    }
    m.append(entry(QStringLiteral("hideSection"), tr("隐藏“%1”").arg(sectionTitle(section)), QStringLiteral("eye-off")));
    QStringList shown;
    for (const QString &s : sectionOrder())
        if (!hiddenSections().contains(s) && !(s == QLatin1String("recycleBin") && recycleInFoot()))
            shown.append(s);
    const qsizetype at = shown.indexOf(section);
    if (at > 0)
        m.append(entry(QStringLiteral("moveUp"), tr("上移"), QStringLiteral("arrow-up")));
    if (at >= 0 && at + 1 < shown.size())
        m.append(entry(QStringLiteral("moveDown"), tr("下移"), QStringLiteral("arrow-down")));
    if (section == QLatin1String("recycleBin"))
        m.append(entry(QStringLiteral("toFoot"), recycleInFoot() ? tr("移到上面的列表") : tr("移到底部"), QStringLiteral("arrow-down")));
    m.append(separator());
    m += spaceMenu();
    return m;
}

// the menu of the sidebar's empty space (sections.rs:324): "显示隐藏的项目 ›" while something is hidden, "重置侧边栏区域"
// while the sections aren't as built, "展开到当前文件夹"
QVariantList SidebarModel::spaceMenu() const
{
    QVariantList m;
    QVariantList hidden;
    for (const QString &s : hiddenSections())
        hidden.append(entry(QStringLiteral("show:") + s, sectionTitle(s), sectionIcon(s)));
    for (const QString &p : hiddenPlaces()) {
        QString label = nameOf(p);
        for (const Place &d : std::as_const(m_devices))
            if (d.path == p || d.block == p)
                label = d.label;
        hidden.append(entry(QStringLiteral("showPlace:") + p, label, QStringLiteral("hard-drive")));
    }
    for (const UserPlaces::Entry &e : m_places.entries())
        if (e.device && e.hidden)
            for (const Place &d : std::as_const(m_devices))
                if (!d.device.isEmpty() && udiOf(d.device) == e.udi)
                    hidden.append(entry(QStringLiteral("showPlace:") + e.udi, d.label, QStringLiteral("hard-drive")));
    if (!hidden.isEmpty()) {
        QVariantMap sub = entry(QString(), tr("显示隐藏的项目"), QStringLiteral("eye"));
        sub.insert(QStringLiteral("children"), hidden);
        m.append(sub);
    }
    const bool builtin = hiddenSections().isEmpty() && sectionOrder() == builtinSections && recycleInFoot();
    if (!builtin)
        m.append(entry(QStringLiteral("resetSections"), tr("重置侧边栏区域"), QStringLiteral("rotate-ccw")));
    QVariantMap f = entry(QStringLiteral("follow"), tr("展开到当前文件夹"), QStringLiteral("folder-tree"));
    f.insert(QStringLiteral("checkable"), true);
    f.insert(QStringLiteral("checked"), follow());
    m.append(f);
    return m;
}

void SidebarModel::trigger(const QString &key, const QString &id)
{
    if (key == QLatin1String("rail") && id == QLatin1String("peek")) {
        setPeek(!peek());
        return;
    }
    // the rows every menu ends with: the empty space's
    if (id.startsWith(QLatin1String("show:"))) {
        QStringList h = hiddenSections();
        h.removeAll(id.mid(5));
        setList("hiddenSections", h);
        m_store.save();
        rebuild();
        return;
    }
    if (id.startsWith(QLatin1String("showPlace:"))) {
        const QString p = id.mid(10);
        QStringList h = hiddenPlaces();
        h.removeAll(p);
        setList("hiddenPlaces", h);
        m_store.save();
        if (p.startsWith(QLatin1String("/org/freedesktop/UDisks2/")) && m_places.setHidden(p, false))
            savePlaces();
        rebuild();
        return;
    }
    if (id == QLatin1String("resetSections")) {
        setList("hiddenSections", {});
        setList("sections", {});
        m_store.setUiValue(QStringLiteral("recyclePinned"), QJsonValue());
        m_store.save();
        emit sectionsChanged();
        rebuild();
        emit notice(tr("已重置侧边栏区域"), QStringLiteral("success"), false);
        return;
    }
    if (id == QLatin1String("follow")) {
        const bool on = !follow();
        m_store.setUiValue(QStringLiteral("follow"), on ? QJsonValue(true) : QJsonValue());
        m_store.save();
        emit followChanged();
        if (on)
            followCurrent();
        rebuild();
        return;
    }
    if (key.isEmpty() || key == QLatin1String("foot:recycle")) {
        if (key == QLatin1String("foot:recycle"))
            runSection(QStringLiteral("recycleBin"), id);
        return;
    }
    Row r;
    if (key.startsWith(QLatin1String("tile:")))
        r = tileRow(key.mid(5));
    else if (const Row *x = rowOf(key))
        r = *x;
    else
        return;
    if (r.kind == QLatin1String("heading") || r.kind == QLatin1String("home") || r.kind == QLatin1String("recycle")) {
        runSection(r.section, id);
        return;
    }
    if (r.kind == QLatin1String("group")) {
        if (id == QLatin1String("renameGroup"))
            emit renameRequested(key);
        else if (id == QLatin1String("deleteGroup")) {
            m_fav.deleteGroup(r.group);
            saveState();
            rebuild();
            emit notice(tr("已删除分组“%1”，其中的收藏仍在列表中").arg(r.group), QStringLiteral("info"), false);
        }
        return;
    }
    runFolder(r, id);
}

void SidebarModel::runSection(const QString &section, const QString &id)
{
    if (id == QLatin1String("asList")) {
        m_fav.setAsList(!m_fav.asList());
        saveState();
        emit tilesChanged();
        rebuild();
    } else if (id == QLatin1String("defaults")) {
        ensurePlacesFile();
        for (const Config::Known &k : std::as_const(m_cfg.known)) {
            const QString href = placesHrefOf(k.path);
            if (m_places.indexOfHref(href) >= 0)
                m_places.setHidden(href, false);
            else
                m_places.add(href, k.xdgTitle, QString());
        }
        savePlaces();
    } else if (id == QLatin1String("hideSection")) {
        if (section == QLatin1String("recycleBin")) {
            m_store.setUiValue(QStringLiteral("recyclePinned"), QJsonValue());
            emit sectionsChanged();
        }
        QStringList h = hiddenSections();
        if (!h.contains(section))
            h.append(section);
        setList("hiddenSections", h);
        m_store.save();
        rebuild();
        emit notice(tr("已隐藏%1").arg(sectionTitle(section)), QStringLiteral("info"), false);
    } else if (id == QLatin1String("moveUp") || id == QLatin1String("moveDown")) {
        moveByKey(QStringLiteral("h:") + section, id == QLatin1String("moveUp") ? -1 : 1);
    } else if (id == QLatin1String("toFoot")) {
        const bool pinned = recycleInFoot();
        m_store.setUiValue(QStringLiteral("recyclePinned"), pinned ? QJsonValue(true) : QJsonValue());
        QStringList h = hiddenSections();
        h.removeAll(QStringLiteral("recycleBin"));
        setList("hiddenSections", h);
        m_store.save();
        emit sectionsChanged();
        rebuild();
    } else if (id == QLatin1String("newTab")) {
        emit openInNewTab(m_cfg.trashDir);
    } else if (id == QLatin1String("emptyTrash")) {
        emit confirmRequested(QStringLiteral("foot:recycle"), id, tr("清空回收站？"), tr("其中的项目将永久删除，无法恢复。"), tr("清空回收站"));
    } else if (id == QLatin1String("emptyTrash:yes")) {
        emptyTrash();
    } else if (id == QLatin1String("restoreAll")) {
        emit confirmRequested(QStringLiteral("foot:recycle"), id, tr("全部还原？"), tr("所有项目将放回原位置。"), tr("全部还原"));
    } else if (id == QLatin1String("restoreAll:yes")) {
        restoreAll();
    }
}

void SidebarModel::runFolder(const Row &r, const QString &id)
{
    const QString path = r.path;
    if (id == QLatin1String("newTab"))
        emit openInNewTab(path);
    else if (id == QLatin1String("newWindow"))
        emit openInNewWindow(path);
    else if (id == QLatin1String("split"))
        emit openInSplit(path);
    else if (id == QLatin1String("mount"))
        mountAndOpen(r);
    else if (id == QLatin1String("pin")) {
        const bool isFav = m_fav.tiles().contains(path) || m_fav.list().contains(path) || !m_fav.groupOf(path).isEmpty();
        if (isFav)
            unpin(path, true);
        else
            pin(path);
    } else if (id == QLatin1String("toList")) {
        m_fav.moveToList(path);
        saveState();
        rebuild();
    } else if (id == QLatin1String("toTiles")) {
        m_fav.moveToTiles(path);
        saveState();
        rebuild();
    } else if (id.startsWith(QLatin1String("group:"))) {
        m_fav.moveToGroup(path, id.mid(6));
        saveState();
        rebuild();
    } else if (id == QLatin1String("newGroup")) {
        const QString name = m_fav.newGroup(path);
        saveState();
        rebuild();
        emit renameRequested(QStringLiteral("g:") + name); // its title at once a box to name it in
    } else if (id == QLatin1String("renameFavorite") || id == QLatin1String("rename") || id == QLatin1String("renameFolder")) {
        emit renameRequested(r.key);
    } else if (id == QLatin1String("chooseIcon")) {
        emit chooseIconRequested(path);
    } else if (id == QLatin1String("resetIcon")) {
        ensurePlacesFile();
        QString icon = QStringLiteral("inode-directory");
        for (const Config::Known &k : std::as_const(m_cfg.known))
            if (k.path == path)
                icon = k.icon == QLatin1String("monitor") ? QStringLiteral("user-desktop") : QStringLiteral("folder-") + k.xdgTitle.toLower();
        if (m_places.setIcon(placesHrefOf(path), icon))
            savePlaces();
    } else if (id == QLatin1String("hide")) {
        hidePlace(r);
    } else if (id == QLatin1String("eject")) {
        if (m_disks)
            m_disks->eject(path);
    } else if (id == QLatin1String("unmount")) {
        if (m_disks)
            m_disks->unmount(path);
    } else if (id == QLatin1String("disconnect")) {
        QUrl url(r.url);
        m_net->unmount(url);
    } else if (id == QLatin1String("forget")) {
        if (m_places.remove(r.url))
            savePlaces();
    } else if (id == QLatin1String("terminal")) {
        emit fileAction(QStringLiteral("terminal"), {path}, path, QString());
    } else if (id == QLatin1String("otherFileManager")) {
        // the desktop's other file manager, the first that opens folders after HX-Erabu (Arke platform/linux/shell.rs:238
        // `open_in_other_file_manager`)
        const MimeApps apps = MimeApps::fromEnvironment();
        for (const DesktopApp &a : apps.appsFor(QStringLiteral("inode/directory"))) {
            if (a.id.startsWith(QLatin1String("hx-erabu")))
                continue;
            for (const QStringList &line : MimeApps::commandLines(a, {path}))
                if (!line.isEmpty())
                    QProcess::startDetached(line.first(), line.mid(1), path);
            return;
        }
        emit notice(tr("没有找到其他文件管理器"), QStringLiteral("error"), false);
    } else if (id == QLatin1String("paste")) {
        emit fileAction(QStringLiteral("paste"), {}, path, QString());
    } else if (id == QLatin1String("copy") || id == QLatin1String("cut") || id == QLatin1String("properties")) {
        emit fileAction(id, {path}, path, QString());
    } else if (id == QLatin1String("copyPath")) {
        const QString text = r.path.isEmpty() ? QUrl(r.url).toDisplayString() : r.path;
        if (auto *cb = QGuiApplication::clipboard())
            cb->setText(text);
    } else if (id == QLatin1String("delete")) {
        emit fileAction(QStringLiteral("trash"), {path}, QString(), QString());
    }
}

void SidebarModel::pin(const QString &path)
{
    const Favorites::Placed went = m_fav.pin(path);
    if (went == Favorites::Already)
        return;
    ensurePlacesFile();
    const QString href = placesHrefOf(path);
    if (m_places.indexOfHref(href) >= 0)
        m_places.setHidden(href, false); // a system item hidden before comes back
    else
        m_places.add(href, favoriteDefault(path), QString());
    saveState();
    savePlaces();
    if (went == Favorites::List)
        emit notice(tr("磁贴已满，已添加到下方列表"), QStringLiteral("info"), false);
}

void SidebarModel::unpin(const QString &path, bool undoable)
{
    ensurePlacesFile();
    m_undoPlaces = m_places.toXml();
    m_undoFav = m_fav.toJson();
    m_fav.remove(path);
    m_places.remove(placesHrefOf(path));
    saveState();
    savePlaces();
    emit notice(tr("已从收藏夹中移除"), QStringLiteral("info"), undoable);
}

void SidebarModel::takeOff(const QString &key)
{
    QString path;
    if (key.startsWith(QLatin1String("tile:")))
        path = key.mid(5);
    else if (const Row *r = rowOf(key); r && r->favorite && r->depth == 0)
        path = r->path;
    if (!path.isEmpty())
        unpin(path, true);
}

void SidebarModel::undoTakeOff()
{
    if (m_undoPlaces.isEmpty())
        return;
    UserPlaces p;
    if (!p.parse(m_undoPlaces))
        return;
    m_places = p;
    m_fav.fromJson(m_undoFav);
    m_undoPlaces.clear();
    saveState();
    savePlaces();
}

void SidebarModel::hidePlace(const Row &r)
{
    const QString id = r.path.isEmpty() ? r.block : r.path;
    // a device Dolphin lists is hidden there too (its <separator>'s IsHidden)
    QString device;
    for (const Place &p : std::as_const(m_devices))
        if ((!p.path.isEmpty() && p.path == r.path) || (!p.block.isEmpty() && p.block == r.block))
            device = p.device;
    const QString udi = device.isEmpty() ? QString() : udiOf(device);
    if (!udi.isEmpty() && m_places.indexOfDevice(udi) >= 0) {
        m_places.setHidden(udi, true);
        savePlaces();
    } else {
        QStringList h = hiddenPlaces();
        if (!h.contains(id))
            h.append(id);
        setList("hiddenPlaces", h);
        m_store.save();
    }
    rebuild();
}

QString SidebarModel::renameText(const QString &key) const
{
    if (key.startsWith(QLatin1String("g:")))
        return key.mid(2);
    const Row *r = rowOf(key);
    if (key.startsWith(QLatin1String("tile:")))
        return tileRow(key.mid(5)).label;
    return r ? r->label : QString();
}

bool SidebarModel::rename(const QString &key, const QString &text)
{
    const QString name = cleanName(text);
    if (key.startsWith(QLatin1String("g:"))) {
        if (!m_fav.renameGroup(key.mid(2), name))
            return false;
        saveState();
        rebuild();
        return true;
    }
    Row r;
    if (key.startsWith(QLatin1String("tile:")))
        r = tileRow(key.mid(5));
    else if (const Row *x = rowOf(key))
        r = *x;
    else
        return false;
    if (r.favorite && r.depth == 0) {
        // the name is the places file's title; empty brings the default back (place_names.rs:308 `set_name`)
        ensurePlacesFile();
        QString title = name.isEmpty() ? favoriteDefault(r.path) : name;
        for (const Config::Known &k : std::as_const(m_cfg.known))
            if (k.path == r.path && title == k.label)
                title = k.xdgTitle; // KDE's own name, which reads as Arke's
        if (!m_places.rename(placesHrefOf(r.path), title))
            return false;
        return savePlaces();
    }
    if (r.kind == QLatin1String("folder")) {
        if (name.isEmpty() || name == r.label || name.contains(QLatin1Char('/')))
            return false;
        emit fileAction(QStringLiteral("rename"), {r.path}, QString(), name);
        m_listings.remove(QFileInfo(r.path).absolutePath());
        m_rebuildSoon.start();
        return true;
    }
    if (!r.url.isEmpty() && m_places.indexOfHref(r.url) >= 0) {
        if (!m_places.rename(r.url, name.isEmpty() ? netLabel(QUrl(r.url)) : name))
            return false;
        savePlaces();
        loadDevices();
        return true;
    }
    // a network place that is no bookmark: a name of Arke's own (place_names.rs:278 `rename_place`)
    QJsonObject names = m_store.uiValue(QStringLiteral("placeNames")).toObject();
    const QString id = r.path.isEmpty() ? r.url : r.path;
    if (name.isEmpty())
        names.remove(id);
    else
        names.insert(id, name);
    m_store.setUiValue(QStringLiteral("placeNames"), names.isEmpty() ? QJsonValue() : QJsonValue(names));
    m_store.save();
    rebuild();
    return true;
}

// --- drops ---

QVariantMap SidebarModel::dropTarget(const QString &key) const
{
    const QString a = dropAction(key, false, false);
    if (a.isEmpty() || a == QLatin1String("add"))
        return {{QStringLiteral("kind"), a}, {QStringLiteral("path"), QString()}};
    if (a == QLatin1String("trash"))
        return {{QStringLiteral("kind"), QStringLiteral("trash")}, {QStringLiteral("path"), m_cfg.trashDir}};
    const Row r = key.startsWith(QLatin1String("tile:")) ? tileRow(key.mid(5)) : *rowOf(key);
    return {{QStringLiteral("kind"), QStringLiteral("folder")}, {QStringLiteral("path"), r.path}};
}

QString SidebarModel::dropAction(const QString &key, bool shift, bool ctrl) const
{
    if (key.startsWith(QLatin1String("h:favorites")) || key.startsWith(QLatin1String("g:"))
        || key.startsWith(QLatin1String("ge:")) || key == QLatin1String("tiles:gap"))
        return QStringLiteral("add");
    if (key == QLatin1String("recycle") || key == QLatin1String("foot:recycle"))
        return shift ? QStringLiteral("delete") : QStringLiteral("trash");
    Row r;
    if (key.startsWith(QLatin1String("tile:")))
        r = tileRow(key.mid(5));
    else if (const Row *x = rowOf(key))
        r = *x;
    else
        return {};
    if (r.path.isEmpty() || !r.mounted || r.gone)
        return {};
    // Ctrl copies, Shift moves, else a move on the same file system and a copy across (Explorer's rule, Arke
    // explorer/drop_policy.rs)
    if (ctrl)
        return QStringLiteral("copy");
    if (shift)
        return QStringLiteral("move");
    return QStringLiteral("auto");
}

void SidebarModel::drop(const QString &key, const QStringList &paths, const QString &action, int at)
{
    if (paths.isEmpty())
        return;
    if (action == QLatin1String("add")) {
        QStringList folders;
        for (const QString &p : paths)
            if (QFileInfo(p).isDir())
                folders.append(p);
        for (const QString &p : std::as_const(folders)) {
            pin(p);
            if (key.startsWith(QLatin1String("g:")) || key.startsWith(QLatin1String("ge:")))
                m_fav.moveToGroup(p, key.section(QLatin1Char(':'), 1));
            else if (key == QLatin1String("tiles:gap") && at >= 0)
                m_fav.moveTile(p, at);
        }
        saveState();
        rebuild();
        return;
    }
    if (action == QLatin1String("trash") || action == QLatin1String("delete")) {
        emit fileAction(action == QLatin1String("trash") ? QStringLiteral("trash") : QStringLiteral("delete"), paths, QString(), QString());
        return;
    }
    Row r;
    if (key.startsWith(QLatin1String("tile:")))
        r = tileRow(key.mid(5));
    else if (const Row *x = rowOf(key))
        r = *x;
    else
        return;
    if (r.path.isEmpty())
        return;
    QString how = action;
    if (how == QLatin1String("auto")) {
        // a move within one file system, a copy onto another
        const QStorageInfo to(r.path);
        const QStorageInfo from(paths.first());
        how = to.device() == from.device() ? QStringLiteral("move") : QStringLiteral("copy");
    }
    emit fileAction(QStringLiteral("transfer"), paths, r.path, how);
}

void SidebarModel::addFavorites(const QStringList &paths)
{
    drop(QStringLiteral("h:favorites"), paths, QStringLiteral("add"));
}

QStringList SidebarModel::favoritePaths() const
{
    QStringList out;
    for (const QVariant &t : tiles())
        out.append(t.toMap().value(QStringLiteral("path")).toString());
    for (const UserPlaces::Entry &e : favoriteEntries()) {
        const QString p = e.localPath();
        if (!p.isEmpty() && !out.contains(p))
            out.append(p);
    }
    return out;
}

void SidebarModel::setFavorite(const QString &path, bool on)
{
    if (path.isEmpty() || favoritePaths().contains(path) == on)
        return;
    if (on)
        addFavorites({path});
    else
        unpin(path, true);
}

bool SidebarModel::setFavoriteIcon(const QString &path, const QString &file)
{
    const QString local = file.startsWith(QLatin1String("file:")) ? QUrl(file).toLocalFile() : file;
    // one that can't be drawn, or isn't on this computer's disks, changes nothing and is said (sidebar/actions.rs:31)
    bool remote = under(local, m_cfg.gvfsRoot);
    for (const Place &p : std::as_const(m_devices))
        remote = remote || (p.remote && !p.path.isEmpty() && under(local, p.path));
    if (local.isEmpty() || remote || !QImageReader(local).canRead()) {
        emit notice(tr("这个文件不能用作图标。请选择保存在这台电脑上的图标或图片。"), QStringLiteral("error"), false);
        return false;
    }
    ensurePlacesFile();
    if (!m_places.setIcon(placesHrefOf(path), local))
        return false;
    return savePlaces();
}

void SidebarModel::moveTile(const QString &path, int to)
{
    m_fav.moveTile(path, to);
    saveState();
    emit tilesChanged();
}

void SidebarModel::moveListRow(const QString &key, int toRow)
{
    const Row *r = rowOf(key);
    if (!r || !r->favorite || r->depth != 0)
        return;
    // the place it takes: before the favorite now at toRow, in the places file's order
    QString before;
    for (int i = toRow; i < m_rows.size(); ++i)
        if (m_rows[i].favorite && m_rows[i].depth == 0 && m_rows[i].key != key) {
            before = m_rows[i].path;
            break;
        }
    ensurePlacesFile();
    const QString path = r->path;
    const int at = before.isEmpty() ? -1 : m_places.indexOfHref(placesHrefOf(before));
    if (m_places.move(placesHrefOf(path), at))
        savePlaces();
}

bool SidebarModel::moveGroupOnto(const QString &key, const QString &overKey)
{
    if (!key.startsWith(QLatin1String("g:")))
        return false;
    QString target;
    if (overKey.startsWith(QLatin1String("g:")) || overKey.startsWith(QLatin1String("ge:")))
        target = overKey.section(QLatin1Char(':'), 1);
    else if (const Row *r = rowOf(overKey))
        target = r->group;
    const QString name = key.mid(2);
    if (target.isEmpty() || target == name)
        return false;
    const QList<Favorites::Group> g = m_fav.groups();
    for (qsizetype i = 0; i < g.size(); ++i)
        if (g[i].name == target) {
            m_fav.moveGroup(name, int(i));
            saveState();
            rebuild();
            return true;
        }
    return false;
}

bool SidebarModel::moveByKey(const QString &key, int delta)
{
    if (key.startsWith(QLatin1String("h:")) || key == QLatin1String("home") || key == QLatin1String("recycle")) {
        const Row *r = rowOf(key);
        const QString section = r ? r->section : key.mid(2);
        QStringList order = sectionOrder();
        QStringList shown;
        for (const QString &s : order)
            if (!hiddenSections().contains(s) && !(s == QLatin1String("recycleBin") && recycleInFoot()))
                shown.append(s);
        const qsizetype at = shown.indexOf(section);
        const qsizetype to = at + delta;
        if (at < 0 || to < 0 || to >= shown.size())
            return false;
        const QString other = shown[to];
        order.swapItemsAt(order.indexOf(section), order.indexOf(other));
        setList("sections", order);
        m_store.save();
        rebuild();
        return true;
    }
    if (key.startsWith(QLatin1String("g:"))) {
        const QList<Favorites::Group> g = m_fav.groups();
        for (qsizetype i = 0; i < g.size(); ++i)
            if (g[i].name == key.mid(2)) {
                if (i + delta < 0 || i + delta >= g.size())
                    return false;
                m_fav.moveGroup(g[i].name, int(i + delta));
                saveState();
                rebuild();
                return true;
            }
        return false;
    }
    if (key.startsWith(QLatin1String("tile:"))) {
        const QStringList t = m_fav.tiles();
        const qsizetype at = t.indexOf(key.mid(5));
        if (at < 0 || at + delta < 0 || at + delta >= t.size())
            return false;
        moveTile(key.mid(5), int(at + delta));
        return true;
    }
    const Row *r = rowOf(key);
    if (!r || !r->favorite || r->depth != 0)
        return false;
    // among the favorites of its group, or among the ungrouped ones
    QStringList peers = r->group.isEmpty() ? m_fav.list() : QStringList();
    for (const Favorites::Group &g : m_fav.groups())
        if (g.name == r->group)
            peers = g.items;
    const qsizetype at = peers.indexOf(r->path);
    if (at < 0 || at + delta < 0 || at + delta >= peers.size())
        return false;
    ensurePlacesFile();
    const QString target = peers[at + delta];
    int idx = m_places.indexOfHref(placesHrefOf(target));
    if (delta > 0)
        idx += 1;
    if (idx >= m_places.entries().size())
        idx = -1;
    if (m_places.move(placesHrefOf(r->path), idx))
        savePlaces();
    return true;
}

// --- network ---

QVariantList SidebarModel::netProtocols() const
{
    // a shared folder only where gio can mount one (net_dialog.rs:96 `offered`)
    QVariantList out;
    if (NetMounts::canMount())
        out.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("smb")}, {QStringLiteral("text"), tr("共享文件夹")}});
    out.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("sftp")}, {QStringLiteral("text"), QStringLiteral("SFTP")}});
    out.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("webdav")}, {QStringLiteral("text"), QStringLiteral("WebDAV")}});
    out.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("ftp")}, {QStringLiteral("text"), QStringLiteral("FTP")}});
    return out;
}

QString SidebarModel::addNetworkPlace(const QVariantMap &form, const QString &password)
{
    NetForm f;
    f.protocol = form.value(QStringLiteral("protocol")).toString();
    f.folder = form.value(QStringLiteral("folder")).toString();
    f.host = form.value(QStringLiteral("host")).toString();
    f.port = form.value(QStringLiteral("port")).toString();
    f.path = form.value(QStringLiteral("path")).toString();
    f.user = form.value(QStringLiteral("user")).toString();
    const NetTarget t = netTarget(f);
    if (!t.error.isEmpty())
        return t.error;
    // saved to the sidebar as Dolphin's "Add Network Folder" saves one, then connected
    ensurePlacesFile();
    const QString href = t.url.toString(QUrl::FullyEncoded);
    if (m_places.indexOfHref(href) < 0)
        m_places.add(href, netLabel(t.url), QStringLiteral("folder-remote"));
    else
        m_places.setHidden(href, false);
    savePlaces(); // listed under Network before gio answers
    m_pendingOpen = t.url.toString();
    m_net->mount(t.url, f.user, password);
    return {};
}

void SidebarModel::signIn(const QString &url, const QString &user, const QString &password)
{
    m_pendingOpen = QUrl(url).toString();
    m_net->mount(QUrl(url), user, password);
}

// --- the Recycle Bin ---

void SidebarModel::emptyTrash()
{
    const QString trash = QFileInfo(m_cfg.trashDir).absolutePath();
    bool ok = true;
    for (const char *sub : {"files", "info", "expunged"}) {
        QDir d(trash + QLatin1Char('/') + QLatin1String(sub));
        if (!d.exists())
            continue;
        for (const QFileInfo &fi : d.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
            ok = (fi.isDir() && !fi.isSymLink() ? QDir(fi.absoluteFilePath()).removeRecursively() : QFile::remove(fi.absoluteFilePath())) && ok;
    }
    QFile::remove(trash + QStringLiteral("/directorysizes"));
    emit notice(ok ? tr("回收站已清空") : tr("有些项目无法永久删除"), ok ? QStringLiteral("success") : QStringLiteral("error"), false);
}

void SidebarModel::restoreAll()
{
    const QString trash = QFileInfo(m_cfg.trashDir).absolutePath();
    const QDir info(trash + QStringLiteral("/info"));
    int done = 0, failed = 0;
    for (const QFileInfo &fi : info.entryInfoList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        QString original;
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("Path="))
                original = QUrl::fromPercentEncoding(line.mid(5).trimmed());
        f.close();
        if (original.isEmpty()) {
            ++failed;
            continue;
        }
        if (!original.startsWith(QLatin1Char('/')))
            original = QFileInfo(trash).absolutePath() + QLatin1Char('/') + original;
        TrashedItem item;
        item.originalPath = original;
        item.trashedPath = trash + QStringLiteral("/files/") + fi.completeBaseName();
        item.infoPath = fi.absoluteFilePath();
        if (Trash::restore(item))
            ++done;
        else
            ++failed;
    }
    emit notice(failed ? tr("已还原 %1 个项目；%2 个无法还原").arg(done).arg(failed) : tr("已还原 %1 个项目").arg(done),
                failed ? QStringLiteral("error") : QStringLiteral("success"), false);
}

} // namespace erabu
