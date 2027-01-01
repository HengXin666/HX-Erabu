#include "FileActions.h"

#include "DesktopFiles.h"
#include "FileClipboard.h"
#include "StandardMenu.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QThreadPool>
#include <QTimer>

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
    default: return {};
    }
}

QHash<int, QByteArray> JobsModel::roleNames() const
{
    return {{TitleRole, "title"}, {ProgressRole, "progress"}, {DetailRole, "detail"},
            {StateRole, "state"}, {CanUndoRole, "canUndo"}, {IconNameRole, "iconName"}};
}

void JobsModel::add(const Row &row)
{
    beginInsertRows({}, int(m_rows.size()), int(m_rows.size()));
    m_rows.append(row);
    endInsertRows();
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
    JobsModel::Row row;
    QElapsedTimer clock;
    bool shown = false;   // in the panel (jobs that end quickly only toast)
    QStringList folders;  // to reload afterwards
};

FileActions::FileActions(QObject *parent) : QObject(parent)
{
    StandardMenuHooks hooks;
    hooks.run = [this](const QString &id, const MenuContext &c, const QString &child) { act(id, c, child); };
    hooks.openWith = [this](const MenuContext &c) { return openWithEntries(c); };
    hooks.commands = [this](const MenuContext &c) { return commandEntries(c); };
    addStandardActions(m_registry, hooks);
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

QString FileActions::undoText() const
{
    return m_undo.isEmpty() ? QString() : tr("撤销%1").arg(m_undo.constLast().text);
}

QString FileActions::redoText() const
{
    return m_redo.isEmpty() ? QString() : tr("重做%1").arg(m_redo.constLast().text);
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

QVariantMap FileActions::conflict() const
{
    if (m_questions.isEmpty())
        return {};
    const Question &q = m_questions.constFirst();
    const QFileInfo s(q.source), t(q.target);
    return {{QStringLiteral("source"), q.source},
            {QStringLiteral("target"), q.target},
            {QStringLiteral("name"), t.fileName()},
            {QStringLiteral("folder"), t.absolutePath()},
            {QStringLiteral("sourceSize"), s.isDir() ? QString() : sizeText(s.size())},
            {QStringLiteral("targetSize"), t.isDir() ? QString() : sizeText(t.size())},
            {QStringLiteral("sourceTime"), timeText(s.lastModified())},
            {QStringLiteral("targetTime"), timeText(t.lastModified())},
            {QStringLiteral("newer"), s.lastModified() > t.lastModified()},
            {QStringLiteral("pending"), int(m_questions.size())}};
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
    c.showHidden = view.value(QStringLiteral("showHidden")).toBool();
    c.sortKey = view.value(QStringLiteral("sortKey")).toString();
    c.ascending = view.value(QStringLiteral("ascending"), true).toBool();
    c.rowCount = view.value(QStringLiteral("rowCount")).toInt();
    c.hasTabs = view.value(QStringLiteral("hasTabs")).toBool();
    c.picking = view.value(QStringLiteral("picking")).toBool();
    // in recent:/// the items live in many folders: the writes check each item's own folder
    if (c.folder.startsWith(QLatin1String("recent:")) && !c.items.isEmpty())
        c.folderWritable = true;
    return c;
}

QVariantList FileActions::menu(const QVariantMap &view)
{
    m_last = contextFor(view);
    return toVariantList(m_registry.build(m_last));
}

bool FileActions::trigger(const QString &id)
{
    return m_registry.trigger(id, m_last);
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
    if (id == QLatin1String(action::Cut) || id == QLatin1String(action::Copy)) {
        copy(paths, id == QLatin1String(action::Cut));
    } else if (id == QLatin1String(action::Paste)) {
        paste(c.folder);
    } else if (id == QLatin1String(action::PasteInto)) {
        paste(paths.value(0));
    } else if (id == QLatin1String(action::CopyPath)) {
        if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
            app->clipboard()->setText(paths.isEmpty() ? c.folder : paths.join(QLatin1Char('\n')));
        emit message(tr("已复制路径"), QStringLiteral("success"), false);
    } else if (id == QLatin1String(action::Trash)) {
        trash(paths);
    } else if (id == QLatin1String(action::Delete)) {
        emit viewRequested(QStringLiteral("confirmDelete"), paths, {});
    } else if (id == QLatin1String(action::New)) {
        create(c.folder, child == QLatin1String("folder"));
    } else if (id == QLatin1String(action::Terminal)) {
        openTerminal(paths.isEmpty() ? c.folder : paths.constFirst());
    } else if (id == QLatin1String(action::OpenWith)) {
        if (child == QLatin1String(action::OpenWithOther))
            openWithOther(paths);
        else
            openWith(child, paths);
    } else if (id == QLatin1String(action::Commands)) {
        bool ok = false;
        const int index = child.toInt(&ok);
        if (ok)
            runCommand(index, c);
        else
            emit viewRequested(QStringLiteral("editCommands"), paths, {});
    } else if (id == QLatin1String(action::Properties)) {
        emit viewRequested(id, paths.isEmpty() ? QStringList{here} : paths, {});
    } else {
        // open, openNewTab, rename, selectAll, invertSelection, sortBy, showHidden, and extension actions the
        // view knows; extension actions with their own run never reach here
        emit viewRequested(id, paths, child);
    }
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
    if (files.paths.isEmpty())
        return;
    transfer(files.paths, folder, files.cut);
    if (files.cut)
        app->clipboard()->clear(); // a cut is pasted once, as in Dolphin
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
    start({move ? JobKind::Move : JobKind::Copy, paths, folder, {}}, title, move ? QStringLiteral("arrow-right") : QStringLiteral("copy"));
}

void FileActions::rename(const QString &path, const QString &newName)
{
    const QString name = newName.trimmed();
    if (path.isEmpty() || name.isEmpty() || name == QFileInfo(path).fileName())
        return;
    if (inArchive(path) && m_archiveEdit.rename) {
        m_archiveEdit.rename(path, name);
        return;
    }
    if (name.contains(QLatin1Char('/')) || name == QLatin1String(".") || name == QLatin1String("..")) {
        emit message(tr("名称里不能有 “/”"), QStringLiteral("error"), false);
        return;
    }
    start({JobKind::Rename, {path}, parentOf(path) + QLatin1Char('/') + name, {}},
          tr("重命名为 %1").arg(name), QStringLiteral("pencil"));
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
    const QString name = folderNotFile ? tr("新建文件夹") : tr("新建文本文件.txt");
    start({folderNotFile ? JobKind::Mkdir : JobKind::Touch, {}, folder + QLatin1Char('/') + name, {}},
          folderNotFile ? tr("新建文件夹") : tr("新建文件"), QStringLiteral("folder-plus"));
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
                           const QString &baseText)
{
    m_lastSpec = spec;
    const quint64 id = m_nextId++;
    auto *r = new Running;
    r->job = new FileJob(spec, this);
    r->origin = origin;
    r->baseText = baseText;
    r->row.id = id;
    r->row.title = title;
    r->row.iconName = icon;
    r->clock.start();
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
    connect(r->job, &FileJob::conflictAsked, this, [this, id](const QString &s, const QString &t) {
        m_questions.append({id, s, t});
        if (m_questions.size() == 1)
            emit conflictChanged();
    });
    // a job that takes longer than a moment shows in the panel
    QTimer::singleShot(400, this, [this, id] {
        Running *r = m_running.value(id);
        if (!r || r->shown)
            return;
        r->shown = true;
        m_jobs.add(r->row);
        emit jobsChanged();
    });
    r->job->start();
    return id;
}

void FileActions::progressed(quint64 id, const JobProgress &p)
{
    Running *r = m_running.value(id);
    if (!r)
        return;
    r->row.progress = p.bytesTotal > 0 ? double(p.bytesDone) / double(p.bytesTotal)
                    : p.itemsTotal > 0 ? double(p.itemsDone) / double(p.itemsTotal) : -1;
    QString detail;
    if (p.bytesTotal > 0) {
        detail = sizeText(p.bytesDone) + QStringLiteral(" / ") + sizeText(p.bytesTotal);
        const qint64 ms = r->clock.elapsed();
        if (ms > 500 && p.bytesDone > 0) {
            const double perSec = double(p.bytesDone) * 1000.0 / double(ms);
            detail += QStringLiteral(" · ") + sizeText(qint64(perSec)) + QStringLiteral("/s");
            if (perSec > 0 && p.bytesDone < p.bytesTotal)
                detail += tr(" · 剩余 %1 秒").arg(qint64(double(p.bytesTotal - p.bytesDone) / perSec) + 1);
        }
    } else if (p.itemsTotal > 0) {
        detail = QStringLiteral("%1 / %2").arg(p.itemsDone).arg(p.itemsTotal);
    }
    if (!p.current.isEmpty())
        detail += QStringLiteral(" · ") + QFileInfo(p.current).fileName();
    r->row.detail = detail;
    if (r->shown)
        m_jobs.update(r->row);
}

void FileActions::finished(quint64 id, const JobResult &res)
{
    Running *r = m_running.take(id);
    if (!r)
        return;
    const JobSpec spec = r->job->spec();
    r->job->deleteLater();
    const bool hadQuestion = !m_questions.isEmpty() && m_questions.constFirst().job == id;
    m_questions.removeIf([id](const Question &q) { return q.job == id; });
    if (hadQuestion)
        emit conflictChanged();

    // a job (or a redo) goes on the undo stack, an undo on the redo stack; a new job ends what could be redone
    const bool undoable = !res.undo.isEmpty() && r->origin != Origin::Undo;
    if (undoable) {
        m_undo.append({r->origin == Origin::Redo ? r->baseText : r->row.title, res.undo, id});
        while (m_undo.size() > 50)
            m_undo.removeFirst();
        if (r->origin == Origin::Do)
            m_redo.clear();
        emit undoChanged();
    } else if (r->origin == Origin::Undo && !res.undo.isEmpty()) {
        m_redo.append({r->baseText, res.undo, id});
        while (m_redo.size() > 50)
            m_redo.removeFirst();
        emit undoChanged();
    }

    // what to select afterwards: the new names in the folder they went to
    QStringList select;
    for (const QString &p : res.created)
        select.append(QFileInfo(p).fileName());
    const bool renameFirst = (spec.kind == JobKind::Mkdir || spec.kind == JobKind::Touch) && !res.created.isEmpty();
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

    if (r->shown) {
        r->row.state = res.errors.isEmpty() ? QStringLiteral("done") : QStringLiteral("failed");
        r->row.progress = 1;
        r->row.canUndo = undoable;
        if (res.cancelled)
            r->row.detail = tr("已取消");
        else if (!res.errors.isEmpty())
            r->row.detail = res.errors.constFirst().message;
        m_jobs.update(r->row);
        if (res.errors.isEmpty()) {
            QTimer::singleShot(6000, this, [this, id] {
                m_jobs.remove(id);
                emit jobsChanged();
            });
        }
        emit jobsChanged();
    } else if (!text.isEmpty()) {
        emit message(text, kind, undoable);
    }
    delete r;
}

void FileActions::replay(const Undo &u, Origin origin)
{
    const bool redo = origin == Origin::Redo;
    start({JobKind::Undo, {}, {}, u.ops}, (redo ? tr("重做%1") : tr("撤销%1")).arg(u.text),
          redo ? QStringLiteral("redo-2") : QStringLiteral("undo-2"), origin, u.text);
}

void FileActions::undo()
{
    if (m_undo.isEmpty())
        return;
    const Undo u = m_undo.takeLast();
    emit undoChanged();
    replay(u, Origin::Undo);
}

void FileActions::redo()
{
    if (m_redo.isEmpty())
        return;
    const Undo u = m_redo.takeLast();
    emit undoChanged();
    replay(u, Origin::Redo);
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

void FileActions::answerConflict(const QString &choice, bool all)
{
    if (m_questions.isEmpty())
        return;
    const Question q = m_questions.takeFirst();
    ConflictAnswer a;
    a.applyToAll = all;
    a.choice = choice == QLatin1String("keepBoth") ? ConflictChoice::KeepBoth
             : choice == QLatin1String("overwrite") ? ConflictChoice::Overwrite
             : choice == QLatin1String("skip") ? ConflictChoice::Skip : ConflictChoice::Cancel;
    if (Running *r = m_running.value(q.job)) {
        if (a.choice == ConflictChoice::Cancel)
            r->job->cancel();
        else
            r->job->answer(a);
    }
    emit conflictChanged();
}

void FileActions::cancelJob(int row)
{
    if (row < 0 || row >= m_jobs.rowCount())
        return;
    const quint64 id = m_jobs.at(row).id;
    if (Running *r = m_running.value(id)) {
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
        r->job->setPaused(paused);
        r->row.state = paused ? QStringLiteral("paused") : QStringLiteral("running");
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
        if (ok)
            QTimer::singleShot(6000, this, [this, id] {
                m_jobs.remove(id);
                emit jobsChanged();
            });
    }
    emit jobsChanged();
    if (!folders.isEmpty())
        emit changed(folders, select, false);
}

void FileActions::undoJob(int row)
{
    if (row < 0 || row >= m_jobs.rowCount())
        return;
    const JobsModel::Row j = m_jobs.at(row);
    m_jobs.remove(j.id);
    emit jobsChanged();
    for (qsizetype i = m_undo.size() - 1; i >= 0; --i) {
        if (m_undo.at(i).job == j.id) {
            const Undo u = m_undo.takeAt(i);
            emit undoChanged();
            replay(u, Origin::Undo);
            return;
        }
    }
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
