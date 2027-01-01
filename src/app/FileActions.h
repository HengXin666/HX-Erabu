// The file manager's actions for QML (singleton FileActions): the context menu of a click (built from the
// MenuRegistry table, extensions included), the clipboard shared with Dolphin, file jobs on worker threads shown
// in a TaskPanel model, the name-conflict question, undo, open with, the terminal and the properties of items.
// The view does what only it can (rename in place, select, sort, open): those actions come back as viewRequested
#pragma once

#include "BatchRename.h"
#include "ConflictResolver.h"
#include "CustomCommands.h"
#include "FileJob.h"
#include "FileOpsQueue.h"
#include "MenuRegistry.h"
#include "MimeApps.h"
#include "ServiceMenus.h"
#include "TrashBin.h"
#include "UndoStack.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QPointer>
#include <QQmlEngine>

#include <functional>
#include <memory>

class QMimeData;

namespace erabu {

// the operation center's rows (Arke op_center.rs, explorer/op_view.rs), newest first: title, progress (-1 unknown),
// detail (what it is at: 排队中, 正在检查名称…, 已完成 · 3 项 · 2 秒, 失败：…), state (queued | checking | asking |
// running | paused | done | failed | cancelled), canUndo (撤销), canRedo (重做, a finished undo), canRetry (重试, a failed
// one), failures (every failed item: name and reason), iconName
class JobsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    enum Role { TitleRole = Qt::UserRole + 1, ProgressRole, DetailRole, StateRole, CanUndoRole, IconNameRole, CanRedoRole,
                CanRetryRole, FailuresRole, RunningRole };
    struct Row
    {
        quint64 id = 0;
        QString title;
        double progress = -1;
        QString detail;
        QString state = QStringLiteral("running");
        bool canUndo = false;
        QString iconName;
        bool canRedo = false;
        bool canRetry = false;
        QVariantList failures;
    };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void add(const Row &row);
    void update(const Row &row);
    void remove(quint64 id);
    int indexOf(quint64 id) const;
    // the finished rows go; at most `keep` finished ones stay otherwise (op_center.rs HISTORY_MAX)
    void clearFinished();
    void trimFinished(int keep);
    const Row &at(int i) const { return m_rows.at(i); }

private:
    QList<Row> m_rows;
};

// conflicts and trashBin (core QObjects) reach QML as plain QObject pointers. Nothing is registered with
// qmlRegister*("HxErabu") at run time: that claimed the URI before the module's own registration and left QML without
// Picker, FileActions and the other singletons (--self-test)
class FileActions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(QString undoText READ undoText NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(QString redoText READ redoText NOTIFY undoChanged)
    // the user's commands: [{ name, command, targets: ["file", "folder", "multi", "empty"], mimeTypes, icon }]
    Q_PROPERTY(QVariantList commands READ commandList NOTIFY commandsChanged)
    Q_PROPERTY(bool clipboardHasFiles READ clipboardHasFiles NOTIFY clipboardChanged)
    Q_PROPERTY(erabu::JobsModel *jobs READ jobs CONSTANT)
    Q_PROPERTY(QString jobsSummary READ jobsSummary NOTIFY jobsChanged)
    // the name conflict dialog's state (one question per copy or move, every conflict listed)
    Q_PROPERTY(erabu::ConflictResolver *conflicts READ conflicts CONSTANT)
    // the 回收站 page's list
    Q_PROPERTY(erabu::TrashBin *trashBin READ trashBin CONSTANT)
    // 暂停队列: jobs not started yet wait
    Q_PROPERTY(bool queuePaused READ queuePaused WRITE setQueuePaused NOTIFY jobsChanged)
    Q_PROPERTY(bool hasFinished READ hasFinished NOTIFY jobsChanged)
    Q_PROPERTY(int runningJobs READ runningJobs NOTIFY jobsChanged)
    // Settings › Context menu: the layout (menu_layout.rs tokens; empty: as built) and the entries turned off
    Q_PROPERTY(QStringList menuLayout READ menuLayout WRITE setMenuLayout NOTIFY menuSettingsChanged)
    Q_PROPERTY(QStringList menuHidden READ menuHidden WRITE setMenuHidden NOTIFY menuSettingsChanged)
    // ask before moving to the trash (Arke Settings confirm_recycle, off by default; permanent delete always asks)
    Q_PROPERTY(bool confirmRecycle READ confirmRecycle WRITE setConfirmRecycle NOTIFY menuSettingsChanged)
    // ask when a rename changes a file's extension (Arke Settings warn_extension_change, on by default)
    Q_PROPERTY(bool warnExtensionChange READ warnExtensionChange WRITE setWarnExtensionChange NOTIFY menuSettingsChanged)

public:
    using Launcher = std::function<bool(const QStringList &argv, const QString &workingDir)>;

    // no default for parent on purpose: QML builds a singleton with a public default constructor itself and only
    // calls create() when there is none, so a default here gave QML its own FileActions without main()'s archive
    // rows (tst_qmlsingletons checks that QML gets the instances main() sets)
    explicit FileActions(QObject *parent);
    ~FileActions() override;
    static void setInstance(FileActions *a);
    static FileActions *instance();
    static FileActions *create(QQmlEngine *, QJSEngine *);

    // the action table: extensions add theirs here (see docs/context-menu.md)
    MenuRegistry &registry() { return m_registry; }
    // how programs start (default QProcess::startDetached; tests record instead)
    void setLauncher(Launcher l) { m_launch = std::move(l); }
    void setMimeApps(std::unique_ptr<MimeApps> apps) { m_apps = std::move(apps); }
    // which folders are inside an archive (MenuContext::inArchive) and which paths there are folders; the archive
    // feature sets them
    void setArchiveView(std::function<bool(const QString &folder)> inArchive, std::function<bool(const QString &path)> isDir)
    {
        m_inArchive = std::move(inArchive);
        m_archiveDir = std::move(isDir);
    }
    // the operations on items inside an archive (MenuWhere::InZip), set by the archive feature: changing a zip is
    // not a file job (ArchiveBrowser's zip changes, Arke remote_shell/archive_ops.rs)
    struct ArchiveEditor
    {
        std::function<bool(const QString &folder)> changeable;
        std::function<void(const QStringList &paths)> remove;
        std::function<void(const QString &path, const QString &name)> rename;
        std::function<void(const QString &folder, bool folderNotFile)> create;
        std::function<void(const QStringList &sources, const QString &folder, bool move)> putIn;
        std::function<void(const QStringList &paths, const QString &destination, bool move)> takeOut;
        // files in an archive as copies on the disk, for a program to open (Arke packed.rs:51-87)
        std::function<void(const QStringList &paths, std::function<void(const QStringList &)> then)> copies;
    };
    void setArchiveEditor(ArchiveEditor editor) { m_archiveEdit = std::move(editor); }
    // where the user's commands are kept (default $XDG_CONFIG_HOME/hx-erabu/commands.json)
    void setCommandsFile(const QString &file);
    // 更多选项 ▸: the service menus read (default: ServiceMenus::fromEnvironment(), read at the first menu) and how
    // their D-Bus questions are asked (default: the session bus)
    void setServiceMenus(ServiceMenus menus, ServiceMenus::Probes probes = {});

    bool canUndo() const { return m_history.size() > 0; }
    QString undoText() const { return m_history.undoText(); }
    bool canRedo() const { return m_history.redoSize() > 0; }
    QString redoText() const { return m_history.redoText(); }
    UndoStack &history() { return m_history; }
    FileOpsQueue &queue() { return m_queue; }
    ConflictResolver *conflicts() { return &m_conflicts; }
    TrashBin *trashBin() { return &m_trashBin; }
    bool queuePaused() const { return m_queue.paused(); }
    void setQueuePaused(bool paused);
    bool hasFinished() const;
    int runningJobs() const;
    QStringList menuLayout() const { return m_menuLayout; }
    void setMenuLayout(const QStringList &layout);
    QStringList menuHidden() const { return m_menuHidden; }
    void setMenuHidden(const QStringList &hidden);
    bool confirmRecycle() const { return m_confirmRecycle; }
    void setConfirmRecycle(bool on);
    bool warnExtensionChange() const { return m_warnExt; }
    void setWarnExtensionChange(bool on);
    // Arke confirm.rs extension_changed: the part after the last dot (not a leading one), case aside, differs
    static bool extensionChanged(const QString &oldName, const QString &newName);
    // how the file manager is asked to show items (default: org.freedesktop.FileManager1 on the session bus; tests record)
    using Revealer = std::function<bool(const QStringList &paths, bool folders)>;
    void setRevealer(Revealer r) { m_reveal = std::move(r); }
    QVariantList commandList() const;
    bool clipboardHasFiles() const;
    JobsModel *jobs() { return &m_jobs; }
    QString jobsSummary() const;

    // view: { folder, paths: [...], showHidden, sortKey, ascending, rowCount, hasTabs }; empty paths = empty space
    MenuContext contextFor(const QVariantMap &view) const;
    // the entries for the menu of this click, as Menu.model; remembers the context for trigger()
    Q_INVOKABLE QVariantList menu(const QVariantMap &view);
    // runs a menu entry ("id" or "id/child") with the context of the last menu(); shift: Shift held (删除 → 永久删除)
    Q_INVOKABLE bool trigger(const QString &id, bool shift = false);
    // a letter typed in the open menu's level `path` ("" the menu itself, else the submenu row's id), its row
    // `highlighted` highlighted: { kind: nothing | run | open | move, row, id } (Arke access.rs access_hit)
    Q_INVOKABLE QVariantMap accessHit(const QString &path, const QString &letter, int highlighted, bool shift) const;
    // runs an action for a shortcut: false when it is not available here (the key goes on)
    Q_INVOKABLE bool run(const QString &id, const QVariantMap &view);

    Q_INVOKABLE void copy(const QStringList &paths, bool cut);
    Q_INVOKABLE void paste(const QString &folder);
    // paste with a picture or text and no files: the new file it makes (paste_data.rs); false when nothing was made
    bool pasteData(const QString &folder, const QMimeData *data);
    // a rename from the box: may ask first (viewRequested confirmRenameExt: paths [path], arg the new name;
    // confirmRenameTaken: arg the free name "X (2).txt" offered for a file; confirmRenameMerge: arg the folder's name;
    // both with paths [path, the name typed], which saying no puts back in the box)
    Q_INVOKABLE void rename(const QString &path, const QString &newName);
    // the answer yes to those: askExt false goes past the extension question (ops/rename.rs, ops/taken_name.rs)
    Q_INVOKABLE void renameAgreed(const QString &path, const QString &newName);
    // 合并: what is in the folder path moves into its sibling `name`, conflicts asked; path goes once empty
    Q_INVOKABLE void mergeInto(const QString &path, const QString &name);
    Q_INVOKABLE void trash(const QStringList &paths);
    Q_INVOKABLE void deleteForGood(const QStringList &paths);
    Q_INVOKABLE void create(const QString &folder, bool folderNotFile);
    // 新建 ▸ <模板>: a file named as the template, with its bytes
    Q_INVOKABLE void createFromTemplate(const QString &folder, const QString &templ);
    // 移到新文件夹: a free 新建文件夹 in folder, the items moved in, one undo
    Q_INVOKABLE void moveToNewFolder(const QStringList &paths, const QString &folder);
    // 转到链接目标: viewRequested("reveal", {target})
    Q_INVOKABLE void goToLinkTarget(const QString &link);
    // drops from other programs or the view: copy, or move when move is true
    Q_INVOKABLE void transfer(const QStringList &paths, const QString &folder, bool move);
    Q_INVOKABLE void openWith(const QString &appId, const QStringList &paths);
    Q_INVOKABLE void openTerminal(const QString &folder);
    Q_INVOKABLE void undo();
    // does the last undone job again; a new job clears what can be redone
    Q_INVOKABLE void redo();
    // 粘贴快捷方式: a link in folder to each item on the clipboard, "X 的链接" (Arke platform linux/links.rs)
    Q_INVOKABLE void pasteShortcut(const QString &folder);
    // a drag over target (Arke drop_policy.rs decide): drag { target: folder | trash | program, modifiers, right,
    // onlyCopy, dragDefault: explorer | copy } → { op: nothing | transfer | ask | recycle | delete | openWith,
    // transfer: move | copy | link, offers: [{ id, text }] (ask: the drop menu, default first), accepts, text (the
    // drag card's line), keysHint }
    Q_INVOKABLE QVariantMap dropDecision(const QStringList &paths, const QString &target, const QVariantMap &drag) const;
    // carries out a drop: how = move | copy | link | recycle | delete (asks first)
    Q_INVOKABLE void drop(const QStringList &paths, const QString &target, const QString &how);
    // the keys held now (a drop's event carries only Qt's proposed action)
    Q_INVOKABLE int keyboardModifiers() const;
    // 在文件管理器中显示 (items selected in their folder) / 打开 (a folder) (Arke menu/commands.rs, linux file_manager.rs)
    Q_INVOKABLE void reveal(const QStringList &paths, bool folders);
    // copy or move to the other pane's folder (Arke CopyToPeer / MoveToPeer, Alt+C / Alt+M)
    Q_INVOKABLE void toPeer(const QStringList &paths, const QString &peer, const QString &here, bool move);
    // F2 on several: their inline rename of the first names them all (Arke batch_names.rs); rename() of one of them
    // with the typed name then renames the whole batch
    Q_INVOKABLE void beginRename(const QStringList &paths);
    Q_INVOKABLE QStringList batchNames(const QStringList &paths, const QString &typed) const;
    // batch rename. rule: { mode: replace | number | case, find, replace, regex, matchCase, pattern, start, step,
    // letterCase: lower | upper | title, includeExtension }. The preview: { rows: [{ oldName, newName, status:
    // unchanged | ok | invalid | duplicate | exists }], error, changed, runnable }
    Q_INVOKABLE QVariantMap previewRename(const QStringList &paths, const QVariantMap &rule) const;
    // runs the plan as one job (one undo); false when the plan has a problem
    Q_INVOKABLE bool renameMany(const QStringList &paths, const QVariantMap &rule);
    // replaces the user's commands and saves them; rows without a name or a command are dropped
    Q_INVOKABLE bool setCommands(const QVariantList &commands);
    // the argv a command line gives for the current selection (the settings dialog shows it); empty on a bad line
    Q_INVOKABLE QStringList previewCommand(const QString &command, const QVariantMap &view) const;
    Q_INVOKABLE void cancelJob(int row);
    Q_INVOKABLE void pauseJob(int row, bool paused);
    Q_INVOKABLE void undoJob(int row);
    Q_INVOKABLE void redoJob(int row);
    // 重试: the operation again on the items that failed (op_view.rs retry_button)
    Q_INVOKABLE void retryJob(int row);
    Q_INVOKABLE void clearFinished();
    // what the properties dialog shows at once; the size of folders follows as propertiesMeasured
    Q_INVOKABLE QVariantMap properties(const QStringList &paths);
    Q_INVOKABLE void stopMeasuring();

    JobSpec lastSpec() const { return m_lastSpec; } // tests

    // tasks of other features (compressing) in the same panel: its 暂停 / 取消 come back through these
    struct TaskControl
    {
        std::function<void()> cancel;
        std::function<void(bool paused)> pause;
    };
    quint64 addTask(const QString &title, const QString &icon, TaskControl control);
    void updateTask(quint64 id, double progress, const QString &detail);
    // the row ends done or failed (a done row leaves after a few seconds); folders reload with `select` selected
    void finishTask(quint64 id, bool ok, const QString &detail, const QStringList &folders, const QStringList &select);

signals:
    // an image's "设为 HX-Erabu 背景" (Arke menu_entries.rs:317 set_background): the window sets background_image
    void backgroundRequested(const QString &path);
    void undoChanged();
    void commandsChanged();
    void clipboardChanged();
    void jobsChanged();
    void menuSettingsChanged();
    // an action the view carries out: open, openNewTab, rename, renameMany, selectAll, invertSelection, properties,
    // confirmDelete (paths), view (arg: list | grid), sortBy (arg: name | size | modified | ascending | descending),
    // refresh, showHidden, navigate (paths: the folder), reveal (paths: the item to show in its folder)
    // also: togglePin (arg: add | remove), searchInFolder, openNewWindow, openInSplit, openFileLocation,
    // openFileLocationNewTab, renameBatch (paths: all of them; the view renames the first in place),
    // renameAgain (paths [path], arg the name typed: a refused rename's box comes back holding it, rename.rs RenameAgain)
    void viewRequested(const QString &id, const QStringList &paths, const QString &arg);
    // files changed in these folders (reload them); select names there when the listing has them
    void changed(const QStringList &folders, const QStringList &select, bool renameFirst);
    void message(const QString &text, const QString &kind, bool undoable);
    void propertiesMeasured(qint64 bytes, int files, int folders, bool done);

private:
    struct Running;
    void act(const QString &id, const MenuContext &c, const QString &child);
    enum class Origin { Do, Undo, Redo };
    quint64 start(const JobSpec &spec, const QString &title, const QString &icon, Origin origin = Origin::Do,
                  const QString &baseText = {}, const QString &baseVerb = {});
    void run(quint64 id);
    static QString verbFor(JobKind kind);
    void replay(const UndoStack::Entry &e, Origin origin);
    void showRow(quint64 id);
    QList<MenuEntry> commandEntries(const MenuContext &c) const;
    void runCommand(int index, const MenuContext &c);
    QList<MenuEntry> moreEntries(const MenuContext &c) const;
    void runMoreOption(const QString &child, const MenuContext &c);
    CustomCommands &customCommands() const;
    void finished(quint64 id, const JobResult &r);
    void progressed(quint64 id, const JobProgress &p);
    QList<MenuEntry> openWithEntries(const MenuContext &c) const;
    bool launch(const QStringList &argv, const QString &wd);
    void openWithOther(const QStringList &paths);
    MimeApps &apps() const;

    MenuRegistry m_registry;
    std::function<bool(const QString &)> m_inArchive;
    std::function<bool(const QString &)> m_archiveDir;
    ArchiveEditor m_archiveEdit;
    bool inArchive(const QString &item) const; // the item is inside an archive shown as a folder
    MenuContext m_last;
    Launcher m_launch;
    mutable std::unique_ptr<MimeApps> m_apps;
    JobsModel m_jobs;
    QHash<quint64, Running *> m_running;
    QHash<quint64, TaskControl> m_tasks;
    quint64 m_nextId = 1;
    UndoStack m_history;
    FileOpsQueue m_queue;
    ConflictResolver m_conflicts;
    TrashBin m_trashBin;
    QHash<quint64, quint64> m_tickets; // queue ticket -> job id
    QHash<quint64, JobSpec> m_failedSpecs; // finished rows with failures: what 重试 runs again
    QStringList m_menuLayout, m_menuHidden;
    bool m_confirmRecycle = false;
    bool m_warnExt = true;
    QHash<quint64, QString> m_removeWhenEmpty; // a merge's job -> the folder merged away
    void renameChecked(const QString &path, const QString &name);
    void makeLinks(const QStringList &paths, const QString &folder, const QString &title);
    QList<MenuEntry> m_lastMenu;
    QStringList m_renameBatch;
    Revealer m_reveal;
    mutable std::unique_ptr<CustomCommands> m_commands;
    mutable std::unique_ptr<ServiceMenus> m_services;
    ServiceMenus::Probes m_serviceProbes;
    bool m_serviceProbesSet = false;
    mutable QList<QList<ServiceMenus::Launch>> m_moreLaunches; // the rows of the last 更多选项 ▸, by "<n>"
    QString m_commandsFile;
    std::shared_ptr<std::atomic_bool> m_measureStop;
    JobSpec m_lastSpec;
};

} // namespace erabu
