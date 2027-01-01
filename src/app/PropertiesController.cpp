#include "PropertiesController.h"

#include "MimeApps.h"
#include "Mounts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QPointer>
#include <QStorageInfo>
#include <QtConcurrent/QtConcurrentRun>

namespace p = erabu::preview;

namespace {

QString bytesText(qint64 bytes) // facts.rs:46-57 size_text
{
    if (bytes < 1024)
        return QStringLiteral("%1 字节").arg(bytes);
    return QStringLiteral("%1（%2 字节）").arg(p::formatSize(bytes), QLocale::system().toString(bytes));
}

QString containsText(const p::Usage &u) // facts.rs:59-67
{
    return QStringLiteral("%1 个文件、%2 个文件夹").arg(QLocale::system().toString(u.files), QLocale::system().toString(u.folders));
}

QVariantMap row(const QString &id, const QString &label, const QString &value, const QVariantMap &extra = {})
{
    QVariantMap m{{"id", id}, {"label", label}, {"value", value}};
    for (auto it = extra.cbegin(); it != extra.cend(); ++it)
        m.insert(it.key(), it.value());
    return m;
}

} // namespace

PropertiesController::PropertiesController(QObject *parent)
    : QObject(parent)
{
}

PropertiesController::~PropertiesController()
{
    release();
}

void PropertiesController::release()
{
    if (m_cancel)
        m_cancel->store(true);
    if (m_hashCancel)
        m_hashCancel->store(true);
}

void PropertiesController::setPaths(const QStringList &paths)
{
    release();
    ++m_generation;
    m_paths = paths;
    m_hashState = QStringLiteral("idle");
    m_hash.clear();
    m_hashPercent = 0;
    m_nameError.clear();
    m_attrError.clear();
    m_recursive = false;
    refreshFacts();
    emit pathsChanged();
    startWalk();
    emit changed();
}

void PropertiesController::refreshFacts()
{
    m_facts.clear();
    for (const QString &path : std::as_const(m_paths))
        m_facts.append(p::facts(path));
    m_photo.reset();
    m_photoSize = {};
    m_drive = false;
    m_app.clear();
    if (single()) {
        const p::Facts &f = m_facts.first();
        // read.rs:134-175: a picture of the content for a photo
        if (f.mime.startsWith(QLatin1String("image/"))) {
            QImageReader r(f.path);
            r.setAutoTransform(true);
            if (r.canRead()) {
                m_photoSize = r.size();
                if (r.transformation() & QImageIOHandler::TransformationRotate90)
                    m_photoSize.transpose();
                m_photo = p::photoInfo(f.path);
            }
        }
        // a drive: the root of a mount (properties.rs:267 is_drive_root)
        if (f.isDir) {
            for (const erabu::Mount &m : erabu::currentMounts())
                if (m.path == f.path) {
                    m_drive = true;
                    m_driveFs = m.fsType;
                    const QStorageInfo si(f.path);
                    m_driveFree = si.bytesAvailable();
                    m_driveTotal = si.bytesTotal();
                }
        } else {
            static const erabu::MimeApps apps = erabu::MimeApps::fromEnvironment();
            if (const auto app = apps.defaultFor(f.mime))
                m_app = app->name.isEmpty() ? app->id : app->name;
            else
                m_app = QStringLiteral("没有程序"); // props.no_app
        }
    }
}

bool PropertiesController::anyFolder() const
{
    return std::any_of(m_facts.cbegin(), m_facts.cend(), [](const p::Facts &f) { return f.isDir; });
}

QString PropertiesController::title() const // window.rs:194-203
{
    if (m_facts.isEmpty())
        return {};
    const QString base = single() ? m_facts.first().name : QStringLiteral("%1 个项目").arg(m_facts.size());
    return base + QStringLiteral(" 属性");
}

QString PropertiesController::name() const
{
    return single() ? m_facts.first().name : QStringLiteral("%1 个项目").arg(m_facts.size());
}

QString PropertiesController::iconName() const
{
    if (!single())
        return QStringLiteral("image://erabu-icon/folder-documents");
    const p::Facts &f = m_facts.first();
    if (m_drive)
        return QStringLiteral("image://erabu-icon/drive-harddisk");
    return QStringLiteral("image://erabu-icon/") + (f.isDir ? QStringLiteral("folder") : f.iconName.isEmpty() ? QStringLiteral("unknown") : f.iconName);
}

QUrl PropertiesController::picture() const
{
    return m_photoSize.isValid() && single() ? QUrl::fromLocalFile(m_facts.first().path) : QUrl();
}

QStringList PropertiesController::summaryLines() const // facts.rs:77-128
{
    QStringList lines;
    if (m_facts.isEmpty())
        return lines;
    const QString dot = QStringLiteral(" · ");
    if (m_drive) {
        QStringList parts;
        if (!m_driveFs.isEmpty())
            parts << m_driveFs;
        if (m_driveTotal > 0)
            parts << QStringLiteral("已用 %1，共 %2").arg(p::formatSize(m_driveTotal - m_driveFree), p::formatSize(m_driveTotal));
        lines << parts.join(dot);
        return lines;
    }
    const QString more = m_counting == QLatin1String("running") && anyFolder() ? QStringLiteral(" …") : QString();
    qint64 size = -1;
    if (isFile())
        size = m_facts.first().size;
    else if (m_haveUsage)
        size = m_usage.bytes;
    if (single()) {
        const p::Facts &f = m_facts.first();
        QStringList parts = {p::typeLabel(f)};
        if (size >= 0)
            parts << p::formatSize(size) + more;
        if (m_photoSize.isValid()) {
            parts << QStringLiteral("%1 × %2").arg(m_photoSize.width()).arg(m_photoSize.height());
            if (m_photo && !m_photo->camera.isEmpty())
                parts << m_photo->camera;
        }
        if (f.isDir && m_haveUsage)
            parts << containsText(m_usage);
        lines << parts.join(dot);
    } else {
        QStringList parts = {QStringLiteral("%1 个项目").arg(m_facts.size())};
        if (size >= 0)
            parts << p::formatSize(size) + more;
        lines << parts.join(dot);
        if (m_haveUsage && anyFolder())
            lines << containsText(m_usage);
    }
    return lines;
}

QVariantList PropertiesController::generalRows() const // facts.rs:130-243 (the rows that are not times)
{
    QVariantList out;
    if (m_facts.isEmpty())
        return out;
    const QString calculating = p::label(QStringLiteral("props.calculating"));
    // facts.rs:130-143: the folder all of them are in
    const QString folder = m_facts.first().folder;
    if (std::all_of(m_facts.cbegin(), m_facts.cend(), [&](const p::Facts &f) { return f.folder == folder; }) && !folder.isEmpty())
        out.append(row(QStringLiteral("props-location"), p::label(QStringLiteral("col.location")), folder,
                       {{"link", single() ? m_facts.first().path : folder}}));
    if (!m_drive) {
        const bool walking = m_counting == QLatin1String("running") && anyFolder();
        qint64 bytes = -1, onDisk = -1;
        if (isFile()) {
            bytes = m_facts.first().size;
            onDisk = m_facts.first().onDisk;
        } else if (m_haveUsage) {
            bytes = m_usage.bytes;
            onDisk = m_usage.onDisk;
        }
        QString size = calculating;
        if (bytes >= 0) {
            size = bytesText(bytes);
            if (walking)
                size += QStringLiteral(" …");
            if (m_haveUsage && m_usage.partial && !walking)
                size = QStringLiteral("%1，至少").arg(size); // props.at_least
        }
        out.append(row(QStringLiteral("props-size"), p::label(QStringLiteral("col.size")), size, {{"stoppable", walking}}));
        out.append(row(QStringLiteral("props-ondisk"), p::label(QStringLiteral("props.size_on_disk")), onDisk >= 0 ? bytesText(onDisk) : calculating));
        if (anyFolder())
            out.append(row(QStringLiteral("props-contains"), p::label(QStringLiteral("props.contains_label")),
                           m_haveUsage ? containsText(m_usage) : calculating));
        if (m_photoSize.isValid())
            out.append(row(QStringLiteral("props-dimensions"), p::label(QStringLiteral("preview.dimensions")),
                           QStringLiteral("%1 × %2").arg(m_photoSize.width()).arg(m_photoSize.height())));
    } else {
        // cards.rs:374-420 drive_rows
        out.append(row(QStringLiteral("props-drive-used"), QStringLiteral("已用"), p::formatSize(m_driveTotal - m_driveFree)));
        out.append(row(QStringLiteral("props-drive-free"), QStringLiteral("可用"), p::formatSize(m_driveFree)));
        out.append(row(QStringLiteral("props-drive-total"), QStringLiteral("容量"), p::formatSize(m_driveTotal)));
        if (!m_driveFs.isEmpty())
            out.append(row(QStringLiteral("props-drive-fs"), QStringLiteral("文件系统"), m_driveFs));
    }
    return out;
}

QVariantList PropertiesController::timeRows() const // facts.rs:203-224
{
    QVariantList out;
    if (!single())
        return out;
    const p::Facts &f = m_facts.first();
    if (m_photo && !m_photo->taken.isEmpty())
        out.append(row(QStringLiteral("props-taken"), p::label(QStringLiteral("props.taken")), m_photo->taken));
    if (f.created.isValid())
        out.append(row(QStringLiteral("props-created"), p::label(QStringLiteral("col.created")), p::formatTimeLong(f.created)));
    if (f.modified.isValid())
        out.append(row(QStringLiteral("props-modified"), p::label(QStringLiteral("col.modified")), p::formatTimeLong(f.modified)));
    if (f.accessed.isValid())
        out.append(row(QStringLiteral("props-accessed"), p::label(QStringLiteral("props.accessed")), p::formatTimeLong(f.accessed)));
    return out;
}

QString PropertiesController::linkTarget() const
{
    return single() ? m_facts.first().linkTarget : QString();
}

QString PropertiesController::readOnly() const
{
    const qsizetype on = std::count_if(m_facts.cbegin(), m_facts.cend(), [](const p::Facts &f) { return f.readOnly; });
    return on == 0 ? QStringLiteral("off") : on == m_facts.size() ? QStringLiteral("on") : QStringLiteral("mixed");
}

QString PropertiesController::hidden() const
{
    const qsizetype on = std::count_if(m_facts.cbegin(), m_facts.cend(), [](const p::Facts &f) { return f.hidden; });
    return on == 0 ? QStringLiteral("off") : on == m_facts.size() ? QStringLiteral("on") : QStringLiteral("mixed");
}

void PropertiesController::setRecursive(bool on)
{
    if (on == m_recursive)
        return;
    m_recursive = on;
    emit changed();
}

QVariantMap PropertiesController::space() const // facts.rs:245-268
{
    if (!m_haveUsage || !anyFolder() || (m_usage.bytes == 0 && m_counting == QLatin1String("done")))
        return {};
    QList<QPair<int, qint64>> cats;
    for (int c = 0; c < p::kCategories; ++c)
        if (m_usage.categories[c] > 0)
            cats.append({c, m_usage.categories[c]});
    std::sort(cats.begin(), cats.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    QVariantList categories;
    for (const auto &c : cats)
        categories.append(QVariantMap{{"index", c.first},
                                      {"name", p::categoryName(p::Category(c.first))},
                                      {"bytes", double(c.second)},
                                      {"share", m_usage.bytes > 0 ? double(c.second) / double(m_usage.bytes) : 0.0},
                                      {"sizeText", p::formatSize(c.second)}});
    QVariantList largest;
    for (const auto &l : m_usage.largest(3))
        largest.append(QVariantMap{{"name", l.first},
                                   {"sizeText", p::formatSize(l.second)},
                                   {"share", m_usage.bytes > 0 ? double(l.second) / double(m_usage.bytes) : 0.0}});
    return {{"total", p::formatSize(m_usage.bytes)}, {"categories", categories}, {"largest", largest}};
}

void PropertiesController::startWalk()
{
    m_haveUsage = false;
    m_usage = {};
    if (!anyFolder() || m_drive) {
        m_counting = QStringLiteral("done");
        return;
    }
    m_counting = QStringLiteral("running");
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const quint64 gen = m_generation;
    const QStringList paths = m_paths;
    auto cancel = m_cancel;
    QPointer<PropertiesController> self(this);
    QtConcurrent::run([paths, cancel, self, gen] {
        return p::walk(paths, *cancel, [self, gen](const p::Usage &u) {
            // counted so far, as the walk goes (count.rs:366 count_space reports)
            QMetaObject::invokeMethod(self.data(), [self, gen, u] {
                if (!self || gen != self->m_generation || self->m_counting != QLatin1String("running"))
                    return;
                self->m_usage = u;
                self->m_haveUsage = true;
                emit self->changed();
            }, Qt::QueuedConnection);
        });
    }).then(this, [self, gen, cancel](p::Usage u) {
        if (!self || gen != self->m_generation)
            return;
        self->m_usage = u;
        self->m_haveUsage = true;
        self->m_counting = cancel->load() ? QStringLiteral("stopped") : QStringLiteral("done");
        if (cancel->load())
            self->m_usage.partial = true;
        emit self->changed();
        emit self->counted();
    });
}

void PropertiesController::stopCounting()
{
    if (m_cancel && m_counting == QLatin1String("running"))
        m_cancel->store(true);
}

QString PropertiesController::rename(const QString &newName)
{
    if (!single())
        return {};
    const p::Facts &f = m_facts.first();
    const QString name = newName.trimmed();
    m_nameError.clear();
    if (name == f.name || name.isEmpty()) {
        emit changed();
        return {};
    }
    if (name.contains(u'/') || name == QLatin1String(".") || name == QLatin1String("..")) {
        m_nameError = QStringLiteral("无法重命名：名称不能含 “/”");
    } else {
        const QString target = QDir(f.folder).filePath(name);
        if (QFileInfo::exists(target))
            m_nameError = QStringLiteral("无法重命名：“%1” 已经存在").arg(name);
        else if (!QFile::rename(f.path, target))
            m_nameError = QStringLiteral("无法重命名：没有权限或文件正在使用");
        else {
            setPaths({target});
            return {};
        }
    }
    emit changed();
    return m_nameError;
}

void PropertiesController::setReadOnlyOn(bool on)
{
    m_attrError.clear();
    QString error;
    if (!p::setReadOnly(m_paths, on, m_recursive && anyFolder(), &error))
        m_attrError = QStringLiteral("无法更改属性：%1").arg(error); // props.attr_failed
    const bool rec = m_recursive;
    refreshFacts();
    m_recursive = rec;
    emit changed();
}

void PropertiesController::startHash()
{
    if (!isFile() || m_hashState == QLatin1String("running"))
        return;
    m_hashCancel = std::make_shared<std::atomic_bool>(false);
    m_hashState = QStringLiteral("running");
    m_hashPercent = 0;
    emit changed();
    const QString path = m_facts.first().path;
    auto cancel = m_hashCancel;
    const quint64 gen = m_generation;
    QPointer<PropertiesController> self(this);
    QtConcurrent::run([path, cancel, self, gen] {
        QString error;
        auto hex = p::sha256(path, *cancel, [self, gen](int percent) {
            QMetaObject::invokeMethod(self.data(), [self, gen, percent] {
                if (self && gen == self->m_generation && self->m_hashState == QLatin1String("running")) {
                    self->m_hashPercent = percent;
                    emit self->changed();
                }
            }, Qt::QueuedConnection);
        }, &error);
        return QPair<QString, QString>(hex.value_or(QString()), hex ? QString() : error);
    }).then(this, [self, gen, cancel](QPair<QString, QString> r) {
        if (!self || gen != self->m_generation)
            return;
        if (cancel->load())
            self->m_hashState = QStringLiteral("idle");
        else if (!r.first.isEmpty()) {
            self->m_hashState = QStringLiteral("done");
            self->m_hash = r.first;
        } else {
            self->m_hashState = QStringLiteral("failed");
            self->m_hash = r.second;
        }
        emit self->changed();
        emit self->hashed();
    });
}

void PropertiesController::cancelHash()
{
    if (m_hashCancel)
        m_hashCancel->store(true);
}
