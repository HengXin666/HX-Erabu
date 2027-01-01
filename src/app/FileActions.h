// The file manager's actions for QML (singleton FileActions): the context menu of a click (built from the
// MenuRegistry table, extensions included), the clipboard shared with Dolphin, file jobs on worker threads shown
// in a TaskPanel model, the name-conflict question, undo, open with, the terminal and the properties of items.
// The view does what only it can (rename in place, select, sort, open): those actions come back as viewRequested
#pragma once

#include "BatchRename.h"
#include "CustomCommands.h"
#include "FileJob.h"
#include "MenuRegistry.h"
#include "MimeApps.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QPointer>
#include <QQmlEngine>

#include <functional>
#include <memory>

namespace erabu {

// the rows TaskPanel shows: title, progress (-1 unknown), detail, state, canUndo, iconName
class JobsModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Role { TitleRole = Qt::UserRole + 1, ProgressRole, DetailRole, StateRole, CanUndoRole, IconNameRole };
    struct Row
    {
        quint64 id = 0;
        QString title;
        double progress = -1;
        QString detail;
        QString state = QStringLiteral("running");
        bool canUndo = false;
        QString iconName;
    };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void add(const Row &row);
    void update(const Row &row);
    void remove(quint64 id);
    int indexOf(quint64 id) const;
    const Row &at(int i) const { return m_rows.at(i); }

private:
    QList<Row> m_rows;
};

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
    Q_PROPERTY(QVariantMap conflict READ conflict NOTIFY conflictChanged)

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

    bool canUndo() const { return !m_undo.isEmpty(); }
    QString undoText() const;
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString redoText() const;
    QVariantList commandList() const;
    bool clipboardHasFiles() const;
    JobsModel *jobs() { return &m_jobs; }
    QString jobsSummary() const;
    QVariantMap conflict() const;

    // view: { folder, paths: [...], showHidden, sortKey, ascending, rowCount, hasTabs }; empty paths = empty space
    MenuContext contextFor(const QVariantMap &view) const;
    // the entries for the menu of this click, as Menu.model; remembers the context for trigger()
    Q_INVOKABLE QVariantList menu(const QVariantMap &view);
    // runs a menu entry ("id" or "id/child") with the context of the last menu()
    Q_INVOKABLE bool trigger(const QString &id);
    // runs an action for a shortcut: false when it is not available here (the key goes on)
    Q_INVOKABLE bool run(const QString &id, const QVariantMap &view);

    Q_INVOKABLE void copy(const QStringList &paths, bool cut);
    Q_INVOKABLE void paste(const QString &folder);
    Q_INVOKABLE void rename(const QString &path, const QString &newName);
    Q_INVOKABLE void trash(const QStringList &paths);
    Q_INVOKABLE void deleteForGood(const QStringList &paths);
    Q_INVOKABLE void create(const QString &folder, bool folderNotFile);
    // drops from other programs or the view: copy, or move when move is true
    Q_INVOKABLE void transfer(const QStringList &paths, const QString &folder, bool move);
    Q_INVOKABLE void openWith(const QString &appId, const QStringList &paths);
    Q_INVOKABLE void openTerminal(const QString &folder);
    Q_INVOKABLE void undo();
    // does the last undone job again; a new job clears what can be redone
    Q_INVOKABLE void redo();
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
    Q_INVOKABLE void answerConflict(const QString &choice, bool all); // keepBoth | overwrite | skip | cancel
    Q_INVOKABLE void cancelJob(int row);
    Q_INVOKABLE void pauseJob(int row, bool paused);
    Q_INVOKABLE void undoJob(int row);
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
    void undoChanged();
    void commandsChanged();
    void clipboardChanged();
    void jobsChanged();
    void conflictChanged();
    // an action the view carries out: open, openNewTab, rename, selectAll, invertSelection, properties,
    // confirmDelete (paths), sortBy (arg: name | size | modified | ascending | descending), showHidden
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
                  const QString &baseText = {});
    struct Undo;
    void replay(const Undo &u, Origin origin);
    QList<MenuEntry> commandEntries(const MenuContext &c) const;
    void runCommand(int index, const MenuContext &c);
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
    struct Undo
    {
        QString text;
        QList<UndoOp> ops;
        quint64 job = 0;
    };
    QList<Undo> m_undo;
    QList<Undo> m_redo; // undone jobs, newest last
    mutable std::unique_ptr<CustomCommands> m_commands;
    QString m_commandsFile;
    struct Question
    {
        quint64 job;
        QString source, target;
    };
    QList<Question> m_questions;
    std::shared_ptr<std::atomic_bool> m_measureStop;
    JobSpec m_lastSpec;
};

} // namespace erabu
