// Picker's request flow: begin / browse, navigation and history, completion, accept and release
#include "Picker.h"

#include "DesktopFiles.h"
#include "IconTheme.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QGuiApplication>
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
    start(Role::Browse, r);
    // an archive given to the window (Dolphin's double click once HX-Erabu is the default for archives, 用 HX-Erabu
    // 打开为文件夹) opens as a folder, a disguised one too; so does a path through one
    if (fi.isFile() && archive::detect(fi.absoluteFilePath()).isArchive()) {
        m_archive.force(fi.absoluteFilePath());
        navigate(fi.absoluteFilePath());
    } else if (!through.isEmpty() && archive::detect(through).isArchive()) {
        m_archive.force(through);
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
    m_files.setDirectoriesOnly(request.directory);
    m_files.setShowHidden(kdeShowHidden());
    m_files.setShowNoise(false);

    m_tree = new QFileSystemModel(this);
    m_tree->setOptions(QFileSystemModel::DontUseCustomDirectoryIcons | QFileSystemModel::DontWatchForChanges);
    m_tree->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | (m_files.showHidden() ? QDir::Hidden : QDir::Filters{}));
    m_tree->setRootPath(QStringLiteral("/"));
    emit treeChanged();

    QString start = request.currentFolder;
    if (start.isEmpty() || !QFileInfo(start).isDir())
        start = m_store.lastFolder(request.appId);
    if (start.isEmpty() || !QFileInfo(start).isDir())
        start = QDir::homePath();
    m_history.clear();
    m_pos = -1;
    go(start, true);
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
    m_archive.leave();
    m_files.setFolder({});
    m_files.setFilterText({});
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
    const QString clean = path.startsWith(QLatin1String("recent:")) ? QStringLiteral("recent:///") : QDir::cleanPath(path);
    if (record) {
        m_history = m_history.mid(0, m_pos + 1);
        if (m_history.isEmpty() || m_history.constLast() != clean)
            m_history.append(clean);
        m_pos = m_history.size() - 1;
    }
    m_view = clean.startsWith(QLatin1String("recent:")) ? FolderView{QStringLiteral("modified"), false, QStringLiteral("list")}
                                                        : m_store.folderView(clean);
    m_files.sortBy(m_view.sort, m_view.ascending);
    m_files.setGrouped(m_view.grouped);
    applyColumns();
    if (m_role == Role::Browse && m_archive.handles(clean)) {
        m_archive.show(clean);
    } else {
        m_archive.leave();
        m_files.setFolder(clean);
    }
    emit viewChanged();
    emit folderChanged();
    // every folder landed on goes first in the recent locations (Arke workspace/events.rs:126); written with the
    // views when the window is released
    if (clean.startsWith(QLatin1Char('/')) && m_store.rememberLocation(clean))
        emit recentLocationsChanged();
}

QVariantList Picker::history(bool back) const
{
    constexpr int menuMax = 15; // explorer.rs:1503 HISTORY_MENU_MAX
    QVariantList rows;
    const qsizetype step = back ? -1 : 1;
    for (qsizetype i = m_pos + step; i >= 0 && i < m_history.size() && rows.size() < menuMax; i += step) {
        const QString p = m_history.at(i);
        const QString name = p.startsWith(QLatin1String("recent:")) ? tr("最近")
                             : p == QLatin1String("/")             ? p
                                                                   : p.section(QLatin1Char('/'), -1);
        rows.append(QVariantMap{{QStringLiteral("path"), p}, {QStringLiteral("name"), name}});
    }
    return rows;
}

void Picker::goHistory(bool back, int steps)
{
    const qsizetype to = m_pos + (back ? -steps : steps);
    if (steps <= 0 || to < 0 || to >= m_history.size())
        return;
    m_pos = to;
    go(m_history.at(m_pos), false);
}

void Picker::clearRecentLocations()
{
    m_store.clearRecentLocations();
    m_store.save();
    emit recentLocationsChanged();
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
    if (browsing() && m_archive.handles(QDir::cleanPath(p))) {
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
    if (browsing() && QFileInfo(clean).isFile() && m_archive.handles(clean) && clean != m_archive.archive()) {
        if (separator) {
            m_archive.openAsFolder(clean); // enter.rs:44 typed_as_folder: in, whatever opens the file (navigates)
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
        go(m_history.at(--m_pos), false);
}

void Picker::forward()
{
    if (canForward())
        go(m_history.at(++m_pos), false);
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
    if (prefix.startsWith(QLatin1Char('.')) || m_files.showHidden())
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
        if (QFileInfo(one).isDir() || m_archive.isFolder(one)
            || (QFileInfo(one).isFile() && m_archive.handles(one) && opensHere(one))) {
            navigate(one);
            return QStringLiteral("navigated");
        }
    }
    QStringList done;
    QStringList inside; // files inside the open archive: extracted to the cache, then opened
    for (const QString &p : selected) {
        if (m_archive.active() && p.startsWith(m_archive.archive() + u'/') && !QFileInfo::exists(p))
            inside.append(p);
        else if (!QFileInfo(p).isDir() && m_open && m_open(QUrl::fromLocalFile(p)))
            done.append(p);
    }
    if (!inside.isEmpty()) {
        m_archive.open(inside);
        done += inside;
    }
    if (done.isEmpty())
        return QStringLiteral("empty");
    emit opened(done);
    return QStringLiteral("opened");
}

} // namespace erabu
