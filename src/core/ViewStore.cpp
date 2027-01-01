#include "ViewStore.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QStandardPaths>

#include <algorithm>
#include <vector>

namespace erabu {

ViewStore::ViewStore(QString file)
    : m_file(std::move(file), schema, {QStringLiteral("dirs"), QStringLiteral("apps"), QStringLiteral("ui")}, QStringLiteral("version"))
{
    // version 0 has the same keys; a newer file is shown but never written; a broken one is moved aside
    const auto loaded = m_file.load();
    m_readOnly = loaded.status == hxui::update::StateFile::Status::Newer;
    if (m_readOnly)
        qWarning("hx-erabu: %s is from a newer HX-Erabu (version %d); folder views are not saved",
                 qPrintable(m_file.path()), loaded.version);
    const QJsonObject &root = loaded.data;
    m_dirs = root.value(QStringLiteral("dirs")).toObject();
    m_apps = root.value(QStringLiteral("apps")).toObject();
    m_ui = root.value(QStringLiteral("ui")).toObject();
    for (auto it = m_dirs.constBegin(); it != m_dirs.constEnd(); ++it)
        m_tick = std::max(m_tick, static_cast<qint64>(it.value().toObject().value(QStringLiteral("t")).toDouble()));
}

QString ViewStore::defaultFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/hx-erabu/views.json");
}

QString ViewStore::downloadsFolder()
{
    // only one that is there and is not the home folder itself (a fresh account without xdg-user-dirs has none)
    const QString d = QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    return !d.isEmpty() && d != QDir::cleanPath(QDir::homePath()) && QFileInfo(d).isDir() ? d : QString();
}

FolderView ViewStore::folderView(const QString &dir) const
{
    FolderView v;
    const QJsonObject o = m_dirs.value(dir).toObject();
    if (o.isEmpty()) {
        if (!m_downloads.isEmpty() && dir == m_downloads) {
            v.sort = QStringLiteral("modified");
            v.ascending = false;
        }
        return v;
    }
    v.sort = o.value(QStringLiteral("sort")).toString(v.sort);
    v.ascending = o.value(QStringLiteral("asc")).toBool(true);
    v.view = o.value(QStringLiteral("view")).toString(v.view);
    v.icon = std::clamp(o.value(QStringLiteral("icon")).toInt(v.icon), 48, 256);
    v.columns = o.value(QStringLiteral("columns")).toObject();
    v.grouped = o.value(QStringLiteral("group")).toBool(false);
    return v;
}

void ViewStore::setFolderView(const QString &dir, const FolderView &v)
{
    if (dir.isEmpty())
        return;
    if (v == FolderView{}) {
        m_dirs.remove(dir);
        return;
    }
    QJsonObject o{{QStringLiteral("sort"), v.sort},
                  {QStringLiteral("asc"), v.ascending},
                  {QStringLiteral("view"), v.view},
                  {QStringLiteral("icon"), v.icon},
                  {QStringLiteral("t"), static_cast<double>(++m_tick)}};
    // additive keys: an older build reads the rest and keeps them out of its own writes only for folders it changes
    if (!v.columns.isEmpty())
        o.insert(QStringLiteral("columns"), v.columns);
    if (v.grouped)
        o.insert(QStringLiteral("group"), true);
    m_dirs.insert(dir, o);
    if (m_dirs.size() <= maxFolders)
        return;
    // drop the folders touched longest ago
    std::vector<std::pair<double, QString>> ages;
    for (auto it = m_dirs.constBegin(); it != m_dirs.constEnd(); ++it)
        ages.emplace_back(it.value().toObject().value(QStringLiteral("t")).toDouble(), it.key());
    std::sort(ages.begin(), ages.end());
    for (std::size_t i = 0; i + maxFolders < ages.size(); ++i)
        m_dirs.remove(ages[i].second);
}

QString ViewStore::lastFolder(const QString &appId) const
{
    return m_apps.value(appId.isEmpty() ? QStringLiteral("-") : appId).toString();
}

void ViewStore::setLastFolder(const QString &appId, const QString &dir)
{
    m_apps.insert(appId.isEmpty() ? QStringLiteral("-") : appId, dir);
}

QStringList ViewStore::collapsedSections() const
{
    QStringList out;
    for (const QJsonValue &v : m_ui.value(QStringLiteral("collapsed")).toArray())
        out.append(v.toString());
    return out;
}

void ViewStore::setSectionCollapsed(const QString &section, bool collapsed)
{
    QStringList now = collapsedSections();
    now.removeAll(section);
    if (collapsed)
        now.append(section);
    m_ui.insert(QStringLiteral("collapsed"), QJsonArray::fromStringList(now));
}

QJsonObject ViewStore::uiObject(const QString &key) const
{
    return m_ui.value(key).toObject();
}

void ViewStore::setUiObject(const QString &key, const QJsonObject &o)
{
    if (o.isEmpty())
        m_ui.remove(key);
    else
        m_ui.insert(key, o);
}

QStringList ViewStore::recentLocations() const
{
    QStringList out;
    for (const QJsonValue &v : m_ui.value(QStringLiteral("recent")).toArray())
        out.append(v.toString());
    return out;
}

bool ViewStore::rememberLocation(const QString &path)
{
    QStringList now = recentLocations();
    if (!now.isEmpty() && now.constFirst() == path)
        return false;
    now.removeAll(path);
    now.prepend(path);
    while (now.size() > maxRecent)
        now.removeLast();
    m_ui.insert(QStringLiteral("recent"), QJsonArray::fromStringList(now));
    return true;
}

void ViewStore::clearRecentLocations()
{
    m_ui.remove(QStringLiteral("recent"));
}

void ViewStore::setUiValue(const QString &key, const QJsonValue &value)
{
    if (value.isNull() || value.isUndefined())
        m_ui.remove(key);
    else
        m_ui.insert(key, value);
}

QJsonObject ViewStore::session() const
{
    return m_ui.value(QStringLiteral("session")).toObject();
}

void ViewStore::setSession(const QJsonObject &session)
{
    m_ui.insert(QStringLiteral("session"), session);
}

bool ViewStore::save()
{
    if (m_readOnly)
        return false;
    return m_file.save(QJsonObject{{QStringLiteral("dirs"), m_dirs}, {QStringLiteral("apps"), m_apps},
                                   {QStringLiteral("ui"), m_ui}});
}

} // namespace erabu
