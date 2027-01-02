// Picker's request flow: begin / browse, navigation and history, completion, accept and release
#include "Picker.h"

#include "DesktopFiles.h"
#include "IconTheme.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QJsonObject>
#include <QProcess>
#include <QQuickWindow>
#include <QUrl>

#include <malloc.h>

namespace erabu {

namespace {

void trimHeap()
{
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

} // namespace

QAbstractItemModel *Picker::tree() const
{
    return m_tree;
}

void Picker::begin(quint64 id, const PickRequest &request)
{
    m_id = id;
    start(Role::Pick, request);
}

void Picker::browse(const QString &path)
{
    PickRequest r;
    r.multiple = true;
    r.modal = false;
    const QFileInfo fi(path);
    // a path through an archive (/d/a.zip/CG, Arke open_request.rs into_archive): the archive file on the way
    QString through;
    if (!path.isEmpty() && !fi.exists()) {
        for (QString up = QDir::cleanPath(fi.absoluteFilePath()); up.size() > 1; up = QFileInfo(up).absolutePath()) {
            if (QFileInfo(up).isFile()) {
                through = up;
                break;
            }
        }
    }
    if (fi.isDir()) {
        r.currentFolder = fi.absoluteFilePath();
    } else if (fi.exists()) {
        r.currentFolder = fi.absolutePath();
        r.currentFile = fi.absoluteFilePath();
    } else if (!through.isEmpty()) {
        r.currentFolder = QFileInfo(through).absolutePath();
    } else {
        r.currentFolder = QDir::homePath();
    }
    m_restoreSession = path.isEmpty();
    start(Role::Browse, r);
    // an archive given to the window (Dolphin's double click once HX-Erabu is the default for archives, 用 HX-Erabu
    // 打开为文件夹) opens as a folder, a disguised one too; so does a path through one
    if (fi.isFile() && archive::detect(fi.absoluteFilePath()).isArchive()) {
        archive()->force(fi.absoluteFilePath());
        navigate(fi.absoluteFilePath());
    } else if (!through.isEmpty() && archive::detect(through).isArchive()) {
        archive()->force(through);
        navigate(QDir::cleanPath(fi.absoluteFilePath()));
    }
}

void Picker::start(Role role, const PickRequest &request)
{
    m_openClock.start();
    m_role = role;
    m_req = request;
    m_choices = request.choices;
    m_name = request.currentName;
    m_filter = -2;
    setCurrentFilter(request.currentFilter);
    for (Pane *p : m_panes) {
        p->files()->setDirectoriesOnly(request.directory);
        p->files()->setShowHidden(kdeShowHidden());
        p->files()->setShowNoise(false);
    }

    m_tree = new QFileSystemModel(this);
    m_tree->setOptions(QFileSystemModel::DontUseCustomDirectoryIcons | QFileSystemModel::DontWatchForChanges);
    m_tree->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | (showHidden() ? QDir::Hidden : QDir::Filters{}));
    m_tree->setRootPath(QStringLiteral("/"));
    emit treeChanged();

    QString start = request.currentFolder;
    if (start.isEmpty() || !QFileInfo(start).isDir())
        start = m_store.lastFolder(request.appId);
    if (start.isEmpty() || !QFileInfo(start).isDir())
        start = QDir::homePath();
    // a portal request is one tab on one side; the window opened with no folder of its own comes back with the tabs it
    // had (Arke restore.rs), else one tab where it opens
    const bool restored = role == Role::Browse && request.currentFile.isEmpty() && m_restoreSession
        && m_layout.restore(m_store.session(), [](const QString &f) { return QFileInfo(f).isDir(); });
    if (!restored)
        m_layout.reset(clean(start));
    emit requestChanged();
    emit currentNameChanged();
    emit choicesChanged();
    emit activeChanged();
    if (!request.currentFile.isEmpty() && request.mode == PickMode::Open)
        emit reveal(QFileInfo(request.currentFile).fileName());

    if (m_window) {
        const QString parent = request.parentWindow;
        if (parent.startsWith(QLatin1String("x11:"))) {
            bool ok = false;
            const WId wid = parent.mid(4).toULongLong(&ok, 16);
            if (ok && QGuiApplication::platformName() == QLatin1String("xcb"))
                m_window->setTransientParent(QWindow::fromWinId(wid));
        }
        m_window->setModality(request.modal ? Qt::ApplicationModal : Qt::NonModal);
        m_window->show();
        m_window->raise();
        m_window->requestActivate();
    }
}

void Picker::cancel(quint64 id)
{
    if (id == m_id)
        release();
}

void Picker::reject()
{
    if (browsing())
        release();
    else
        end(Response::Cancelled, {});
}

void Picker::end(Response response, const PickResult &result)
{
    const quint64 id = m_id;
    if (!id)
        return;
    release();
    emit finished(id, response, result);
}

void Picker::release()
{
    // the window's tabs as they were when it closed, for the next one opened without a folder (Arke session_save.rs)
    if (m_role == Role::Browse)
        saveSession();
    m_id = 0;
    m_role = Role::Pick;
    if (m_window) {
        if (QWindow *tp = m_window->transientParent()) {
            m_window->setTransientParent(nullptr);
            if (tp->parent() == nullptr && tp != m_window.data())
                tp->deleteLater();
        }
        m_window->hide();
    }
    for (Pane *p : m_panes)
        p->clear();
    delete m_tree;
    m_tree = nullptr;
    emit treeChanged();
    emit activeChanged();
    m_store.save();
    if (m_window)
        m_window->releaseResources();
    if (auto *engine = qmlEngine(this))
        engine->trimComponentCache();
    trimHeap();
}

void Picker::go(const QString &path, bool record)
{
    // the tab in use records the step (its own Back / Forward); its side lists it through sideFolderChanged (show)
    if (record)
        m_layout.record(clean(path));
    else
        show(m_layout.activeSide(), clean(path));
}

void Picker::show(int side, const QString &folder)
{
    Pane *p = m_panes[qBound(0, side, 1)];
    if (folder.isEmpty()) {
        p->clear();
        return;
    }
    if (p->folder() == folder && !p->archive()->active())
        return; // the same folder again (another tab on it, a step recorded twice): it stays as it is listed
    p->setViewSettings(folder.startsWith(QLatin1String("recent:"))
                           ? FolderView{QStringLiteral("modified"), false, QStringLiteral("list")}
                           : m_store.folderView(folder));
    p->files()->sortBy(p->viewSettings().sort, p->viewSettings().ascending);
    p->files()->setGrouped(p->viewSettings().grouped);
    applyColumns(p);
    if (m_role == Role::Browse && p->archive()->handles(folder)) {
        p->archive()->show(folder);
    } else {
        p->archive()->leave();
        p->files()->setFolder(folder);
    }
    if (p == pane()) {
        emit viewChanged();
        emit folderChanged();
    }
    // every folder landed on goes first in the recent locations (Arke workspace/events.rs:126); written with the
    // views when the window is released
    if (folder.startsWith(QLatin1Char('/')) && m_store.rememberLocation(folder))
        emit recentLocationsChanged();
}

QVariantList Picker::history(bool back) const
{
    // the history of the tab shown on the side in use (each tab its own, PanesController)
    constexpr int menuMax = 15; // explorer.rs:1503 HISTORY_MENU_MAX
    QVariantList rows;
    const TabsModel *tabs = m_layout.side(m_layout.activeSide());
    if (tabs->current() < 0)
        return rows;
    const TabsModel::Tab &t = tabs->at(tabs->current());
    const qsizetype step = back ? -1 : 1;
    for (qsizetype i = t.pos + step; i >= 0 && i < t.history.size() && rows.size() < menuMax; i += step) {
        const QString p = t.history.at(i);
        const QString name = p.startsWith(QLatin1String("recent:")) ? tr("最近")
                             : p == QLatin1String("/")             ? p
                                                                   : p.section(QLatin1Char('/'), -1);
        rows.append(QVariantMap{{QStringLiteral("path"), p}, {QStringLiteral("name"), name}});
    }
    return rows;
}

void Picker::goHistory(bool back, int steps)
{
    if (steps > 0)
        m_layout.step(back ? -steps : steps); // the tab moves in its history; its side lists the folder (show)
}

void Picker::clearRecentLocations()
{
    m_store.clearRecentLocations();
    m_store.save();
    emit recentLocationsChanged();
}

QString Picker::clean(const QString &path)
{
    return path.startsWith(QLatin1String("recent:")) ? QStringLiteral("recent:///") : QDir::cleanPath(path);
}

void Picker::newWindow(const QString &at)
{
    const QString here = at.isEmpty() ? folder() : at;
    const bool onDisk = !here.startsWith(QLatin1String("recent:")) && (!at.isEmpty() || !archive()->active()) && QFileInfo(here).isDir();
    // a window of its own, not handed over to this one (BrowseService)
    QProcess proc;
    proc.setProgram(QCoreApplication::applicationFilePath());
    proc.setArguments(onDisk ? QStringList{here} : QStringList{});
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ERABU_NEW_WINDOW"), QStringLiteral("1"));
    proc.setProcessEnvironment(env);
    proc.startDetached();
}

void Picker::openInTab(const QString &path)
{
    if (m_role != Role::Browse) {
        // the window was closed (release) while this process still answered for the one window: open it again,
        // with the folder handed over or the tabs it had (#73)
        if (m_id == 0)
            browse(path);
        return;
    }
    const QFileInfo fi(path);
    if (path.isEmpty())
        m_layout.newTab();
    else if (fi.isDir())
        m_layout.openFolderTab(clean(fi.absoluteFilePath()), true);
    else if (fi.exists()) {
        m_layout.openFolderTab(clean(fi.absolutePath()), true);
        emit reveal(fi.fileName());
    } else
        return;
    if (m_window) {
        m_window->show();
        m_window->raise();
        m_window->requestActivate();
    }
}

void Picker::saveSession()
{
    QJsonObject o = m_layout.save();
    const QVariantMap place = windowPlace();
    if (!place.isEmpty())
        o.insert(QStringLiteral("window"), QJsonObject::fromVariantMap(place));
    m_store.setSession(o);
}

QVariantMap Picker::windowPlace() const
{
    return m_place.isEmpty() ? m_store.session().value(QStringLiteral("window")).toObject().toVariantMap() : m_place;
}

void Picker::setWindowPlace(const QVariantMap &place)
{
    if (place == m_place)
        return;
    m_place = place;
    emit windowPlaceChanged();
}

void Picker::navigate(const QString &path)
{
    if (path.isEmpty() || path == folder())
        return;
    if (path.startsWith(QLatin1String("recent:"))) {
        go(path, true);
        return;
    }
    QString p = path;
    if (p.startsWith(QLatin1String("~")))
        p = QDir::homePath() + p.mid(1);
    if (p.startsWith(QLatin1String("file://")))
        p = QUrl(p).toLocalFile();
    if (browsing() && archive()->handles(QDir::cleanPath(p))) {
        go(QDir::cleanPath(p), true); // into an archive, or a folder inside one
        return;
    }
    const QFileInfo fi(p);
    if (fi.isDir()) {
        go(fi.absoluteFilePath(), true);
        return;
    }
    if (fi.exists()) {
        // a typed file: open its folder with the file selected
        go(fi.absolutePath(), true);
        emit reveal(fi.fileName());
    }
}

void Picker::navigateTyped(const QString &typed)
{
    QString p = typed.trimmed();
    if (p.startsWith(QLatin1String("~")))
        p = QDir::homePath() + p.mid(1);
    if (p.startsWith(QLatin1String("file://")))
        p = QUrl(p).toLocalFile();
    const bool separator = p.endsWith(u'/') && p.size() > 1;
    const QString clean = QDir::cleanPath(p);
    // an archive file itself, not the one open now (its own crumb in the path bar goes back to its top)
    if (browsing() && QFileInfo(clean).isFile() && archive()->handles(clean) && clean != archive()->archive()) {
        if (separator) {
            archive()->openAsFolder(clean); // enter.rs:44 typed_as_folder: in, whatever opens the file (navigates)
        } else {
            openFiles({clean});           // enter.rs:165 arrived_at_archive: as the file opens
        }
        return;
    }
    navigate(p);
}

void Picker::back()
{
    if (canBack())
        m_layout.back(); // the tab steps back; its side lists the folder (show)
}

void Picker::forward()
{
    if (canForward())
        m_layout.forward();
}

void Picker::up()
{
    if (folder().startsWith(QLatin1String("recent:")) || folder() == QLatin1String("/"))
        return;
    const QString child = QFileInfo(folder()).fileName();
    go(QFileInfo(folder()).absolutePath(), true);
    emit reveal(child);
}

QStringList Picker::complete(const QString &typed) const
{
    QString t = typed;
    if (t.startsWith(QLatin1String("~")))
        t = QDir::homePath() + t.mid(1);
    if (!t.startsWith(QLatin1Char('/')))
        return {};
    const qsizetype slash = t.lastIndexOf(QLatin1Char('/'));
    const QString dir = slash <= 0 ? QStringLiteral("/") : t.left(slash);
    const QString prefix = t.mid(slash + 1);
    QDir::Filters f = QDir::Dirs | QDir::NoDotAndDotDot;
    if (prefix.startsWith(QLatin1Char('.')) || showHidden())
        f |= QDir::Hidden;
    QStringList out;
    const QStringList names = QDir(dir).entryList(f, QDir::Name | QDir::IgnoreCase);
    for (const QString &n : names) {
        if (n.startsWith(prefix, Qt::CaseInsensitive))
            out.append((dir == QLatin1String("/") ? QString() : dir) + QLatin1Char('/') + n);
        if (out.size() >= 12)
            break;
    }
    return out;
}

QModelIndex Picker::treeIndex(const QString &path) const
{
    return m_tree && !path.startsWith(QLatin1String("recent:")) ? m_tree->index(path) : QModelIndex();
}

QString Picker::treePath(const QModelIndex &index) const
{
    return m_tree ? m_tree->filePath(index) : QString();
}

QString Picker::folderIcon(const QString &name, bool expanded) const
{
    const QString svg = m_theme->folderIcon(name, expanded);
    return svg.isEmpty() ? QString() : QUrl::fromLocalFile(svg).toString();
}

bool Picker::exists(const QString &path) const
{
    return QFileInfo::exists(path);
}

QString Picker::savePath(const QString &name) const
{
    QString n = name.trimmed();
    if (n.isEmpty())
        return {};
    if (m_filter >= 0)
        n = withFilterExtension(n, m_req.filters.at(m_filter));
    if (n.startsWith(QLatin1String("~/")))
        n = QDir::homePath() + n.mid(1);
    return QDir::cleanPath(QFileInfo(n).isAbsolute() ? n : folder() + QLatin1Char('/') + n);
}

QString Picker::accept(const QStringList &selected)
{
    if (!active())
        return QStringLiteral("inactive");
    if (browsing())
        return openFiles(selected);
    PickResult r;
    r.filter = m_filter;
    for (const Choice &c : std::as_const(m_choices))
        r.choices.append({c.id, c.selected});
    const bool inRecent = folder().startsWith(QLatin1String("recent:"));
    if (m_req.mode == PickMode::Save) {
        const QString target = savePath(m_name);
        if (target.isEmpty())
            return QStringLiteral("empty");
        if (QFileInfo(target).isDir()) {
            navigate(target);
            setCurrentName(QString());
            return QStringLiteral("navigated");
        }
        r.uris.append(QUrl::fromLocalFile(target).toString());
    } else if (m_req.mode == PickMode::SaveFiles) {
        const QString dir = selected.size() == 1 && QFileInfo(selected.constFirst()).isDir() ? selected.constFirst() : folder();
        if (inRecent && dir == folder())
            return QStringLiteral("empty");
        for (const QString &f : std::as_const(m_req.files))
            r.uris.append(QUrl::fromLocalFile(dir + QLatin1Char('/') + QFileInfo(f).fileName()).toString());
    } else if (m_req.directory) {
        const QString dir = selected.size() == 1 ? selected.constFirst() : (inRecent ? QString() : folder());
        if (dir.isEmpty())
            return QStringLiteral("empty");
        r.uris.append(QUrl::fromLocalFile(dir).toString());
    } else {
        if (selected.size() == 1 && QFileInfo(selected.constFirst()).isDir()) {
            navigate(selected.constFirst());
            return QStringLiteral("navigated");
        }
        for (const QString &p : selected) {
            if (!QFileInfo(p).isDir())
                r.uris.append(QUrl::fromLocalFile(p).toString());
            if (!m_req.multiple)
                break;
        }
        if (r.uris.isEmpty())
            return QStringLiteral("empty");
    }
    if (!inRecent)
        m_store.setLastFolder(m_req.appId, folder());
    else if (!r.uris.isEmpty())
        m_store.setLastFolder(m_req.appId, QFileInfo(QUrl(r.uris.constFirst()).toLocalFile()).absolutePath());
    end(Response::Success, r);
    return QStringLiteral("accepted");
}

QString Picker::openFiles(const QStringList &selected)
{
    if (selected.size() == 1) {
        // a folder, a folder inside an archive, or an archive no other program is the default for: walk in
        const QString &one = selected.constFirst();
        if (QFileInfo(one).isDir() || archive()->isFolder(one)
            || (QFileInfo(one).isFile() && archive()->handles(one) && opensHere(one))) {
            navigate(one);
            return QStringLiteral("navigated");
        }
    }
    QStringList done;
    QStringList inside; // files inside the open archive: extracted to the cache, then opened
    for (const QString &p : selected) {
        if (archive()->active() && p.startsWith(archive()->archive() + u'/') && !QFileInfo::exists(p))
            inside.append(p);
        else if (!QFileInfo(p).isDir() && m_open && m_open(QUrl::fromLocalFile(p)))
            done.append(p);
    }
    if (!inside.isEmpty()) {
        archive()->open(inside);
        done += inside;
    }
    if (done.isEmpty())
        return QStringLiteral("empty");
    emit opened(done);
    return QStringLiteral("opened");
}

} // namespace erabu
