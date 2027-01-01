#include "ArchiveMenu.h"

#include "ArchiveBrowser.h"
#include "ArchiveTasks.h"
#include "FileActions.h"
#include "PeerFolder.h"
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

void addArchiveActions(MenuRegistry &r, DetectCache &cache)
{
    const QStringList mimes = archiveMimeTypes();
    // the pane the menu was asked in
    const auto B = [](const MenuContext &c) { return ArchiveBrowser::forFolder(c.folder); };
    const auto forced = [](const QString &path) {
        const QList<ArchiveBrowser *> all = ArchiveBrowser::all();
        return std::any_of(all.begin(), all.end(), [&path](ArchiveBrowser *b) { return b->isForced(path); });
    };
    // every selected item is an archive file (cheap checks first; the detect only for what they leave open)
    const auto archives = [&cache, mimes, forced](const MenuContext &c) {
        if (c.items.isEmpty() || c.inArchive)
            return false;
        const bool detect = c.items.size() <= kDetectAtMost;
        return std::all_of(c.items.begin(), c.items.end(), [&](const MenuItemInfo &i) {
            if (i.isDir)
                return false;
            if (MenuRegistry::mimeMatches(i.mime, mimes) || forced(i.path)
                || a::guessFromName(QFileInfo(i.path).fileName()) != a::Format::Unknown)
                return true;
            return detect && cache.isArchive(i.path).value_or(false);
        });
    };
    const auto firstName = [](const MenuContext &c) { return c.items.isEmpty() ? QString() : QFileInfo(c.items.constFirst().path).fileName(); };

    // ---- on disk, as Arke's item menu has them (explorer/menu/build.rs:820-915): "作为文件夹打开" right after 打开,
    // then "解压到“X/”" (several: "分别解压到各自的文件夹") and "解压到当前文件夹"; Windows' trailing \ is / here
    r.add({.id = QStringLiteral("archive.open"), .text = tr("作为文件夹打开"), .icon = QStringLiteral("package"),
           .group = MenuGroup::Open, .order = 1, .targets = T(MenuTarget::File), .visible = archives,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->openAsFolder(c.items.constFirst().path);
           }});
    r.add({.id = QStringLiteral("archive.extractSubdir"), .text = tr("分别解压到各自的文件夹"), .icon = QStringLiteral("folder-plus"),
           .group = MenuGroup::Archive, .order = 1, .targets = kAnyItem, .visible = archives,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->extractWhole(c.paths(), QStringLiteral("subdir"));
           },
           .label = [firstName](const MenuContext &c) {
               return c.items.size() == 1 ? tr("解压到“%1/”").arg(archiveFolderName(firstName(c))) : tr("分别解压到各自的文件夹");
           }});
    r.add({.id = QStringLiteral("archive.extractHere"), .text = tr("解压到当前文件夹"), .icon = QStringLiteral("download"),
           .group = MenuGroup::Archive, .order = 2, .targets = kAnyItem, .visible = archives,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->extractWhole(c.paths(), QStringLiteral("here"));
           },
           .label = {}});
    // HX-Erabu's own (the owner's archive context menu): pick the folder
    r.add({.id = QStringLiteral("archive.extractTo"), .text = tr("解压到…"), .icon = QStringLiteral("folder-open"),
           .group = MenuGroup::Archive, .order = 3, .targets = T(MenuTarget::File), .visible = archives,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->askDestination(c.items.constFirst().path);
           }});
    // split view: each archive into a new folder of its own in the other pane's folder (Arke #1501,
    // menu/build.rs:958-966, menu/archive.rs extract_to_peer)
    r.add({.id = QStringLiteral("archive.extractToPeer"), .text = tr("解压到另一个窗格"), .icon = QStringLiteral("columns-2"),
           .group = MenuGroup::Archive, .order = 4, .targets = kAnyItem,
           .visible = [archives](const MenuContext &c) { return archives(c) && !peerFolderOf(c.folder).isEmpty(); },
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->extractEachInto(c.paths(), peerFolderOf(c.folder));
           }});

    // ---- inside the open archive
    // 预览 and the two 解压选中的 rows are HX-Erabu's (the owner's archive context menu); Arke takes items out by
    // copy and paste, which 复制 / 粘贴 do here too (FileActions routes them to ArchiveBrowser::takeOut)
    const auto inside = [B](const MenuContext &c) { ArchiveBrowser *b = B(c); return c.inArchive && b && b->contains(c.folder); };
    r.add({.id = QStringLiteral("archive.preview"), .text = tr("预览"), .icon = QStringLiteral("eye"), .shortcut = QStringLiteral("Space"),
           .group = MenuGroup::Open, .order = 2, .targets = T(MenuTarget::File), .visible = inside,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->preview(c.items.constFirst().path);
           },
           .where = MenuWhere::InArchive});
    r.add({.id = QStringLiteral("archive.extractSelectedHere"), .text = tr("解压选中的到包旁边"), .icon = QStringLiteral("download"),
           .group = MenuGroup::Archive, .order = 0, .targets = kAnyItem, .visible = inside,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->extractSelected(c.paths(), QFileInfo(b->archive()).absolutePath());
           },
           .where = MenuWhere::InArchive});
    r.add({.id = QStringLiteral("archive.extractSelectedTo"), .text = tr("解压选中的到…"), .icon = QStringLiteral("folder-open"),
           .group = MenuGroup::Archive, .order = 1, .targets = kAnyItem, .visible = inside,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->askDestination(b->archive(), c.paths());
           },
           .where = MenuWhere::InArchive});
    // the background: all of it into a new folder beside the archive, as File Explorer's "Extract all" (Arke
    // explorer/menu/build.rs:775-781 ExtractAll; the toolbar's 解压 does the same)
    r.add({.id = QStringLiteral("archive.extractAll"), .text = tr("解压"), .icon = QStringLiteral("package"),
           .group = MenuGroup::Archive, .order = 2, .targets = T(MenuTarget::Empty), .visible = inside,
           .run = [B](const MenuContext &c, const QString &) {
               if (ArchiveBrowser *b = B(c))
                   b->extractAll();
           },
           .label = [B](const MenuContext &c) {
               ArchiveBrowser *b = B(c);
               return tr("解压到“%1/”").arg(archiveFolderName(b ? b->archiveName() : QString()));
           },
           .where = MenuWhere::InArchive});
}

void connectArchiveEditing(FileActions &actions)
{
    // a folder inside an archive some pane has open; a path there that is a folder
    actions.setArchiveView([](const QString &folder) { return ArchiveBrowser::holding(folder) != nullptr; },
                           [](const QString &path) {
                               ArchiveBrowser *b = ArchiveBrowser::holding(path);
                               return b && b->isFolder(path);
                           });
    FileActions::ArchiveEditor e;
    e.changeable = [](const QString &folder) {
        ArchiveBrowser *b = ArchiveBrowser::holding(folder);
        return b && b->changeable();
    };
    e.remove = [](const QStringList &paths) {
        if (ArchiveBrowser *b = ArchiveBrowser::holding(paths.value(0)))
            b->removeItems(paths);
    };
    e.rename = [](const QString &path, const QString &name) {
        if (ArchiveBrowser *b = ArchiveBrowser::holding(path))
            b->renameItem(path, name);
    };
    // what a change put in or renamed is selected once the zip lists again; a new item is renamed in place at once,
    // as a new folder on the disk is (FileActions::changed)
    e.create = [&actions](const QString &folder, bool folderNotFile) {
        ArchiveBrowser *b = ArchiveBrowser::holding(folder);
        if (!b)
            return;
        const QString name = folderNotFile ? b->makeFolder(folder) : b->makeFile(folder);
        if (name.isEmpty())
            return;
        auto *c = new QMetaObject::Connection;
        *c = QObject::connect(b, &ArchiveBrowser::zipChanged, &actions, [&actions, c, folder, name](const QString &in, const QStringList &select) {
            if (in != folder || !select.contains(name))
                return;
            QObject::disconnect(*c);
            delete c;
            emit actions.changed({folder}, {name}, true);
        });
    };
    e.putIn = [](const QStringList &sources, const QString &folder, bool move) {
        ArchiveBrowser *b = ArchiveBrowser::holding(folder);
        if (!b)
            return;
        // cut and paste inside the same zip moves the items there; anything else comes from the disk
        if (b->contains(sources.value(0)))
            move ? b->moveInside(sources, folder) : b->copyInside(sources, folder);
        else
            b->putIn(sources, folder, move);
    };
    e.takeOut = [](const QStringList &paths, const QString &destination, bool move) {
        if (ArchiveBrowser *b = ArchiveBrowser::holding(paths.value(0)))
            b->takeOut(paths, destination, move);
    };
    e.copies = [](const QStringList &paths, std::function<void(const QStringList &)> then) {
        if (ArchiveBrowser *b = ArchiveBrowser::holding(paths.value(0)))
            b->withCopies(paths, std::move(then));
    };
    actions.setArchiveEditor(std::move(e));
}

} // namespace erabu
