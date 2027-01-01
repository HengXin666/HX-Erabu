#include "PathBarModel.h"

#include "DesktopFiles.h"
#include "MimeApps.h"
#include "PathText.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

namespace erabu {

namespace {

QString lastPart(const QString &path)
{
    if (path == QLatin1String("/"))
        return path;
    return path.section(QLatin1Char('/'), -1);
}

// every folder in `dir`, hidden ones marked (path_bar.rs:504 keeps them; the menu and the suggestions apply the list's
// rule when they use them); sorted by name (core sort::name_cmp, natural and case-insensitive)
QList<NamedFolder> foldersIn(const QString &dir)
{
    QList<NamedFolder> out;
    const QFileInfoList list = QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                                                       QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    for (const QFileInfo &fi : list)
        out.append({fi.fileName(), fi.fileName().startsWith(QLatin1Char('.'))});
    return out;
}

QString joined(const QString &dir, const QString &name)
{
    return dir == QLatin1String("/") ? QLatin1Char('/') + name : dir + QLatin1Char('/') + name;
}

} // namespace

PathBarModel::PathBarModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int PathBarModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_crumbs.size());
}

QVariant PathBarModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_crumbs.size())
        return {};
    const Crumb &c = m_crumbs.at(index.row());
    switch (role) {
    case LabelRole: return c.label;
    case PathRole: return c.path;
    case LastRole: return index.row() == m_crumbs.size() - 1;
    default: return {};
    }
}

QHash<int, QByteArray> PathBarModel::roleNames() const
{
    return {{LabelRole, "label"}, {PathRole, "path"}, {LastRole, "last"}};
}

void PathBarModel::setFolder(const QString &folder)
{
    if (folder == m_folder)
        return;
    beginResetModel();
    m_folder = folder;
    m_crumbs = breadcrumbs(folder);
    endResetModel();
    // navigated away: the typing ends (navigation.rs:328-330)
    leave();
    emit folderChanged();
}

void PathBarModel::setShowHidden(bool on)
{
    if (on == m_showHidden)
        return;
    m_showHidden = on;
    emit showHiddenChanged();
    if (m_editing)
        refreshSuggestions();
}

QString PathBarModel::lone() const
{
    // Erabu's recent files are no folder: one crumb that is no link, as Arke's Home (path_bar.rs:1933 `lone_crumb`)
    if (m_folder.startsWith(QLatin1String("recent:")))
        return tr("最近");
    return {};
}

QStringList PathBarModel::labels() const
{
    QStringList out;
    for (const Crumb &c : m_crumbs)
        out.append(c.label);
    return out;
}

void PathBarModel::setRecent(const QStringList &recent)
{
    if (recent == m_recent)
        return;
    m_recent = recent;
    emit recentChanged();
}

QVariantList PathBarModel::recentRows() const
{
    QVariantList rows;
    for (const QString &p : recentToShow(m_recent)) {
        const QString shortText = elidePath(p, recentColumns);
        rows.append(QVariantMap{{QStringLiteral("path"), p},
                                {QStringLiteral("text"), shortText.isEmpty() ? p : shortText},
                                {QStringLiteral("tip"), p}});
    }
    return rows;
}

void PathBarModel::edit()
{
    const bool was = m_editing;
    m_editing = true;
    m_text = m_folder.startsWith(QLatin1Char('/')) ? m_folder : QString();
    m_entry = m_text;
    offerNone();
    emit textChanged();
    if (!was)
        emit editingChanged();
}

void PathBarModel::leave()
{
    offerNone();
    if (!m_editing)
        return;
    m_editing = false;
    emit editingChanged();
}

void PathBarModel::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    emit textChanged();
    if (m_editing)
        refreshSuggestions();
}

QVariantList PathBarModel::suggestions() const
{
    QVariantList rows;
    for (const auto &[name, path] : m_items)
        rows.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("path"), path}});
    return rows;
}

void PathBarModel::offerNone()
{
    const bool had = !m_items.isEmpty() || m_highlighted >= 0 || !m_exact.isEmpty();
    m_items.clear();
    m_exact.clear();
    m_highlighted = -1;
    if (had)
        emit suggestionsChanged();
}

void PathBarModel::refreshSuggestions()
{
    const QString base = m_folder.startsWith(QLatin1Char('/')) ? m_folder : QDir::homePath();
    const auto input = splitInput(base, expandTyped(m_text));
    if (!input) {
        offerNone();
        return;
    }
    const auto &[dir, prefix] = *input;
    if (!m_listed || m_listed->dir != dir) {
        offerNone();
        m_suggestRequest = ++m_nextRequest;
        list(dir, m_suggestRequest);
        return;
    }
    QList<NamedFolder> names;
    m_exact.clear();
    for (const NamedFolder &f : m_listed->folders) {
        names.append({f.name, f.hidden && !m_showHidden});
        if (f.name.compare(prefix, Qt::CaseInsensitive) == 0)
            m_exact = joined(dir, f.name);
    }
    m_items.clear();
    for (const QString &n : matchFolders(names, prefix))
        m_items.append({n, joined(dir, n)});
    m_highlighted = -1;
    emit suggestionsChanged();
}

void PathBarModel::list(const QString &dir, int request)
{
    auto *watch = new QFutureWatcher<QList<NamedFolder>>(this);
    connect(watch, &QFutureWatcher<QList<NamedFolder>>::finished, this, [this, watch, dir, request] {
        const QList<NamedFolder> folders = watch->result();
        watch->deleteLater();
        if (request == m_suggestRequest && m_editing) {
            m_listed = Listed{dir, folders};
            refreshSuggestions();
        }
    });
    watch->setFuture(QtConcurrent::run(foldersIn, dir));
}

void PathBarModel::move(bool forward)
{
    const int n = int(m_items.size());
    if (n == 0)
        return;
    // keynav::step_around: from none, Down takes the first and Up the last
    if (m_highlighted < 0)
        m_highlighted = forward ? 0 : n - 1;
    else
        m_highlighted = (m_highlighted + (forward ? 1 : n - 1)) % n;
    emit suggestionsChanged();
}

bool PathBarModel::tab()
{
    if ((m_items.isEmpty() && m_exact.isEmpty()) || m_text == m_entry)
        return false;
    QString path = m_highlighted >= 0 ? m_items.at(m_highlighted).second
                   : !m_exact.isEmpty() ? m_exact
                                        : m_items.constFirst().second;
    if (!path.endsWith(QLatin1Char('/')))
        path += QLatin1Char('/');
    if (m_text == path)
        return false; // already completed: Tab moves on
    m_text = path;
    emit textChanged();
    refreshSuggestions();
    return true;
}

void PathBarModel::accept()
{
    if (m_highlighted >= 0 && m_highlighted < m_items.size()) {
        const QString target = m_items.at(m_highlighted).second;
        leave();
        emit navigateRequested(target);
        return;
    }
    const QString typed = m_text;
    leave();
    if (typed.trimmed().isEmpty())
        return;
    // not a path (konsole, code ., htop): run it in this folder, in a terminal as Arke does on Linux
    // (path_edit.rs:195, platform/linux/shell.rs:1120 `run_in`)
    const QString here = m_folder;
    const QString command = commandInPathBar(typed, [here](const QString &name) {
        return here.startsWith(QLatin1Char('/')) && QFileInfo(joined(here, name)).isDir();
    });
    if (!command.isEmpty() && here.startsWith(QLatin1Char('/'))) {
        runCommand(command);
        return;
    }
    const QString base = here.startsWith(QLatin1Char('/')) ? here : QDir::homePath();
    const QString target = resolveInput(base, expandTyped(typed));
    // a trailing "/" stays: typed after an archive's name it goes in, whatever opens the file (Arke enter.rs:44
    // typed_as_folder; Picker::navigateTyped)
    if (!target.isEmpty())
        emit navigateRequested(typed.trimmed().endsWith(QLatin1Char('/')) && target != QLatin1String("/") ? target + u'/' : target);
}

void PathBarModel::runCommand(const QString &command)
{
    QStringList line = QProcess::splitCommand(command);
    if (line.isEmpty())
        return;
    const QString program = line.constFirst();
    const QString asked = program.contains(QLatin1Char('/')) && !program.startsWith(QLatin1Char('/'))
                              ? joined(m_folder, program)
                              : program;
    const QString found = asked.startsWith(QLatin1Char('/')) ? (QFileInfo(asked).isExecutable() ? asked : QString())
                                                             : QStandardPaths::findExecutable(asked);
    if (found.isEmpty()) {
        emit notice(tr("无法运行“%1”：%2").arg(program, tr("找不到这个程序")), QStringLiteral("error"));
        return;
    }
    line[0] = found;
    const QStringList term = terminalCommand(kdeglobalsFile());
    QStringList argv = term.isEmpty() ? line : term + QStringList{QStringLiteral("-e")} + line;
    const QString exe = argv.takeFirst();
    if (!QProcess::startDetached(exe, argv, m_folder))
        emit notice(tr("无法运行“%1”：%2").arg(program, tr("启动失败")), QStringLiteral("error"));
}

QVariantMap PathBarModel::fit(const QVariantList &widths, double avail, double more, double spare) const
{
    QList<double> w;
    for (const QVariant &v : widths)
        w.append(v.toDouble());
    const CrumbFit f = fitCrumbs(w, avail, more, spare);
    return {{QStringLiteral("from"), f.hide ? f.hide->first : -1},
            {QStringLiteral("to"), f.hide ? f.hide->second : -1},
            {QStringLiteral("tight"), f.tight}};
}

QVariantList PathBarModel::levels(int from, int to) const
{
    QVariantList rows;
    for (int i = std::max(0, from); i < std::min<int>(to, m_crumbs.size()); ++i)
        rows.append(QVariantMap{{QStringLiteral("path"), m_crumbs.at(i).path},
                                {QStringLiteral("text"), m_crumbs.at(i).label},
                                {QStringLiteral("icon"), i == 0 ? QStringLiteral("hard-drive") : QStringLiteral("folder")}});
    return rows;
}

int PathBarModel::listFolders(const QString &dir, const QString &current)
{
    const int request = ++m_nextRequest;
    auto *watch = new QFutureWatcher<QList<NamedFolder>>(this);
    connect(watch, &QFutureWatcher<QList<NamedFolder>>::finished, this, [this, watch, dir, current, request] {
        const QList<NamedFolder> folders = watch->result();
        watch->deleteLater();
        QVariantList rows;
        int currentRow = -1;
        for (const NamedFolder &f : folders) {
            // the list's own rule for hidden items (path_bar.rs:752-756)
            if (f.hidden && !m_showHidden)
                continue;
            const QString path = joined(dir, f.name);
            if (path == current)
                currentRow = int(rows.size());
            rows.append(QVariantMap{{QStringLiteral("path"), path},
                                    {QStringLiteral("text"), f.name},
                                    {QStringLiteral("icon"), QStringLiteral("folder")},
                                    {QStringLiteral("current"), path == current}});
        }
        emit foldersListed(request, dir, rows, currentRow);
    });
    watch->setFuture(QtConcurrent::run(foldersIn, dir));
    return request;
}

QVariantList PathBarModel::roots(const QVariantList &thisPc, const QVariantList &network) const
{
    QVariantList rows;
    const QString root = m_crumbs.isEmpty() ? QString() : m_crumbs.constFirst().path;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!docs.isEmpty() && docs != QDir::homePath() && QFileInfo(docs).isDir())
        rows.append(QVariantMap{{QStringLiteral("path"), docs}, {QStringLiteral("text"), lastPart(docs)},
                                {QStringLiteral("icon"), QStringLiteral("file-text")}});
    bool group = true;
    for (const QVariant &v : thisPc) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("kind")).toString() != QLatin1String("drive"))
            continue;
        const QString free = d.value(QStringLiteral("freeText")).toString();
        rows.append(QVariantMap{{QStringLiteral("path"), d.value(QStringLiteral("path"))},
                                {QStringLiteral("text"), d.value(QStringLiteral("label"))},
                                {QStringLiteral("icon"), QStringLiteral("hard-drive")},
                                {QStringLiteral("detail"), free.isEmpty() ? QString() : tr("%1 可用").arg(free)},
                                {QStringLiteral("group"), std::exchange(group, false)},
                                {QStringLiteral("current"), d.value(QStringLiteral("path")).toString() == root}});
    }
    group = true;
    for (const QVariant &v : network) {
        const QVariantMap d = v.toMap();
        rows.append(QVariantMap{{QStringLiteral("path"), d.value(QStringLiteral("path"))},
                                {QStringLiteral("text"), d.value(QStringLiteral("label"))},
                                {QStringLiteral("icon"), QStringLiteral("server")},
                                {QStringLiteral("group"), std::exchange(group, false)}});
    }
    return rows;
}

void PathBarModel::copyAddress()
{
    if (!m_folder.startsWith(QLatin1Char('/')))
        return;
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        app->clipboard()->setText(m_folder);
    emit notice(tr("已复制地址"), QStringLiteral("info"));
}

void PathBarModel::copyAsPath()
{
    if (!m_folder.startsWith(QLatin1Char('/')))
        return;
    // the "Copy as path" style Arke starts with: in quotes (settings.rs CopyPathStyle::Quoted)
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        app->clipboard()->setText(QLatin1Char('"') + m_folder + QLatin1Char('"'));
    emit notice(tr("已复制 %1 个路径").arg(1), QStringLiteral("info"));
}

void PathBarModel::open(const QString &path)
{
    leave();
    if (!path.isEmpty())
        emit navigateRequested(path);
}

} // namespace erabu
