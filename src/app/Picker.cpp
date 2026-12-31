#include "Picker.h"

#include "DesktopFiles.h"
#include "IconTheme.h"
#include "Mounts.h"

#include <QDesktopServices>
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
    connect(&m_configWatch, &QFileSystemWatcher::directoryChanged, this, [this] {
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

void Picker::loadPlaces()
{
    QVariantList out;
    out.append(placeItem(tr("最近"), QStringLiteral("recent:///"), QStringLiteral("clock"), QStringLiteral("recent")));
    QList<Place> places = readPlaces(placesFile());
    if (places.isEmpty()) {
        for (auto loc : {QStandardPaths::HomeLocation, QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation,
                         QStandardPaths::DownloadLocation, QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation,
                         QStandardPaths::MoviesLocation}) {
            const QString p = QStandardPaths::writableLocation(loc);
            if (QFileInfo(p).isDir())
                places.append({QStandardPaths::displayName(loc), p, QString(), true});
        }
        places.append({tr("根目录"), QStringLiteral("/"), QStringLiteral("folder-root"), true});
    }
    for (const Place &p : std::as_const(places)) {
        QString icon = lucideFor(p.icon, p.path);
        if (p.path == QDir::homePath())
            icon = QStringLiteral("house");
        out.append(placeItem(p.label, p.path, icon, QStringLiteral("place")));
    }
    if (out != m_places) {
        m_places = out;
        emit placesChanged();
    }
}

void Picker::loadDevices()
{
    QVariantList out;
    for (const Mount &m : currentMounts())
        out.append(placeItem(m.label, m.path, QStringLiteral("usb"), QStringLiteral("device")));
    if (out != m_devices) {
        m_devices = out;
        emit devicesChanged();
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

void Picker::sortBy(const QString &key, bool ascending)
{
    m_files.sortBy(key, ascending);
    m_view.sort = key;
    m_view.ascending = ascending;
    m_store.setFolderView(folder(), m_view);
}

} // namespace erabu
