// The archive rows of the context menu (MenuGroup::Archive), registered into FileActions' table (MenuRegistry):
// - on disk, for archives: 打开为文件夹, 解压到这里, 解压到 “<包名>/”, 解压到…. An item counts as an archive by its
//   MIME type, by its name, or, for a disguised one (a playable mp4 that carries a 7z), by the engine's quick detect.
//   DetectCache keeps that answer per file (size + time), so a menu never waits on a read: a file not measured yet
//   gets a few milliseconds, and when its read takes longer the menu opens without the rows and the next one has them.
// - on disk, in a split window: 解压到另一个窗格 (Arke #1501).
// - inside an archive (MenuAction::where InArchive): 预览, 解压选中的到包旁边, 解压选中的到…, and on empty space
//   解压到“<包名>/”. The file manager's own rows that need real files stay out there; in a zip that can be changed
//   剪切 / 粘贴 / 删除 / 重命名 / 新建 show (MenuWhere::InZip) and connectArchiveEditing() sends them here.
#pragma once

#include "MenuRegistry.h"

#include <QHash>
#include <QObject>

#include <memory>
#include <optional>

namespace erabu {

class ArchiveBrowser;
class FileActions;

class DetectCache : public QObject
{
    Q_OBJECT
public:
    explicit DetectCache(int waitMs = 25, QObject *parent = nullptr);
    // the engine's quick detect for a file, remembered; nullopt while it is still being read (it lands for the next
    // call). A file that changed is read again
    std::optional<bool> isArchive(const QString &path);
    void clear() { m_items.clear(); }
    int reads() const { return m_reads; } // tests: how many detects ran

private:
    struct Item
    {
        qint64 size = -1;
        qint64 mtime = 0;
        bool pending = true;
        bool archive = false;
    };
    int m_waitMs;
    int m_reads = 0;
    QHash<QString, Item> m_items;
};

// the archive MIME types (the desktop entry's list)
QStringList archiveMimeTypes();

// the files that carry an archive, for 查找并解压藏着的压缩包 (Dolphin's row on videos and pictures): the quick detect
// first, then the whole-file scan for what it leaves out (a rar after a jpg). Reads files: call it from a worker
QStringList findHiddenArchives(const QStringList &files);

// registers the rows; each acts on the pane it was asked in (ArchiveBrowser::forFolder); cache outlives the registry's
// use (main()'s)
void addArchiveActions(MenuRegistry &registry, DetectCache &cache);
// FileActions' copy, paste, delete, rename and new inside archives go to the pane's ArchiveBrowser
void connectArchiveEditing(FileActions &actions);
// the split view's other pane: PeerFolder.h

} // namespace erabu
