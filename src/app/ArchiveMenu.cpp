#include "ArchiveMenu.h"

#include "ArchiveBrowser.h"
#include "ArchiveTasks.h"
#include "archive/ArchiveEngine.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

// the table below names only the fields each action sets (C++20 designated initializers)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

namespace erabu {

namespace a = archive;

DetectCache::DetectCache(int waitMs, QObject *parent) : QObject(parent), m_waitMs(waitMs) {}

std::optional<bool> DetectCache::isArchive(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.isFile())
        return false;
    const qint64 size = fi.size(), mtime = fi.lastModified().toMSecsSinceEpoch();
    if (const auto it = m_items.constFind(path); it != m_items.cend() && it->size == size && it->mtime == mtime)
        return it->pending ? std::nullopt : std::optional<bool>(it->archive);

    // Quick reads a few KiB (head, tail, the mp4 / mkv box layout) on a worker; the menu waits m_waitMs at most
    m_items.insert(path, Item{size, mtime, true, false});
    ++m_reads;
    QFuture<bool> f = QtConcurrent::run([path] { return a::detect(path, a::DetectDepth::Quick).isArchive(); });
    QElapsedTimer t;
    t.start();
    while (!f.isFinished() && t.elapsed() < m_waitMs)
        QThread::msleep(1);
    if (f.isFinished()) {
        m_items[path] = Item{size, mtime, false, f.result()};
        return f.result();
    }
    auto *watch = new QFutureWatcher<bool>(this);
    connect(watch, &QFutureWatcher<bool>::finished, this, [this, watch, path, size, mtime] {
        watch->deleteLater();
        const auto it = m_items.find(path);
        if (it != m_items.end() && it->size == size && it->mtime == mtime)
            *it = Item{size, mtime, false, watch->result()};
    });
    watch->setFuture(f);
    return std::nullopt;
}

QStringList findHiddenArchives(const QStringList &files)
{
    QStringList out;
    for (const QString &f : files) {
        if (!QFileInfo(f).isFile())
            continue;
        if (a::detect(f, a::DetectDepth::Quick).isArchive() || a::detect(f, a::DetectDepth::Deep).isArchive())
            out.append(f);
    }
    return out;
}

QStringList archiveMimeTypes()
{
    return {QStringLiteral("application/zip"), QStringLiteral("application/x-7z-compressed"), QStringLiteral("application/vnd.rar"),
            QStringLiteral("application/x-rar"), QStringLiteral("application/x-tar"), QStringLiteral("application/x-compressed-tar"),
            QStringLiteral("application/x-bzip-compressed-tar"), QStringLiteral("application/x-bzip2-compressed-tar"),
            QStringLiteral("application/x-xz-compressed-tar"), QStringLiteral("application/x-zstd-compressed-tar"),
            QStringLiteral("application/x-lzma-compressed-tar"), QStringLiteral("application/x-lz4-compressed-tar"),
            QStringLiteral("application/x-lzip-compressed-tar"), QStringLiteral("application/gzip"), QStringLiteral("application/x-bzip2"),
            QStringLiteral("application/x-xz"), QStringLiteral("application/zstd"), QStringLiteral("application/x-lzma"),
            QStringLiteral("application/x-cpio"), QStringLiteral("application/x-iso9660-image"), QStringLiteral("application/x-cd-image"),
            QStringLiteral("application/vnd.ms-cab-compressed"), QStringLiteral("application/x-arj"), QStringLiteral("application/x-lha"),
            QStringLiteral("application/x-lzh-compressed"), QStringLiteral("application/x-hx-erabu-volume")};
}

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("ArchiveMenu", text);
}

constexpr MenuTargets T(MenuTarget t)
{
    return MenuTargets(t);
}

constexpr int kDetectAtMost = 8; // a bigger selection is judged by MIME type and name only

} // namespace

void addArchiveActions(MenuRegistry &r, ArchiveBrowser &browser, DetectCache &cache)
{
    const QStringList mimes = archiveMimeTypes();
    // every selected item is an archive file (cheap checks first; the detect only for what they leave open)
    const auto archives = [&browser, &cache, mimes](const MenuContext &c) {
        if (c.items.isEmpty() || c.inArchive)
            return false;
        const bool detect = c.items.size() <= kDetectAtMost;
        return std::all_of(c.items.begin(), c.items.end(), [&](const MenuItemInfo &i) {
            if (i.isDir)
                return false;
            if (MenuRegistry::mimeMatches(i.mime, mimes) || browser.isForced(i.path)
                || a::guessFromName(QFileInfo(i.path).fileName()) != a::Format::Unknown)
                return true;
            return detect && cache.isArchive(i.path).value_or(false);
        });
    };
    const auto firstName = [](const MenuContext &c) { return c.items.isEmpty() ? QString() : QFileInfo(c.items.constFirst().path).fileName(); };

    // ---- on disk
    r.add({.id = QStringLiteral("archive.open"), .text = tr("打开为文件夹"), .icon = QStringLiteral("package"),
           .group = MenuGroup::Archive, .order = 0, .targets = T(MenuTarget::File), .visible = archives,
           .run = [&browser](const MenuContext &c, const QString &) { browser.openAsFolder(c.items.constFirst().path); }});
    r.add({.id = QStringLiteral("archive.extractHere"), .text = tr("解压到这里"), .icon = QStringLiteral("download"),
           .group = MenuGroup::Archive, .order = 1, .targets = kAnyItem, .visible = archives,
           .run = [&browser](const MenuContext &c, const QString &) { browser.extractWhole(c.paths(), QStringLiteral("here")); },
           .label = {}});
    r.add({.id = QStringLiteral("archive.extractSubdir"), .text = tr("解压到同名文件夹"), .icon = QStringLiteral("folder-plus"),
           .group = MenuGroup::Archive, .order = 2, .targets = kAnyItem, .visible = archives,
           .run = [&browser](const MenuContext &c, const QString &) { browser.extractWhole(c.paths(), QStringLiteral("subdir")); },
           .label = [firstName](const MenuContext &c) {
               return c.items.size() == 1 ? tr("解压到 “%1/”").arg(archiveFolderName(firstName(c))) : tr("各自解压到同名文件夹");
           }});
    r.add({.id = QStringLiteral("archive.extractTo"), .text = tr("解压到…"), .icon = QStringLiteral("folder-open"),
           .group = MenuGroup::Archive, .order = 3, .targets = T(MenuTarget::File), .visible = archives,
           .run = [&browser](const MenuContext &c, const QString &) { browser.askDestination(c.items.constFirst().path); }});

    // ---- inside the open archive
    const auto inside = [&browser](const MenuContext &c) { return c.inArchive && browser.contains(c.folder); };
    const auto archiveDir = [&browser] { return QFileInfo(browser.archive()).absolutePath(); };
    r.add({.id = QStringLiteral("archive.preview"), .text = tr("预览"), .icon = QStringLiteral("eye"), .shortcut = QStringLiteral("Space"),
           .group = MenuGroup::Open, .order = 2, .targets = T(MenuTarget::File), .visible = inside,
           .run = [&browser](const MenuContext &c, const QString &) { browser.preview(c.items.constFirst().path); },
           .where = MenuWhere::InArchive});
    r.add({.id = QStringLiteral("archive.extractSelectedHere"), .text = tr("解压选中的到包旁边"), .icon = QStringLiteral("download"),
           .group = MenuGroup::Archive, .order = 0, .targets = kAnyItem, .visible = inside,
           .run = [&browser, archiveDir](const MenuContext &c, const QString &) { browser.extractSelected(c.paths(), archiveDir()); },
           .where = MenuWhere::InArchive});
    r.add({.id = QStringLiteral("archive.extractSelectedTo"), .text = tr("解压选中的到…"), .icon = QStringLiteral("folder-open"),
           .group = MenuGroup::Archive, .order = 1, .targets = kAnyItem, .visible = inside,
           .run = [&browser](const MenuContext &c, const QString &) { browser.askDestination(browser.archive(), c.paths()); },
           .where = MenuWhere::InArchive});
    r.add({.id = QStringLiteral("archive.extractAllHere"), .text = tr("整个包解压到包旁边"), .icon = QStringLiteral("download"),
           .group = MenuGroup::Archive, .order = 2, .targets = T(MenuTarget::Empty), .visible = inside,
           .run = [&browser](const MenuContext &, const QString &) { browser.extractWhole({browser.archive()}, QStringLiteral("here")); },
           .where = MenuWhere::InArchive});
    r.add({.id = QStringLiteral("archive.extractAllSubdir"), .text = tr("整个包解压到同名文件夹"), .icon = QStringLiteral("folder-plus"),
           .group = MenuGroup::Archive, .order = 3, .targets = T(MenuTarget::Empty), .visible = inside,
           .run = [&browser](const MenuContext &, const QString &) { browser.extractWhole({browser.archive()}, QStringLiteral("subdir")); },
           .label = [&browser](const MenuContext &) { return tr("整个包解压到 “%1/”").arg(archiveFolderName(browser.archiveName())); },
           .where = MenuWhere::InArchive});
}

} // namespace erabu
