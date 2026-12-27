#include "ViewStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <vector>

namespace erabu {

ViewStore::ViewStore(QString file) : m_file(std::move(file))
{
    QFile f(m_file);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    m_dirs = root.value(QStringLiteral("dirs")).toObject();
    m_apps = root.value(QStringLiteral("apps")).toObject();
    for (auto it = m_dirs.constBegin(); it != m_dirs.constEnd(); ++it)
        m_tick = std::max(m_tick, static_cast<qint64>(it.value().toObject().value(QStringLiteral("t")).toDouble()));
}

QString ViewStore::defaultFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/hx-erabu/views.json");
}

FolderView ViewStore::folderView(const QString &dir) const
{
    FolderView v;
    const QJsonObject o = m_dirs.value(dir).toObject();
    if (o.isEmpty())
        return v;
    v.sort = o.value(QStringLiteral("sort")).toString(v.sort);
    v.ascending = o.value(QStringLiteral("asc")).toBool(true);
    v.view = o.value(QStringLiteral("view")).toString(v.view);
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
    m_dirs.insert(dir, QJsonObject{{QStringLiteral("sort"), v.sort},
                                   {QStringLiteral("asc"), v.ascending},
                                   {QStringLiteral("view"), v.view},
                                   {QStringLiteral("t"), static_cast<double>(++m_tick)}});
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

bool ViewStore::save() const
{
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile f(m_file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("dirs"), m_dirs}, {QStringLiteral("apps"), m_apps}})
                .toJson(QJsonDocument::Compact));
    return f.commit();
}

} // namespace erabu
