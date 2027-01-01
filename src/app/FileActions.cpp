#include "FileActions.h"

#include "DesktopFiles.h"
#include "DropPolicy.h"
#include "FileClipboard.h"
#include "MenuAccess.h"
#include "MenuLayout.h"
#include "StandardMenu.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

#include <utility>

#include <fcntl.h>
#include <unistd.h>

namespace erabu {

namespace {

FileActions *s_instance = nullptr;

QString sizeText(qint64 b)
{
    return QLocale().formattedDataSize(b, 1, QLocale::DataSizeTraditionalFormat);
}

QString permText(QFileDevice::Permissions p, bool dir)
{
    QString s = dir ? QStringLiteral("d") : QStringLiteral("-");
    const QFileDevice::Permission bits[] = {QFileDevice::ReadOwner, QFileDevice::WriteOwner, QFileDevice::ExeOwner,
                                            QFileDevice::ReadGroup, QFileDevice::WriteGroup, QFileDevice::ExeGroup,
                                            QFileDevice::ReadOther, QFileDevice::WriteOther, QFileDevice::ExeOther};
    const char letters[] = "rwxrwxrwx";
    for (int i = 0; i < 9; ++i)
        s += (p & bits[i]) ? QLatin1Char(letters[i]) : QLatin1Char('-');
    return s;
}

QString timeText(const QDateTime &t)
{
    return t.isValid() ? QLocale().toString(t, QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString();
}

// ops.seconds / ops.minutes_seconds / ops.hours_minutes
QString durationText(qint64 ms)
{
    const qint64 s = std::max<qint64>(1, (ms + 500) / 1000);
    if (s < 60)
        return QCoreApplication::translate("FileActions", "%1 秒").arg(s);
    if (s < 3600)
        return QCoreApplication::translate("FileActions", "%1 分 %2 秒").arg(s / 60).arg(s % 60);
    return QCoreApplication::translate("FileActions", "%1 小时 %2 分").arg(s / 3600).arg((s % 3600) / 60);
}

QString parentOf(const QString &p)
{
    return QFileInfo(p).absolutePath();
}

} // namespace

QVariant JobsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    switch (role) {
    case TitleRole: return r.title;
    case ProgressRole: return r.progress;
    case DetailRole: return r.detail;
    case StateRole: return r.state;
    case CanUndoRole: return r.canUndo;
    case IconNameRole: return r.iconName;
    case CanRedoRole: return r.canRedo;
    case CanRetryRole: return r.canRetry;
    case FailuresRole: return r.failures;
    case RunningRole: return r.state != QLatin1String("done") && r.state != QLatin1String("failed") && r.state != QLatin1String("cancelled");
    default: return {};
    }
}

QHash<int, QByteArray> JobsModel::roleNames() const
{
    return {{TitleRole, "title"}, {ProgressRole, "progress"}, {DetailRole, "detail"},
            {StateRole, "state"}, {CanUndoRole, "canUndo"}, {IconNameRole, "iconName"}, {CanRedoRole, "canRedo"},
            {CanRetryRole, "canRetry"}, {FailuresRole, "failures"}, {RunningRole, "running"}};
}

// newest first, as the operation center lists them (op_view.rs panel)
void JobsModel::add(const Row &row)
{
    beginInsertRows({}, 0, 0);
    m_rows.prepend(row);
    endInsertRows();
}

namespace {
bool finishedState(const QString &s)
{
    return s == QLatin1String("done") || s == QLatin1String("failed") || s == QLatin1String("cancelled");
}
} // namespace

void JobsModel::clearFinished()
{
    for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
        if (finishedState(m_rows.at(i).state)) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
    }
}

void JobsModel::trimFinished(int keep)
{
    int seen = 0;
    for (int i = 0; i < m_rows.size();) {
        if (finishedState(m_rows.at(i).state) && ++seen > keep) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
            continue;
        }
        ++i;
    }
}

void JobsModel::update(const Row &row)
{
    const int i = indexOf(row.id);
    if (i < 0)
        return;
    m_rows[i] = row;
    emit dataChanged(index(i), index(i));
}

void JobsModel::remove(quint64 id)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    beginRemoveRows({}, i, i);
    m_rows.removeAt(i);
    endRemoveRows();
}

int JobsModel::indexOf(quint64 id) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).id == id)
            return i;
    }
    return -1;
}

struct FileActions::Running
{
    FileJob *job = nullptr;
    Origin origin = Origin::Do;
    QString baseText;     // Undo / Redo: the title of the job they undo or redo
    QString verb;         // what the job does, in Arke's words (撤销“移动”)
    JobsModel::Row row;
    QElapsedTimer clock;
    bool shown = false;   // in the panel (jobs that end quickly only toast)
    QStringList folders;  // to reload afterwards
    quint64 ticket = 0;   // its place in the queue (FileOpsQueue)
    bool started = false; // past the queue
    JobSpec spec;
};

FileActions::FileActions(QObject *parent) : QObject(parent)
{
    StandardMenuHooks hooks;
    hooks.run = [this](const QString &id, const MenuContext &c, const QString &child) { act(id, c, child); };
    hooks.openWith = [this](const MenuContext &c) { return openWithEntries(c); };
    hooks.commands = [this](const MenuContext &c) { return commandEntries(c); };
    hooks.moreOptions = [this](const MenuContext &c) { return moreEntries(c); };
    addStandardActions(m_registry, hooks);
    // undoing a restore from the trash: the items go back to it, or Ctrl+Z says it can't (restore_undo.rs record)
    connect(&m_trashBin, &TrashBin::restored, this, [this](const QStringList &places, bool undoable) {
        if (undoable) {
            QList<UndoOp> ops;
            for (const QString &place : places)
                ops.append({UndoOp::TrashAgain, place, {}, {}});
            m_history.push(tr("还原"), ops, true, tr("还原"));
        } else {
            m_history.pushBlocked(tr("还原"));
        }
        emit undoChanged();
        QStringList folders;
        for (const QString &place : places) {
            const QString folder = QFileInfo(place).absolutePath();
            if (!folders.contains(folder))
                folders.append(folder);
        }
        emit changed(folders, {}, false);
    });
    // queued: enter() can start a ticket at once, before start() knows its job
    connect(&m_queue, &FileOpsQueue::started, this, [this](quint64 ticket) {
        if (const quint64 id = m_tickets.value(ticket))
            run(id);
    }, Qt::QueuedConnection);
    connect(&m_queue, &FileOpsQueue::changed, this, [this] {
        // 排队中（第 n / m）
        for (Running *r : std::as_const(m_running)) {
            if (r->started)
                continue;
            const int place = m_queue.place(r->ticket);
            QString text = place > 0 ? tr("排队中（第 %1 / %2）").arg(place).arg(m_queue.waitingCount()) : tr("排队中");
            if (m_queue.paused())
                text += tr("，队列已暂停");
            r->row.detail = text;
            if (r->shown)
                m_jobs.update(r->row);
        }
        emit jobsChanged();
    });
    connect(&m_conflicts, &ConflictResolver::answered, this, [this](quint64 id, bool ok, const QHash<QString, ConflictChoice> &d) {
        if (Running *r = m_running.value(id)) {
            r->row.state = QStringLiteral("running");
            r->row.detail.clear();
            if (r->shown)
                m_jobs.update(r->row);
            r->job->settle(ok, d);
        }
    });
    // an image as the picture under the file list (Arke menu_entries.rs:317-318 set_background, one local image)
    m_registry.add(MenuAction{.id = QStringLiteral("setBackground"), .text = tr("设为 HX-Erabu 背景"), .icon = QStringLiteral("image"),
                              .group = MenuGroup::Tools, .order = 50, .targets = quint8(MenuTarget::File),
                              .mimeTypes = {QStringLiteral("image/*")},
                              .run = [this](const MenuContext &c, const QString &) {
                                  if (!c.items.isEmpty())
                                      emit backgroundRequested(c.items.constFirst().path);
                              },
                              .entry = QStringLiteral("set_background")}); // Arke's row key: its place in the menu layout
    m_launch = [](const QStringList &argv, const QString &wd) {
        return !argv.isEmpty() && QProcess::startDetached(argv.constFirst(), argv.mid(1), wd);
    };
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        connect(app->clipboard(), &QClipboard::dataChanged, this, &FileActions::clipboardChanged);
}

FileActions::~FileActions()
{
    stopMeasuring();
    for (Running *r : std::as_const(m_running)) {
        delete r->job; // cancels and waits
        delete r;
    }
}

void FileActions::setInstance(FileActions *a)
{
    s_instance = a;
}

FileActions *FileActions::instance()
{
    return s_instance;
}

FileActions *FileActions::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

MimeApps &FileActions::apps() const
{
    if (!m_apps)
        m_apps = std::make_unique<MimeApps>(MimeApps::fromEnvironment());
    else
        m_apps->refresh();
    return *m_apps;
}

// Arke's verbs (locales/operations.yml op.*), as 撤销“%{op}” names them (menus.yml menu.undo_op)
QString FileActions::verbFor(JobKind kind)
{
    switch (kind) {
    case JobKind::Copy: return tr("复制");
    case JobKind::Move: return tr("移动");
    case JobKind::Trash: return tr("移到回收站");
    case JobKind::Delete: return tr("永久删除");
    case JobKind::Rename:
    case JobKind::RenameMany: return tr("重命名");
    case JobKind::Mkdir: return tr("新建文件夹");
    case JobKind::Touch: return tr("新建文件");
    case JobKind::Undo: return tr("撤销");
    }
    return {};
}


bool FileActions::clipboardHasFiles() const
{
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    return app && !decodeClipboardFiles(app->clipboard()->mimeData()).paths.isEmpty();
}

QString FileActions::jobsSummary() const
{
    int running = 0;
    for (int i = 0; i < m_jobs.rowCount(); ++i)
        running += m_jobs.at(i).state == QLatin1String("running");
    return running ? tr("%1 个任务进行中").arg(running) : tr("任务已完成");
}

MenuContext FileActions::contextFor(const QVariantMap &view) const
{
    static const QMimeDatabase db;
    MenuContext c;
    c.folder = view.value(QStringLiteral("folder")).toString();
    c.inArchive = m_inArchive && m_inArchive(c.folder);
    const QStringList paths = view.value(QStringLiteral("paths")).toStringList();
    // inside an archive the items are not on disk: their names are all there is
    const auto mode = paths.size() > 64 || c.inArchive ? QMimeDatabase::MatchExtension : QMimeDatabase::MatchDefault;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        const bool dir = c.inArchive ? m_archiveDir && m_archiveDir(p) : fi.isDir();
        c.items.append({p, dir ? QStringLiteral("inode/directory") : db.mimeTypeForFile(fi, mode).name(), dir});
    }
    c.target = MenuContext::targetFor(c.items);
    c.archiveChangeable = c.inArchive && m_archiveEdit.changeable && m_archiveEdit.changeable(c.folder);
    c.folderWritable = c.inArchive ? c.archiveChangeable
                                   : !c.folder.startsWith(QLatin1String("recent:")) && QFileInfo(c.folder).isWritable();
    c.clipboardHasFiles = clipboardHasFiles();
    if (!c.clipboardHasFiles) {
        auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
        const QMimeData *data = app ? app->clipboard()->mimeData() : nullptr;
        c.clipboardHasData = data && offersPasteData(data->formats());
    }
    c.showHidden = view.value(QStringLiteral("showHidden")).toBool();
    c.sortKey = view.value(QStringLiteral("sortKey")).toString();
    c.ascending = view.value(QStringLiteral("ascending"), true).toBool();
    c.rowCount = view.value(QStringLiteral("rowCount")).toInt();
    c.hasTabs = view.value(QStringLiteral("hasTabs")).toBool();
    c.picking = view.value(QStringLiteral("picking")).toBool();
    c.viewMode = view.value(QStringLiteral("viewMode")).toString();
    c.undoVerb = m_history.last() ? m_history.last()->verb : QString();
    c.redoVerb = m_history.lastRedo() ? m_history.lastRedo()->verb : QString();
    // the window's parts (split, tabs, favorites, search), the view says what it has
    c.peerFolder = view.value(QStringLiteral("peerFolder")).toString();
    c.peerOnDisk = !c.peerFolder.isEmpty() && !(m_inArchive && m_inArchive(c.peerFolder)) && c.peerFolder.startsWith(QLatin1Char('/'));
    if (!c.peerOnDisk)
        c.peerFolder.clear();
    c.pinned = view.value(QStringLiteral("pinned")).toBool();
    c.canPin = view.value(QStringLiteral("canPin")).toBool();
    c.canSearch = view.value(QStringLiteral("canSearch")).toBool();
    c.canSplit = view.value(QStringLiteral("canSplit")).toBool();
    c.canNewWindow = view.value(QStringLiteral("canNewWindow")).toBool();
    c.searchMode = view.value(QStringLiteral("searchMode")).toBool();
    c.viewModes = view.value(QStringLiteral("viewModes")).toStringList();
    c.sortKeys = view.value(QStringLiteral("sortKeys")).toStringList();
    if (c.viewMode == QLatin1String("list"))
        c.viewMode = QStringLiteral("details"); // HX-Erabu's list is Arke's Details
    else if (c.viewMode == QLatin1String("grid"))
        c.viewMode = QStringLiteral("icons");
    if (c.items.isEmpty() && c.folderWritable && c.folder.startsWith(QLatin1Char('/'))) {
        // links can be made to paths on the clipboard, in a folder on disk (commands.rs can_paste_shortcut)
        c.canPasteShortcut = c.clipboardHasFiles;
    }
    if (c.items.isEmpty() && c.folderWritable)
        c.templates = templateFiles(QDir::homePath(), QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation));
    // in recent:/// the items live in many folders: the writes check each item's own folder
    if (c.folder.startsWith(QLatin1String("recent:")) && !c.items.isEmpty())
        c.folderWritable = true;
    return c;
}

QVariantList FileActions::menu(const QVariantMap &view)
{
    m_last = contextFor(view);
    // as Settings › Context menu sets it; Shift held asks for the whole menu (build.rs as_set `extended`)
    m_lastMenu = menulayout::asSet(m_registry.build(m_last), m_menuLayout, m_menuHidden, view.value(QStringLiteral("extended")).toBool());
    return toVariantList(m_lastMenu);
}

bool FileActions::trigger(const QString &id, bool shift)
{
    return m_registry.trigger(clickCommand(id, shift), m_last);
}

QVariantMap FileActions::accessHit(const QString &path, const QString &letter, int highlighted, bool shift) const
{
    const QList<MenuEntry> *level = &m_lastMenu;
    if (!path.isEmpty()) {
        level = nullptr;
        for (const MenuEntry &e : m_lastMenu) {
            if (e.id == path && !e.children.isEmpty())
                level = &e.children;
        }
    }
    QVariantMap out{{QStringLiteral("kind"), QStringLiteral("nothing")}, {QStringLiteral("row"), -1}};
    if (!level || letter.isEmpty())
        return out;
    const AccessHit hit = erabu::accessHit(*level, highlighted, letter.at(0), shift);
    static const char *kinds[] = {"nothing", "run", "open", "move"};
    out.insert(QStringLiteral("kind"), QString::fromLatin1(kinds[hit.kind]));
    out.insert(QStringLiteral("row"), hit.row);
    out.insert(QStringLiteral("id"), hit.id);
    return out;
}

void FileActions::setMenuLayout(const QStringList &layout)
{
    if (m_menuLayout == layout)
        return;
    m_menuLayout = layout;
    emit menuSettingsChanged();
}

void FileActions::setMenuHidden(const QStringList &hidden)
{
    if (m_menuHidden == hidden)
        return;
    m_menuHidden = hidden;
    emit menuSettingsChanged();
}

void FileActions::setConfirmRecycle(bool on)
{
    if (m_confirmRecycle == on)
        return;
    m_confirmRecycle = on;
    emit menuSettingsChanged();
}

bool FileActions::run(const QString &id, const QVariantMap &view)
{
    m_last = contextFor(view);
    // a zip has no trash: the key deletes for good there, asking first (Arke ops.rs delete_paths)
    if (m_last.inArchive && id == QLatin1String(action::Trash))
        return m_registry.trigger(QString::fromLatin1(action::Delete), m_last);
    return m_registry.trigger(id, m_last);
}

bool FileActions::inArchive(const QString &item) const
{
    return m_inArchive && m_inArchive(parentOf(item));
}

QList<MenuEntry> FileActions::openWithEntries(const MenuContext &c) const
{
    QList<MenuEntry> out;
    if (c.items.size() != 1)
        return out;
    const MimeApps &m = apps();
    for (const DesktopApp &a : m.appsFor(c.items.constFirst().mime)) {
        MenuEntry e;
        e.id = a.id;
        e.text = a.name.isEmpty() ? a.id : a.name;
        // the program's own icon, found as Arke's icons::named does (an absolute file; else the theme, then a loose
        // file of that name); the 打开方式 glyph when there is none (Arke open_with.rs:75-91)
        e.icon = QString::fromLatin1(kOpenWithGlyph);
        if (a.icon.startsWith(QLatin1Char('/'))) {
            if (QFileInfo(a.icon).isFile())
                e.icon = a.icon;
        } else if (!a.icon.isEmpty()) {
            e.themeIcon = MimeApps::themeIconName(a.icon);
            if (const QString loose = m.looseIconFile(a.icon); !loose.isEmpty())
                e.icon = loose;
        }
        out.append(e);
    }
    return out;
}

void FileActions::act(const QString &id, const MenuContext &c, const QString &child)
{
    const QStringList paths = c.paths();
    const QString here = c.items.isEmpty() ? c.folder : QString();
    const auto is = [&id](const char *a) { return id == QLatin1String(a); };
    if (is(action::Cut) || is(action::Copy)) {
        copy(paths, is(action::Cut));
    } else if (is(action::Paste)) {
        paste(c.folder);
    } else if (is(action::PasteInto)) {
        paste(paths.value(0));
    } else if (is(action::PasteShortcut)) {
        pasteShortcut(c.folder);
    } else if (is(action::NewFolderIn) || is(action::NewIn)) {
        // into the folder right-clicked: go there, then make it and rename it in place (Arke ops/create.rs:98-143)
        const QString dir = paths.value(0);
        emit viewRequested(QStringLiteral("navigate"), {dir}, {});
        create(dir, is(action::NewFolderIn) || child == QLatin1String("folder"));
    } else if (is(action::MoveToNewFolder)) {
        moveToNewFolder(paths, c.folder);
    } else if (is(action::CopyToPeer) || is(action::MoveToPeer)) {
        toPeer(paths, c.peerFolder, c.folder, is(action::MoveToPeer));
    } else if (is(action::GoToLinkTarget)) {
        goToLinkTarget(paths.value(0));
    } else if (is(action::Undo)) {
        undo();
    } else if (is(action::Redo)) {
        redo();
    } else if (is(action::CopyPath)) {
        // one path per line (commands.rs copy_paths; Linux writes them plain)
        if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
            app->clipboard()->setText(paths.isEmpty() ? c.folder : paths.join(QLatin1Char('\n')));
        emit message(tr("已复制路径"), QStringLiteral("success"), false);
    } else if (is(action::Reveal)) {
        reveal(paths.isEmpty() ? QStringList{c.folder} : paths, paths.isEmpty());
    } else if (is(action::Trash)) {
        if (m_confirmRecycle)
            emit viewRequested(QStringLiteral("confirmRecycle"), paths, {});
        else
            trash(paths);
    } else if (is(action::Delete)) {
        // a permanent delete always asks (confirm.rs ask_delete_permanently)
        emit viewRequested(QStringLiteral("confirmDelete"), paths, {});
    } else if (is(action::New)) {
        if (child.startsWith(QLatin1String("template:")))
            createFromTemplate(c.folder, c.templates.value(child.mid(9).toInt()));
        else
            create(c.folder, child == QLatin1String("folder"));
    } else if (is(action::Terminal)) {
        openTerminal(paths.isEmpty() ? c.folder : paths.constFirst());
    } else if (is(action::OpenWith)) {
        if (child == QLatin1String(action::OpenWithOther))
            openWithOther(paths);
        else
            openWith(child, paths);
    } else if (is(action::Commands)) {
        bool ok = false;
        const int index = child.toInt(&ok);
        if (ok)
            runCommand(index, c);
    } else if (is(action::MoreOptions)) {
        runMoreOption(child, c);
    } else if (is(action::Properties)) {
        emit viewRequested(id, paths.isEmpty() ? QStringList{here} : paths, {});
    } else if (is(action::TogglePin) || is(action::TogglePinFile)) {
        emit viewRequested(QStringLiteral("togglePin"), paths.isEmpty() ? QStringList{c.folder} : paths,
                           c.pinned ? QStringLiteral("remove") : QStringLiteral("add"));
    } else if (is(action::Rename) && paths.size() > 1) {
        // several: the first is renamed in place and its name goes to all of them (batch_names.rs)
        beginRename(paths);
        emit viewRequested(QStringLiteral("rename"), paths, {});
    } else if (is(action::View)) {
        // Arke's view names to the view's own: 详细信息 is its list, 图标 its grid
        emit viewRequested(id, paths, child == QLatin1String("details") ? QStringLiteral("list")
                                      : child == QLatin1String("icons") ? QStringLiteral("grid") : child);
    } else {
        // open, openNewTab, rename, renameMany, selectAll, invertSelection, sortBy, refresh, showHidden,
        // searchInFolder, openNewWindow, openInSplit, openFileLocation(NewTab), and extension actions the view knows;
        // extension actions with their own run never reach here
        emit viewRequested(id, paths, child);
    }
}

void FileActions::toPeer(const QStringList &paths, const QString &peer, const QString &here, bool move)
{
    if (paths.isEmpty() || peer.isEmpty())
        return;
    // both panes on one folder: nothing to copy or move there (ops.same_folder)
    if (QDir::cleanPath(peer) == QDir::cleanPath(here)) {
        emit message(tr("两个窗格是同一个文件夹"), QStringLiteral("info"), false);
        return;
    }
    transfer(paths, peer, move);
}

void FileActions::pasteShortcut(const QString &folder)
{
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app || folder.isEmpty())
        return;
    makeLinks(decodeClipboardFiles(app->clipboard()->mimeData()).paths, folder, tr("粘贴快捷方式"));
}

void FileActions::makeLinks(const QStringList &paths, const QString &folder, const QString &title)
{
    if (paths.isEmpty())
        return;
    QStringList made;
    QList<UndoOp> undo;
    for (const QString &src : paths) {
        const QString target = QFileInfo(src).absoluteFilePath();
        // dnd.link_name "%{name} 的链接", "(2)" after it when taken (links.rs link_path); a "/" would make a folder
        const QString name = QFileInfo(src).fileName().isEmpty() ? QStringLiteral("root") : QFileInfo(src).fileName();
        const QString base = tr("%1 的链接").arg(name).replace(QLatin1Char('/'), QLatin1Char('-'));
        QString path = folder + QLatin1Char('/') + base;
        for (int n = 2; QFileInfo(path).exists() || QFileInfo(path).isSymLink(); ++n)
            path = folder + QLatin1Char('/') + QStringLiteral("%1 (%2)").arg(base).arg(n);
        if (!QFile::link(target, path)) {
            emit message(tr("无法创建快捷方式：%1").arg(path), QStringLiteral("error"), false);
            break;
        }
        made.append(QFileInfo(path).fileName());
        undo.append({UndoOp::Remove, path, {}, {}});
    }
    if (!made.isEmpty()) {
        m_history.push(tr("新建文件"), undo, true, title);
        emit undoChanged();
        emit changed({folder}, made, false);
    }
}

QVariantMap FileActions::dropDecision(const QStringList &paths, const QString &target, const QVariantMap &drag) const
{
    using namespace drop;
    Input in;
    const QString kind = drag.value(QStringLiteral("target"), QStringLiteral("folder")).toString();
    in.target = kind == QLatin1String("trash") ? Target::Trash : kind == QLatin1String("program") ? Target::Program
              : kind == QLatin1String("folder") ? Target::Folder : Target::Nothing;
    const int mods = drag.value(QStringLiteral("modifiers")).toInt();
    in.keys = {bool(mods & Qt::ControlModifier), bool(mods & Qt::ShiftModifier), bool(mods & Qt::AltModifier)};
    in.button = drag.value(QStringLiteral("right")).toBool() ? Button::Right : Button::Left;
    in.dragDefault = drag.value(QStringLiteral("dragDefault")).toString() == QLatin1String("copy") ? DragDefault::Copy : DragDefault::Explorer;
    if (drag.value(QStringLiteral("onlyCopy")).toBool())
        in.allowed = {true, false, false};
    const QString dest = QFileInfo(target).absoluteFilePath();
    in.here = !paths.isEmpty() && std::all_of(paths.cbegin(), paths.cend(), [&](const QString &p) { return parentOf(p) == dest; });
    in.useful = std::none_of(paths.cbegin(), paths.cend(), [&](const QString &p) {
        return dest == p || dest.startsWith(p + QLatin1Char('/'));
    });
    in.sameVolume = in.target != Target::Folder || paths.isEmpty()
                 || std::all_of(paths.cbegin(), paths.cend(), [&](const QString &p) { return FileOpsQueue::driveOf(p) == FileOpsQueue::driveOf(dest); });
    const Decision d = decide(in);
    static const char *ops[] = {"nothing", "transfer", "ask", "recycle", "delete", "openWith"};
    static const char *transfers[] = {"move", "copy", "link"};
    QString text;
    const QString name = QFileInfo(dest).fileName().isEmpty() ? dest : QFileInfo(dest).fileName();
    if (d.label == QLatin1String("menu_move")) text = tr("移动到“%1”").arg(name);
    else if (d.label == QLatin1String("menu_copy")) text = tr("复制到“%1”").arg(name);
    else if (d.label == QLatin1String("menu_shortcut")) text = tr("在当前位置创建快捷方式");
    else if (d.label == QLatin1String("will_ask")) text = tr("松开后选择要执行的操作");
    else if (d.label == QLatin1String("recycle")) text = tr("移到回收站");
    else if (d.label == QLatin1String("purge")) text = tr("永久删除");
    else if (d.label == QLatin1String("open_with")) text = tr("用“%1”打开").arg(name);
    else if (d.label == QLatin1String("no_target")) text = tr("拖到文件夹上");
    QVariantList offers;
    for (const QString &o : d.offers) {
        QString t = o == QLatin1String("move") ? tr("移动到“%1”").arg(name) : o == QLatin1String("copy") ? tr("复制到“%1”").arg(name)
                  : o == QLatin1String("link") ? tr("在当前位置创建快捷方式") : o == QLatin1String("recycle") ? tr("移到回收站") : tr("永久删除");
        offers.append(QVariantMap{{QStringLiteral("id"), o}, {QStringLiteral("text"), t}});
    }
    return {{QStringLiteral("op"), QString::fromLatin1(ops[int(d.op)])},
            {QStringLiteral("transfer"), QString::fromLatin1(transfers[int(d.transfer)])},
            {QStringLiteral("offers"), offers},
            {QStringLiteral("accepts"), d.accepts},
            {QStringLiteral("keysHint"), d.keysMatter ? keysHint(in.target) : QString()},
            {QStringLiteral("text"), text}};
}

int FileActions::keyboardModifiers() const
{
    return int(QGuiApplication::queryKeyboardModifiers());
}

void FileActions::drop(const QStringList &paths, const QString &target, const QString &how)
{
    if (paths.isEmpty() || target.isEmpty())
        return;
    if (how == QLatin1String("move") || how == QLatin1String("copy")) {
        // the folder the items are in: a copy beside them, as the Ctrl drag there (Ctrl drag "a (2).txt")
        transfer(paths, target, how == QLatin1String("move"));
    } else if (how == QLatin1String("link")) {
        makeLinks(paths, target, tr("在当前位置创建快捷方式"));
    } else if (how == QLatin1String("recycle")) {
        trash(paths);
    } else if (how == QLatin1String("delete")) {
        emit viewRequested(QStringLiteral("confirmDelete"), paths, {});
    }
}

void FileActions::reveal(const QStringList &paths, bool folders)
{
    if (paths.isEmpty())
        return;
    if (m_reveal) {
        m_reveal(paths, folders);
        return;
    }
    // the desktop's file manager (org.freedesktop.FileManager1: ShowItems selects them in their folder, ShowFolders
    // opens them), as Arke's Linux file_manager.rs does
    QStringList uris;
    for (const QString &p : paths)
        uris.append(QUrl::fromLocalFile(p).toString());
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
                                                    QStringLiteral("org.freedesktop.FileManager1"),
                                                    folders ? QStringLiteral("ShowFolders") : QStringLiteral("ShowItems"));
    m << uris << QString();
    if (!QDBusConnection::sessionBus().send(m))
        emit message(tr("无法打开文件管理器"), QStringLiteral("error"), false);
}

void FileActions::beginRename(const QStringList &paths)
{
    m_renameBatch = paths;
}

QStringList FileActions::batchNames(const QStringList &paths, const QString &typed) const
{
    if (paths.isEmpty())
        return {};
    const QString folder = parentOf(paths.constFirst());
    QList<QPair<QString, bool>> items;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        items.append({fi.fileName(), fi.isDir() && !fi.isSymLink()});
    }
    // the typed name without the extension the first item keeps (the box selects the stem)
    QString stem = typed.trimmed();
    const QString first = items.constFirst().first;
    const qsizetype dot = first.lastIndexOf(QLatin1Char('.'));
    if (!items.constFirst().second && dot > 0 && stem.endsWith(first.mid(dot), Qt::CaseInsensitive) && stem.size() > first.size() - dot)
        stem.chop(first.size() - dot);
    QStringList others = QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    return arkeBatchNames(stem, items, others);
}

void FileActions::copy(const QStringList &paths, bool cut)
{
    if (paths.isEmpty())
        return;
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        app->clipboard()->setMimeData(encodeClipboardFiles(paths, cut));
    emit message(cut ? tr("已剪切 %n 项", nullptr, int(paths.size())) : tr("已复制 %n 项", nullptr, int(paths.size())),
                 QStringLiteral("info"), false);
}

void FileActions::paste(const QString &folder)
{
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app || folder.isEmpty())
        return;
    const ClipboardFiles files = decodeClipboardFiles(app->clipboard()->mimeData());
    if (files.paths.isEmpty()) {
        pasteData(folder, app->clipboard()->mimeData());
        return;
    }
    transfer(files.paths, folder, files.cut);
    if (files.cut)
        app->clipboard()->clear(); // a cut is pasted once, as in Dolphin
}

// no files, but a picture or text: a new .png or UTF-8 .txt here named after the date and time, selected, and made
// like a new file so Ctrl+Z removes it (Arke ops/clipboard.rs:236-243, 365-440 paste_data_as_file; paste_data.rs)
bool FileActions::pasteData(const QString &folder, const QMimeData *data)
{
    if (!data || folder.isEmpty() || !offersPasteData(data->formats()))
        return false;
    const auto pasted = readPasteData(data->formats(), [data](const QString &f) { return data->data(f); });
    if (!pasted)
        return false;
    QSet<QString> existing;
    const QStringList names = QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QString &n : names)
        existing.insert(n.toLower());
    // ops.pasted_name (locales/operations.yml:2641)
    const QString name = pastedFileName(tr("粘贴"), QDateTime::currentDateTime(), pasted->ext, existing);
    const QString path = folder + QLatin1Char('/') + name;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        emit message(tr("新建文件 失败: %1 (%2)").arg(name, f.errorString()), QStringLiteral("error"), false);
        return false;
    }
    const bool written = f.write(pasted->bytes) == pasted->bytes.size();
    f.close();
    // the empty file stays when its bytes can't be written, and Ctrl+Z still removes it
    m_history.push(tr("新建文件"), {{UndoOp::Remove, path, {}, {}}}, true, tr("新建文件"));
    emit undoChanged();
    emit changed({folder}, {name}, false);
    if (!written)
        emit message(tr("新建文件 失败: %1 (%2)").arg(name, f.errorString()), QStringLiteral("error"), false);
    return written;
}

void FileActions::transfer(const QStringList &paths, const QString &folder, bool move)
{
    if (paths.isEmpty() || folder.isEmpty())
        return;
    // into a zip, or out of an archive: the archive's own operations (Arke remote_shell/archive_ops.rs)
    if (m_inArchive && m_inArchive(folder) && m_archiveEdit.putIn) {
        m_archiveEdit.putIn(paths, folder, move);
        return;
    }
    if (inArchive(paths.constFirst()) && m_archiveEdit.takeOut) {
        m_archiveEdit.takeOut(paths, folder, move);
        return;
    }
    const QString title = move ? tr("移动 %n 项到 %1", nullptr, int(paths.size())).arg(QFileInfo(folder).fileName())
                               : tr("复制 %n 项到 %1", nullptr, int(paths.size())).arg(QFileInfo(folder).fileName());
    JobSpec spec{move ? JobKind::Move : JobKind::Copy, paths, folder, {}};
    spec.settleFirst = true; // every name taken there in one question, before anything runs (conflicts.rs)
    start(spec, title, move ? QStringLiteral("arrow-right") : QStringLiteral("copy"));
}

void FileActions::rename(const QString &path, const QString &newName)
{
    const QStringList batch = std::exchange(m_renameBatch, {});
    if (batch.size() > 1 && batch.contains(path) && !newName.trimmed().isEmpty() && !newName.contains(QLatin1Char('/'))) {
        const QStringList names = batchNames(batch, newName);
        QStringList sources, targets;
        for (qsizetype i = 0; i < batch.size() && i < names.size(); ++i) {
            if (QFileInfo(batch.at(i)).fileName() == names.at(i))
                continue;
            sources.append(batch.at(i));
            targets.append(parentOf(batch.at(i)) + QLatin1Char('/') + names.at(i));
        }
        if (!sources.isEmpty()) {
            JobSpec spec{JobKind::RenameMany, sources, {}, {}};
            spec.targets = targets;
            start(spec, tr("重命名 %n 项", nullptr, int(sources.size())), QStringLiteral("pencil"));
        }
        return;
    }
    const QString name = newName.trimmed();
    if (path.isEmpty() || name.isEmpty() || name == QFileInfo(path).fileName())
        return;
    if (inArchive(path) && m_archiveEdit.rename) {
        m_archiveEdit.rename(path, name);
        return;
    }
    if (name.contains(QLatin1Char('/')) || name == QLatin1String(".") || name == QLatin1String("..")) {
        emit message(tr("名称里不能有 “/”"), QStringLiteral("error"), false);
        emit viewRequested(QStringLiteral("renameAgain"), {path}, name); // rename.rs RenameAgain: the text stays
        return;
    }
    // ops/rename.rs commit_rename_inner: a file's extension changed asks first (settings warn_extension_change)
    if (m_warnExt && !QFileInfo(path).isDir() && extensionChanged(QFileInfo(path).fileName(), name)) {
        emit viewRequested(QStringLiteral("confirmRenameExt"), {path}, name);
        return;
    }
    renameChecked(path, name);
}

void FileActions::renameAgreed(const QString &path, const QString &newName)
{
    const QString name = newName.trimmed();
    if (path.isEmpty() || name.isEmpty() || name.contains(QLatin1Char('/')))
        return;
    renameChecked(path, name);
}

void FileActions::renameChecked(const QString &path, const QString &name)
{
    const QString target = parentOf(path) + QLatin1Char('/') + name;
    const QFileInfo item(path), existing(target);
    // ops/taken_name.rs instead(): another item has the name (not the item itself spelled otherwise)
    if (existing.exists() && existing.canonicalFilePath() != item.canonicalFilePath()) {
        if (item.isDir() && !item.isSymLink()) {
            if (existing.isDir() && !existing.isSymLink()) {
                emit viewRequested(QStringLiteral("confirmRenameMerge"), {path, name}, existing.fileName());
            } else {
                emit message(tr("无法重命名: 已有 “%1”").arg(name), QStringLiteral("error"), false);
                emit viewRequested(QStringLiteral("renameAgain"), {path}, name);
            }
            return;
        }
        if (existing.isDir()) {
            emit message(tr("无法重命名: 已有 “%1”").arg(name), QStringLiteral("error"), false);
            emit viewRequested(QStringLiteral("renameAgain"), {path}, name);
            return;
        }
        emit viewRequested(QStringLiteral("confirmRenameTaken"), {path, name}, QFileInfo(freeName(target)).fileName());
        return;
    }
    start({JobKind::Rename, {path}, target, {}}, tr("重命名为 %1").arg(name), QStringLiteral("pencil"));
}

void FileActions::mergeInto(const QString &path, const QString &name)
{
    const QString into = parentOf(path) + QLatin1Char('/') + name;
    if (!QFileInfo(path).isDir() || !QFileInfo(into).isDir() || name.contains(QLatin1Char('/')))
        return;
    QStringList inside;
    for (const QFileInfo &fi : QDir(path).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        inside.append(fi.absoluteFilePath());
    if (inside.isEmpty()) {
        QDir().rmdir(path);
        emit changed({parentOf(path)}, {name}, false);
        return;
    }
    const quint64 id = start({JobKind::Move, inside, into, {}}, tr("合并到 %1").arg(name), QStringLiteral("folder-input"));
    if (id)
        m_removeWhenEmpty.insert(id, path);
}

bool FileActions::extensionChanged(const QString &oldName, const QString &newName)
{
    const auto ext = [](const QString &n) {
        const qsizetype dot = n.lastIndexOf(QLatin1Char('.'));
        return dot > 0 ? n.mid(dot + 1).toLower() : QString();
    };
    const auto has = [](const QString &n) { return n.lastIndexOf(QLatin1Char('.')) > 0; };
    return has(oldName) != has(newName) || ext(oldName) != ext(newName);
}

void FileActions::setWarnExtensionChange(bool on)
{
    if (m_warnExt == on)
        return;
    m_warnExt = on;
    emit menuSettingsChanged();
}

void FileActions::trash(const QStringList &paths)
{
    if (!paths.isEmpty())
        start({JobKind::Trash, paths, {}, {}}, tr("移到回收站 %n 项", nullptr, int(paths.size())), QStringLiteral("trash"));
}

void FileActions::deleteForGood(const QStringList &paths)
{
    if (!paths.isEmpty() && inArchive(paths.constFirst()) && m_archiveEdit.remove) {
        m_archiveEdit.remove(paths);
        return;
    }
    if (!paths.isEmpty())
        start({JobKind::Delete, paths, {}, {}}, tr("永久删除 %n 项", nullptr, int(paths.size())), QStringLiteral("circle-x"));
}

void FileActions::create(const QString &folder, bool folderNotFile)
{
    if (m_inArchive && m_inArchive(folder) && m_archiveEdit.create) {
        m_archiveEdit.create(folder, folderNotFile);
        return;
    }
    // Arke's names: ops.new_folder_name, ops.new_text_file_name (locales/operations.yml:2605, 2623)
    const QString name = folderNotFile ? tr("新建文件夹") : tr("新建文本文档") + QStringLiteral(".txt");
    start({folderNotFile ? JobKind::Mkdir : JobKind::Touch, {}, folder + QLatin1Char('/') + name, {}},
          folderNotFile ? tr("新建文件夹") : tr("新建文件"), QStringLiteral("folder-plus"));
}

void FileActions::createFromTemplate(const QString &folder, const QString &templ)
{
    if (templ.isEmpty())
        return;
    // a template's new file is named as the template (Arke platform linux/templates.rs: item_name = its stem)
    start({JobKind::Touch, {templ}, folder + QLatin1Char('/') + QFileInfo(templ).fileName(), {}}, tr("新建文件"),
          QStringLiteral("folder-plus"));
}

void FileActions::moveToNewFolder(const QStringList &paths, const QString &folder)
{
    if (paths.isEmpty() || folder.isEmpty())
        return;
    // Arke ops/create.rs:199-275: a free "新建文件夹" beside the items, the items moved in, the folder selected and renamed
    JobSpec spec{JobKind::Move, paths, folder + QLatin1Char('/') + tr("新建文件夹"), {}};
    spec.makeTarget = true;
    start(spec, tr("移到新文件夹"), QStringLiteral("folder"));
}

void FileActions::goToLinkTarget(const QString &link)
{
    const QFileInfo fi(link);
    const QString target = fi.symLinkTarget();
    if (target.isEmpty()) {
        emit message(tr("无法读取此链接指向的位置：%1").arg(link), QStringLiteral("error"), false);
        return;
    }
    // Arke opens the folder that holds the target and selects it (AppEvent::RevealPath)
    emit viewRequested(QStringLiteral("reveal"), {target}, {});
}

bool FileActions::launch(const QStringList &argv, const QString &wd)
{
    return m_launch && m_launch(argv, wd);
}

void FileActions::openWith(const QString &appId, const QStringList &paths)
{
    // in an archive: copies of them, unpacked first (Arke packed.rs:70-87 open_packed_with)
    if (!paths.isEmpty() && inArchive(paths.constFirst()) && m_archiveEdit.copies) {
        m_archiveEdit.copies(paths, [this, appId](const QStringList &local) {
            if (!local.isEmpty())
                openWith(appId, local);
        });
        return;
    }
    const std::optional<DesktopApp> a = apps().app(appId);
    if (!a) {
        emit message(tr("找不到程序 %1").arg(appId), QStringLiteral("error"), false);
        return;
    }
    const QString wd = a->workingDir.isEmpty() ? (paths.isEmpty() ? QDir::homePath() : parentOf(paths.constFirst())) : a->workingDir;
    bool ok = true;
    for (QStringList argv : MimeApps::commandLines(*a, paths)) {
        if (a->terminal) {
            const QStringList term = terminalCommand(kdeglobalsFile());
            if (!term.isEmpty())
                argv = term + QStringList{QStringLiteral("-e")} + argv;
        }
        ok = launch(argv, wd) && ok;
    }
    if (!ok)
        emit message(tr("无法启动 %1").arg(a->name), QStringLiteral("error"), false);
}

void FileActions::openWithOther(const QStringList &paths)
{
    // in an archive: the chooser for a copy (Arke packed.rs:51-68 choose_app_for_packed)
    if (!paths.isEmpty() && inArchive(paths.constFirst()) && m_archiveEdit.copies) {
        m_archiveEdit.copies(paths.mid(0, 1), [this](const QStringList &local) {
            if (!local.isEmpty())
                openWithOther(local);
        });
        return;
    }
    // KDE's own program chooser, through the OpenURI portal with ask=true
    for (const QString &p : paths.mid(0, 1)) {
        const int fd = ::open(QFile::encodeName(p).constData(), O_PATH | O_CLOEXEC);
        if (fd < 0)
            continue;
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
                                                        QStringLiteral("/org/freedesktop/portal/desktop"),
                                                        QStringLiteral("org.freedesktop.portal.OpenURI"), QStringLiteral("OpenFile"));
        QVariantMap options{{QStringLiteral("ask"), true}};
        m << QString() << QVariant::fromValue(QDBusUnixFileDescriptor(fd)) << options;
        ::close(fd);
        const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
        if (reply.type() == QDBusMessage::ErrorMessage)
            emit message(tr("无法打开程序选择: %1").arg(reply.errorMessage()), QStringLiteral("error"), false);
    }
}

void FileActions::openTerminal(const QString &folder)
{
    const QStringList term = terminalCommand(kdeglobalsFile());
    if (term.isEmpty() || !launch(term, folder))
        emit message(tr("没有找到终端程序"), QStringLiteral("error"), false);
}

quint64 FileActions::start(const JobSpec &spec, const QString &title, const QString &icon, Origin origin,
                           const QString &baseText, const QString &baseVerb)
{
    m_lastSpec = spec;
    const quint64 id = m_nextId++;
    auto *r = new Running;
    r->spec = spec;
    // an undo or redo puts items back where the user had them: nothing is asked, what is in the way is kept beside
    if (origin != Origin::Do)
        r->spec.decidedAll = true;
    r->job = new FileJob(r->spec, this);
    r->origin = origin;
    r->baseText = baseText;
    r->verb = baseVerb.isEmpty() ? verbFor(spec.kind) : baseVerb;
    r->row.id = id;
    r->row.title = title;
    r->row.iconName = icon;
    r->row.state = QStringLiteral("queued");
    switch (spec.kind) {
    case JobKind::Copy:
    case JobKind::Move:
        r->folders << spec.target;
        for (const QString &s : spec.sources) {
            if (!r->folders.contains(parentOf(s)))
                r->folders << parentOf(s);
        }
        break;
    case JobKind::Mkdir:
    case JobKind::Touch:
    case JobKind::Rename:
        r->folders << parentOf(spec.target);
        break;
    case JobKind::RenameMany:
        for (const QString &t : spec.targets) {
            if (!r->folders.contains(parentOf(t)))
                r->folders << parentOf(t);
        }
        break;
    case JobKind::Undo:
        for (const UndoOp &op : spec.undo) {
            for (const QString &p : {op.from, op.to, op.trashed.originalPath}) {
                if (!p.isEmpty() && !r->folders.contains(parentOf(p)))
                    r->folders << parentOf(p);
            }
        }
        break;
    default:
        for (const QString &s : spec.sources) {
            if (!r->folders.contains(parentOf(s)))
                r->folders << parentOf(s);
        }
    }
    m_running.insert(id, r);
    connect(r->job, &FileJob::progressed, this, [this, id](const JobProgress &p) { progressed(id, p); });
    connect(r->job, &FileJob::finished, this, [this, id](const JobResult &res) { finished(id, res); });
    connect(r->job, &FileJob::checking, this, [this, id] {
        if (Running *r = m_running.value(id)) {
            r->row.state = QStringLiteral("checking");
            r->row.detail = tr("正在检查名称…");
            if (r->shown)
                m_jobs.update(r->row);
        }
    });
    connect(r->job, &FileJob::conflictsFound, this, [this, id](const QList<Conflict> &found) {
        Running *r = m_running.value(id);
        if (!r)
            return;
        r->row.state = QStringLiteral("asking");
        r->row.detail = tr("等待你的选择");
        showRow(id);
        m_conflicts.ask(id, r->spec.target, found);
    });
    // a job that takes longer than a moment shows in the panel
    QTimer::singleShot(400, this, [this, id] { showRow(id); });
    // its turn in the queue (op_queue.rs): at once unless a job in its way runs
    r->ticket = m_queue.enter(r->spec);
    m_tickets.insert(r->ticket, id);
    if (!r->started && m_running.contains(id)) {
        const int place = m_queue.place(r->ticket);
        r->row.detail = place > 0 ? tr("排队中（第 %1 / %2）").arg(place).arg(m_queue.waitingCount()) : tr("排队中");
    }
    return id;
}

void FileActions::run(quint64 id)
{
    Running *r = m_running.value(id);
    if (!r || r->started)
        return;
    r->started = true;
    r->row.state = QStringLiteral("running");
    r->row.detail.clear();
    if (r->shown)
        m_jobs.update(r->row);
    r->job->start();
}

void FileActions::showRow(quint64 id)
{
    Running *r = m_running.value(id);
    if (!r || r->shown)
        return;
    r->shown = true;
    m_jobs.add(r->row);
    emit jobsChanged();
}

// a running row's line, in the operation center's words (op_center.rs, operations.yml ops.state_*): 已完成 N% or
// 已处理 N 项, then the speed (每秒 12 MB or 每秒 N 项) and, past the first moments, 剩余约 …
void FileActions::progressed(quint64 id, const JobProgress &p)
{
    Running *r = m_running.value(id);
    if (!r)
        return;
    r->row.progress = p.bytesTotal > 0 ? double(p.bytesDone) / double(p.bytesTotal)
                    : p.itemsTotal > 0 ? double(p.itemsDone) / double(p.itemsTotal) : -1;
    if (r->row.state == QLatin1String("paused"))
        return;
    QStringList parts;
    if (r->row.progress >= 0)
        parts.append(tr("已完成 %1%").arg(std::min(99, int(r->row.progress * 100))));
    else
        parts.append(tr("已处理 %1 项").arg(p.itemsDone));
    const qint64 ms = r->clock.elapsed();
    if (ms > 500) {
        const double perSec = p.bytesTotal > 0 ? double(p.bytesDone) * 1000.0 / double(ms) : double(p.itemsDone) * 1000.0 / double(ms);
        if (perSec > 0) {
            parts.append(p.bytesTotal > 0 ? tr("每秒 %1").arg(sizeText(qint64(perSec))) : tr("每秒 %1 项").arg(qint64(perSec)));
            // estimated only past 3 % and 3 s (op_center.rs ETA_MIN_FRACTION, ETA_MIN_ELAPSED)
            if (r->row.progress >= 0.03 && ms >= 3000 && r->row.progress < 1) {
                const qint64 left = qint64(double(ms) * (1.0 - r->row.progress) / r->row.progress);
                parts.append(tr("剩余约 %1").arg(durationText(left)));
            }
        }
    }
    r->row.detail = parts.join(QStringLiteral(" · "));
    if (r->shown)
        m_jobs.update(r->row);
}

void FileActions::finished(quint64 id, const JobResult &res)
{
    Running *r = m_running.take(id);
    if (!r)
        return;
    const JobSpec spec = r->spec;
    r->job->deleteLater();
    m_tickets.remove(r->ticket);
    m_queue.leave(r->ticket);
    m_conflicts.drop(id);
    if (const QString merged = m_removeWhenEmpty.take(id); !merged.isEmpty())
        QDir().rmdir(merged); // ops/taken_name.rs: the folder goes once nothing is left in it

    // a job (or a redo) goes on the undo stack, an undo on the redo stack; a new job ends what could be redone
    // (undo.rs push: `fresh` is anything but a redo)
    const bool undoable = !res.undo.isEmpty() && r->origin != Origin::Undo;
    bool redoable = false;
    if (undoable) {
        m_history.push(r->verb, res.undo, r->origin == Origin::Do, r->origin == Origin::Redo ? r->baseText : r->row.title, id);
        emit undoChanged();
    } else if (r->origin == Origin::Undo && !res.undo.isEmpty()) {
        m_history.pushRedo(r->verb, res.undo, r->baseText, id);
        redoable = true;
        emit undoChanged();
    }

    // what to select afterwards: the new names in the folder they went to
    QStringList select;
    for (const QString &p : res.created)
        select.append(QFileInfo(p).fileName());
    // a new folder or file, and the folder items were moved into, are renamed in place
    const bool renameFirst = (spec.kind == JobKind::Mkdir || spec.kind == JobKind::Touch || spec.makeTarget) && !res.created.isEmpty();
    if (spec.makeTarget && !res.created.isEmpty())
        select = {QFileInfo(res.created.constFirst()).fileName()};
    emit changed(r->folders, select, renameFirst);

    QString text;
    QString kind = QStringLiteral("success");
    if (!res.errors.isEmpty()) {
        kind = QStringLiteral("error");
        const JobError &e = res.errors.constFirst();
        text = tr("%1 失败: %2 (%3)").arg(r->row.title, QFileInfo(e.path).fileName(), e.message);
        if (res.errors.size() > 1)
            text += tr(", 另有 %n 项失败", nullptr, int(res.errors.size() - 1));
    } else if (res.cancelled) {
        kind = QStringLiteral("info");
        text = tr("%1: 已取消").arg(r->row.title);
    } else if (r->origin == Origin::Undo) {
        text = tr("已撤销");
    } else if (r->origin == Origin::Redo) {
        text = tr("已重做");
    } else if (spec.kind != JobKind::Mkdir && spec.kind != JobKind::Touch && spec.kind != JobKind::Rename) {
        text = tr("已%1").arg(r->row.title);
    }
    if (!res.noTrash.isEmpty())
        emit viewRequested(QStringLiteral("confirmDeleteNoTrash"), res.noTrash, {});
    // the system refused a name typed in the box: the box comes back with it (ops/rename.rs:36-57 RenameAgain, #2150)
    if (spec.kind == JobKind::Rename && r->origin == Origin::Do && !res.errors.isEmpty() && !spec.sources.isEmpty())
        emit viewRequested(QStringLiteral("renameAgain"), {spec.sources.constFirst()}, QFileInfo(spec.target).fileName());

    if (r->shown) {
        // the finished row stays in the list (op_center.rs: its result kept for later) until 清除已完成
        r->row.state = !res.errors.isEmpty() ? QStringLiteral("failed") : res.cancelled ? QStringLiteral("cancelled") : QStringLiteral("done");
        r->row.progress = 1;
        r->row.canUndo = undoable;
        r->row.canRedo = redoable;
        const int items = spec.kind == JobKind::Undo ? int(spec.undo.size()) : std::max<int>(1, int(spec.sources.size()));
        const QString took = durationText(r->clock.elapsed());
        if (res.cancelled) {
            r->row.detail = tr("已取消 · 已完成 %1 项").arg(std::max(0, items - int(res.errors.size())));
        } else if (!res.errors.isEmpty()) {
            r->row.detail = tr("失败：%1").arg(res.errors.constFirst().message);
            r->row.canRetry = spec.kind == JobKind::Copy || spec.kind == JobKind::Move || spec.kind == JobKind::Trash
                              || spec.kind == JobKind::Delete;
            QVariantList failures;
            QStringList failed;
            for (const JobError &e : res.errors) {
                failures.append(QVariantMap{{QStringLiteral("name"), QFileInfo(e.path).fileName()}, {QStringLiteral("reason"), e.message}});
                if (spec.sources.contains(e.path))
                    failed.append(e.path);
            }
            r->row.failures = failures;
            if (r->row.canRetry) {
                JobSpec again = spec;
                if (!failed.isEmpty())
                    again.sources = failed;
                m_failedSpecs.insert(id, again);
            }
        } else {
            r->row.detail = tr("已完成 · %1 项 · %2").arg(items).arg(took);
        }
        m_jobs.update(r->row);
        m_jobs.trimFinished(20);
        emit jobsChanged();
    } else if (!text.isEmpty()) {
        emit message(text, kind, undoable);
    }
    delete r;
}

void FileActions::replay(const UndoStack::Entry &e, Origin origin)
{
    const bool redo = origin == Origin::Redo;
    start({JobKind::Undo, {}, {}, e.ops}, (redo ? tr("重做“%1”") : tr("撤销“%1”")).arg(e.verb),
          redo ? QStringLiteral("redo-2") : QStringLiteral("undo-2"), origin, e.title, e.verb);
}

// Ctrl+Z: the last operation, from any pane (undo.rs undo_file_op): a blocked one says so and undoes nothing older
void FileActions::undo()
{
    UndoStack::Entry e;
    switch (m_history.takeLast(&e)) {
    case UndoStack::Outcome::Nothing:
        emit message(UndoStack::nothingToUndo(), QStringLiteral("info"), false);
        return;
    case UndoStack::Outcome::Blocked:
        emit message(UndoStack::blockedText(), QStringLiteral("info"), false);
        return;
    case UndoStack::Outcome::Done:
        break;
    }
    emit undoChanged();
    replay(e, Origin::Undo);
}

void FileActions::redo()
{
    UndoStack::Entry e;
    if (!m_history.takeLastRedo(&e)) {
        emit message(UndoStack::nothingToRedo(), QStringLiteral("info"), false);
        return;
    }
    emit undoChanged();
    replay(e, Origin::Redo);
}

namespace {

RenameRule ruleFrom(const QVariantMap &m)
{
    RenameRule r;
    const QString mode = m.value(QStringLiteral("mode")).toString();
    r.mode = mode == QLatin1String("number") ? RenameRule::Mode::Number
           : mode == QLatin1String("case") ? RenameRule::Mode::Case : RenameRule::Mode::Replace;
    r.find = m.value(QStringLiteral("find")).toString();
    r.replace = m.value(QStringLiteral("replace")).toString();
    r.regex = m.value(QStringLiteral("regex")).toBool();
    r.matchCase = m.value(QStringLiteral("matchCase")).toBool();
    if (m.contains(QStringLiteral("pattern")))
        r.pattern = m.value(QStringLiteral("pattern")).toString();
    r.start = m.value(QStringLiteral("start"), 1).toInt();
    r.step = m.value(QStringLiteral("step"), 1).toInt();
    const QString c = m.value(QStringLiteral("letterCase")).toString();
    r.letterCase = c == QLatin1String("upper") ? RenameRule::Case::Upper
                 : c == QLatin1String("title") ? RenameRule::Case::Title : RenameRule::Case::Lower;
    r.includeExtension = m.value(QStringLiteral("includeExtension")).toBool();
    return r;
}

QString statusName(RenameRow::Status s)
{
    switch (s) {
    case RenameRow::Status::Unchanged: return QStringLiteral("unchanged");
    case RenameRow::Status::Ok: return QStringLiteral("ok");
    case RenameRow::Status::Invalid: return QStringLiteral("invalid");
    case RenameRow::Status::Duplicate: return QStringLiteral("duplicate");
    case RenameRow::Status::Exists: return QStringLiteral("exists");
    }
    return {};
}

const struct
{
    MenuTarget target;
    const char *name;
} kTargets[] = {{MenuTarget::File, "file"}, {MenuTarget::Folder, "folder"}, {MenuTarget::Multi, "multi"}, {MenuTarget::Empty, "empty"}};

} // namespace

QVariantMap FileActions::previewRename(const QStringList &paths, const QVariantMap &rule) const
{
    const RenamePlan plan = planRenames(paths, ruleFrom(rule));
    QVariantList rows;
    rows.reserve(plan.rows.size());
    for (const RenameRow &r : plan.rows)
        rows.append(QVariantMap{{QStringLiteral("oldName"), r.oldName}, {QStringLiteral("newName"), r.newName},
                                {QStringLiteral("status"), statusName(r.status)}});
    return {{QStringLiteral("rows"), rows}, {QStringLiteral("error"), plan.error},
            {QStringLiteral("changed"), plan.changed}, {QStringLiteral("runnable"), plan.runnable()}};
}

bool FileActions::renameMany(const QStringList &paths, const QVariantMap &rule)
{
    const RenamePlan plan = planRenames(paths, ruleFrom(rule));
    if (!plan.runnable())
        return false;
    JobSpec spec{JobKind::RenameMany, plan.sources(), {}, {}};
    spec.targets = plan.targets();
    start(spec, tr("批量重命名 %n 项", nullptr, plan.changed), QStringLiteral("text-cursor-input"));
    return true;
}

void FileActions::setCommandsFile(const QString &file)
{
    m_commandsFile = file;
    m_commands.reset();
    emit commandsChanged();
}

CustomCommands &FileActions::customCommands() const
{
    if (!m_commands) {
        m_commands = std::make_unique<CustomCommands>(m_commandsFile.isEmpty() ? CustomCommands::defaultFile() : m_commandsFile);
        m_commands->load();
    }
    return *m_commands;
}

QVariantList FileActions::commandList() const
{
    QVariantList out;
    for (const CustomCommand &c : customCommands().commands()) {
        QStringList targets;
        for (const auto &t : kTargets) {
            if (c.targets & MenuTargets(t.target))
                targets.append(QLatin1String(t.name));
        }
        out.append(QVariantMap{{QStringLiteral("name"), c.name}, {QStringLiteral("command"), c.command},
                               {QStringLiteral("targets"), targets}, {QStringLiteral("mimeTypes"), c.mimeTypes},
                               {QStringLiteral("icon"), c.icon}});
    }
    return out;
}

bool FileActions::setCommands(const QVariantList &commands)
{
    QList<CustomCommand> list;
    for (const QVariant &v : commands) {
        const QVariantMap m = v.toMap();
        CustomCommand c;
        c.name = m.value(QStringLiteral("name")).toString().trimmed();
        c.command = m.value(QStringLiteral("command")).toString().trimmed();
        if (c.name.isEmpty() || c.command.isEmpty())
            continue;
        if (m.contains(QStringLiteral("targets"))) {
            c.targets = 0;
            const QStringList names = m.value(QStringLiteral("targets")).toStringList();
            for (const auto &t : kTargets) {
                if (names.contains(QLatin1String(t.name)))
                    c.targets |= MenuTargets(t.target);
            }
            if (c.targets == 0)
                c.targets = kAnyItem;
        }
        c.mimeTypes = m.value(QStringLiteral("mimeTypes")).toStringList();
        c.mimeTypes.removeAll(QString());
        if (!m.value(QStringLiteral("icon")).toString().isEmpty())
            c.icon = m.value(QStringLiteral("icon")).toString();
        list.append(c);
    }
    CustomCommands &cc = customCommands();
    if (cc.readOnly()) {
        emit message(tr("%1 是更新版本的 HX-Erabu 写的, 这里只读, 没有改动").arg(cc.file()), QStringLiteral("error"), false);
        return false;
    }
    // what a newer build added to a command stays with the command of that name
    for (CustomCommand &c : list) {
        for (const CustomCommand &old : cc.commands())
            if (old.name == c.name)
                c.unknown = old.unknown;
    }
    cc.setCommands(list);
    const bool ok = cc.save();
    emit commandsChanged();
    if (!ok)
        emit message(tr("无法保存命令到 %1: %2").arg(cc.file(), cc.error()), QStringLiteral("error"), false);
    return ok;
}

QStringList FileActions::previewCommand(const QString &command, const QVariantMap &view) const
{
    return CustomCommands::expand(command, contextFor(view));
}

QList<MenuEntry> FileActions::commandEntries(const MenuContext &c) const
{
    const CustomCommands &cc = customCommands();
    QList<MenuEntry> out;
    for (int i : cc.applicable(c)) {
        const CustomCommand &cmd = cc.commands().at(i);
        MenuEntry e;
        e.id = QString::number(i);
        e.text = cmd.name;
        // a Lucide name, an absolute image path, or else a theme icon (with the terminal glyph to fall back on)
        if (cmd.icon.startsWith(QLatin1Char('/')) || cmd.icon.contains(QLatin1Char(':'))) {
            e.icon = cmd.icon;
        } else {
            e.icon = QStringLiteral("square-terminal");
            e.themeIcon = cmd.icon;
        }
        out.append(e);
    }
    return out;
}

void FileActions::runCommand(int index, const MenuContext &c)
{
    const CustomCommands &cc = customCommands();
    if (c.picking || index < 0 || index >= cc.commands().size()) // a chooser window for another app runs nothing
        return;
    const CustomCommand &cmd = cc.commands().at(index);
    QString error;
    const QStringList argv = CustomCommands::expand(cmd.command, c, &error);
    if (argv.isEmpty()) {
        emit message(tr("命令 “%1” 有误: %2").arg(cmd.name, error), QStringLiteral("error"), false);
        return;
    }
    const QString wd = c.folder.startsWith(QLatin1String("recent:")) || c.folder.isEmpty() ? QDir::homePath() : c.folder;
    if (!launch(argv, wd))
        emit message(tr("无法启动 “%1”: %2").arg(cmd.name, argv.constFirst()), QStringLiteral("error"), false);
}

void FileActions::setServiceMenus(ServiceMenus menus, ServiceMenus::Probes probes)
{
    m_services = std::make_unique<ServiceMenus>(std::move(menus));
    m_serviceProbes = std::move(probes);
    m_serviceProbesSet = true;
}

namespace {

// file_actions.rs bus::has_owner / call_says_yes, with the 500 ms Arke allows a menu
bool busHasOwner(const QString &name)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                    QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameHasOwner"));
    m << name;
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 500);
    return r.type() == QDBusMessage::ReplyMessage && r.arguments().value(0).toBool();
}

bool busCallSaysYes(const QString &spec, const QStringList &uris)
{
    const QStringList w = spec.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QString service, path, interface, method;
    if (w.size() == 4) {
        service = w[0], path = w[1], interface = w[2], method = w[3];
    } else if (w.size() == 3 && w[2].contains(QLatin1Char('.'))) {
        service = w[0], path = w[1];
        interface = w[2].section(QLatin1Char('.'), 0, -2);
        method = w[2].section(QLatin1Char('.'), -1);
    } else {
        return false;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, interface, method);
    m << uris;
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 500);
    return r.type() == QDBusMessage::ReplyMessage && r.arguments().value(0).toBool();
}

} // namespace

QList<MenuEntry> FileActions::moreEntries(const MenuContext &c) const
{
    m_moreLaunches.clear();
    if (c.picking || c.inArchive || c.folder.startsWith(QLatin1String("recent:")))
        return {};
    if (!m_services)
        m_services = std::make_unique<ServiceMenus>(ServiceMenus::fromEnvironment());
    if (m_services->isEmpty())
        return {};
    QList<ServiceMenus::Item> items;
    for (const MenuItemInfo &i : c.items)
        items.append({i.path, i.isDir});
    static const QMimeDatabase db;
    const auto types = [](const ServiceMenus::Item &item) {
        const QMimeType t = item.isDir ? db.mimeTypeForName(QStringLiteral("inode/directory")) : db.mimeTypeForFile(item.path);
        QStringList lineage{t.name()};
        lineage += t.allAncestors();
        return lineage;
    };
    ServiceMenus::Probes probes = m_serviceProbes;
    if (!m_serviceProbesSet)
        probes = {busHasOwner, busCallSaysYes};
    const QList<ServiceMenus::Row> rows = m_services->rows(items, c.folder, types, probes);
    std::function<QList<MenuEntry>(const QList<ServiceMenus::Row> &, const QString &)> convert =
        [&](const QList<ServiceMenus::Row> &list, const QString &prefix) {
            QList<MenuEntry> out;
            int sub = 0;
            for (const ServiceMenus::Row &r : list) {
                MenuEntry e;
                if (r.kind == ServiceMenus::Row::Separator) {
                    e.separator = true;
                } else if (r.kind == ServiceMenus::Row::Submenu) {
                    e.id = prefix + QStringLiteral("s") + QString::number(sub++);
                    e.text = r.label;
                    e.children = convert(r.children, e.id + QLatin1Char('/'));
                } else {
                    e.id = prefix + QString::number(m_moreLaunches.size());
                    m_moreLaunches.append(r.launches);
                    e.text = r.label;
                    e.icon = QStringLiteral("ellipsis");
                    e.themeIcon = r.icon;
                }
                out.append(e);
            }
            return out;
        };
    return convert(rows, {});
}

void FileActions::runMoreOption(const QString &child, const MenuContext &c)
{
    bool ok = false;
    const int index = child.section(QLatin1Char('/'), -1).toInt(&ok);
    if (c.picking || !ok || index < 0 || index >= m_moreLaunches.size())
        return;
    for (const ServiceMenus::Launch &l : m_moreLaunches.at(index)) {
        QStringList argv = l.argv;
        if (l.terminal) {
            const QStringList term = terminalCommand(kdeglobalsFile());
            if (!term.isEmpty())
                argv = term + QStringList{QStringLiteral("-e")} + argv;
        }
        if (argv.isEmpty() || !launch(argv, l.dir.isEmpty() ? QDir::homePath() : l.dir))
            emit message(tr("无法启动 %1").arg(argv.value(0)), QStringLiteral("error"), false);
    }
}

void FileActions::cancelJob(int row)
{
    if (row < 0 || row >= m_jobs.rowCount())
        return;
    const quint64 id = m_jobs.at(row).id;
    if (Running *r = m_running.value(id)) {
        if (!r->started) {
            // still in the line: it goes without doing anything (op_queue.rs enter, Cancel)
            JobResult res;
            res.cancelled = true;
            finished(id, res);
            return;
        }
        r->row.detail = tr("正在停止…");
        m_jobs.update(r->row);
        m_conflicts.drop(id);
        r->job->settle(false, {});
        r->job->cancel();
        return;
    }
    if (const auto t = m_tasks.constFind(id); t != m_tasks.cend()) {
        t->cancel();
        return;
    }
    m_jobs.remove(id); // a finished row: dismiss
    emit jobsChanged();
}

void FileActions::pauseJob(int row, bool paused)
{
    if (row < 0 || row >= m_jobs.rowCount())
        return;
    if (Running *r = m_running.value(m_jobs.at(row).id)) {
        if (!r->started)
            return; // Pause is for a job past the queue (op_center.rs can_pause)
        r->job->setPaused(paused);
        // paused, it holds its items but not its drives: the large transfer behind it may start (op_queue.rs:498-517)
        m_queue.setJobPaused(r->ticket, paused);
        r->row.state = paused ? QStringLiteral("paused") : QStringLiteral("running");
        if (paused)
            r->row.detail = tr("已暂停");
        m_jobs.update(r->row);
    } else if (const auto t = m_tasks.constFind(m_jobs.at(row).id); t != m_tasks.cend()) {
        t->pause(paused);
        JobsModel::Row r = m_jobs.at(row);
        r.state = paused ? QStringLiteral("paused") : QStringLiteral("running");
        m_jobs.update(r);
    }
}

quint64 FileActions::addTask(const QString &title, const QString &icon, TaskControl control)
{
    const quint64 id = m_nextId++;
    m_tasks.insert(id, std::move(control));
    JobsModel::Row row;
    row.id = id;
    row.title = title;
    row.iconName = icon;
    m_jobs.add(row);
    emit jobsChanged();
    return id;
}

void FileActions::updateTask(quint64 id, double progress, const QString &detail)
{
    const int i = m_jobs.indexOf(id);
    if (i < 0 || !m_tasks.contains(id))
        return;
    JobsModel::Row r = m_jobs.at(i);
    r.progress = progress;
    r.detail = detail;
    m_jobs.update(r);
}

void FileActions::finishTask(quint64 id, bool ok, const QString &detail, const QStringList &folders, const QStringList &select)
{
    m_tasks.remove(id);
    const int i = m_jobs.indexOf(id);
    if (i >= 0) {
        JobsModel::Row r = m_jobs.at(i);
        r.state = ok ? QStringLiteral("done") : QStringLiteral("failed");
        r.progress = 1;
        r.detail = detail;
        m_jobs.update(r);
        m_jobs.trimFinished(20);
    }
    emit jobsChanged();
    if (!folders.isEmpty())
        emit changed(folders, select, false);
}

// 撤销 on a finished row: that operation, even when newer ones were done since (undo.rs undo_op)
void FileActions::undoJob(int row)
{
    if (row < 0 || row >= m_jobs.rowCount())
        return;
    JobsModel::Row j = m_jobs.at(row);
    const UndoStack::Entry *found = m_history.byJob(j.id);
    UndoStack::Entry e;
    if (!found || m_history.take(found->id, &e) != UndoStack::Outcome::Done) {
        emit message(UndoStack::nothingToUndo(), QStringLiteral("info"), false);
        return;
    }
    j.canUndo = false;
    m_jobs.update(j);
    emit undoChanged();
    replay(e, Origin::Undo);
}

// 重做 on a finished undo (undo.rs redo_op)
void FileActions::redoJob(int row)
{
    if (row < 0 || row >= m_jobs.rowCount())
        return;
    JobsModel::Row j = m_jobs.at(row);
    const UndoStack::Entry *found = m_history.redoByJob(j.id);
    UndoStack::Entry e;
    if (!found || !m_history.takeRedo(found->id, &e)) {
        emit message(UndoStack::nothingToRedo(), QStringLiteral("info"), false);
        return;
    }
    j.canRedo = false;
    m_jobs.update(j);
    emit undoChanged();
    replay(e, Origin::Redo);
}

void FileActions::retryJob(int row)
{
    if (row < 0 || row >= m_jobs.rowCount())
        return;
    JobsModel::Row j = m_jobs.at(row);
    if (!m_failedSpecs.contains(j.id))
        return;
    const JobSpec again = m_failedSpecs.take(j.id);
    j.canRetry = false;
    m_jobs.update(j);
    start(again, j.title, j.iconName);
}

void FileActions::clearFinished()
{
    m_jobs.clearFinished();
    for (auto it = m_failedSpecs.begin(); it != m_failedSpecs.end();) {
        if (m_jobs.indexOf(it.key()) < 0)
            it = m_failedSpecs.erase(it);
        else
            ++it;
    }
    emit jobsChanged();
}

void FileActions::setQueuePaused(bool paused)
{
    if (m_queue.paused() == paused)
        return;
    m_queue.setPaused(paused);
    emit jobsChanged();
}

bool FileActions::hasFinished() const
{
    for (int i = 0; i < m_jobs.rowCount(); ++i) {
        const QString st = m_jobs.at(i).state;
        if (st == QLatin1String("done") || st == QLatin1String("failed") || st == QLatin1String("cancelled"))
            return true;
    }
    return false;
}

int FileActions::runningJobs() const
{
    return int(m_running.size() + m_tasks.size());
}

QVariantMap FileActions::properties(const QStringList &paths)
{
    static const QMimeDatabase db;
    stopMeasuring();
    QVariantMap m;
    if (paths.isEmpty())
        return m;
    const QFileInfo fi(paths.constFirst());
    if (paths.size() == 1) {
        const QMimeType t = fi.isDir() ? db.mimeTypeForName(QStringLiteral("inode/directory")) : db.mimeTypeForFile(fi);
        m.insert(QStringLiteral("name"), fi.fileName().isEmpty() ? fi.absoluteFilePath() : fi.fileName());
        m.insert(QStringLiteral("type"), t.comment() + QStringLiteral(" (") + t.name() + QLatin1Char(')'));
        m.insert(QStringLiteral("modified"), timeText(fi.lastModified()));
        m.insert(QStringLiteral("accessed"), timeText(fi.lastRead()));
        m.insert(QStringLiteral("created"), timeText(fi.birthTime()));
        m.insert(QStringLiteral("permissions"), permText(fi.permissions(), fi.isDir()));
        m.insert(QStringLiteral("owner"), fi.owner() + QLatin1Char(':') + fi.group());
        if (fi.isSymLink())
            m.insert(QStringLiteral("linkTarget"), fi.symLinkTarget());
        m.insert(QStringLiteral("icon"), fi.isDir() ? QStringLiteral("folder") : QStringLiteral("file"));
    } else {
        m.insert(QStringLiteral("name"), tr("%n 项", nullptr, int(paths.size())));
        m.insert(QStringLiteral("icon"), QStringLiteral("layers"));
    }
    m.insert(QStringLiteral("location"), fi.absolutePath());
    const bool anyDir = std::any_of(paths.begin(), paths.end(), [](const QString &p) { return QFileInfo(p).isDir(); });
    if (!anyDir) {
        qint64 b = 0;
        for (const QString &p : paths)
            b += QFileInfo(p).size();
        m.insert(QStringLiteral("size"), sizeText(b) + QStringLiteral(" (") + QLocale().toString(b) + tr(" 字节)"));
        return m;
    }
    m.insert(QStringLiteral("size"), tr("计算中…"));
    auto stop = std::make_shared<std::atomic_bool>(false);
    m_measureStop = stop;
    QPointer<FileActions> self(this);
    QThreadPool::globalInstance()->start([self, stop, paths] {
        const TreeSize t = measure(paths, stop.get());
        if (stop->load())
            return;
        QMetaObject::invokeMethod(self, [self, stop, t] {
            if (self && !stop->load())
                emit self->propertiesMeasured(t.bytes, t.files, t.folders, true);
        }, Qt::QueuedConnection);
    });
    return m;
}

void FileActions::stopMeasuring()
{
    if (m_measureStop)
        *m_measureStop = true;
    m_measureStop.reset();
}

} // namespace erabu
