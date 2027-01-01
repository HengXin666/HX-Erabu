#include "CompressActions.h"

#include "ArchiveNames.h"
#include "PeerFolder.h"

#include "FileActions.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>

namespace erabu {

using namespace archive;

namespace {

Compressor *s_instance = nullptr;

QString sizeText(qint64 b)
{
    return QLocale().formattedDataSize(b, 1, QLocale::DataSizeTraditionalFormat);
}

bool canWrite(WriteFormat f)
{
    return !writeFormatInfo(f).needs7zz || !sevenZipPath().isEmpty();
}

} // namespace

Compressor::Compressor(FileActions &actions, QObject *parent) : QObject(parent), m_actions(actions)
{
    // one row per quick format, then the dialog; the archive lands in the folder shown, named after the selection
    const auto quick = [this](WriteFormat f) {
        return [this, f](const MenuContext &c, const QString &) {
            CompressOptions opt;
            opt.sources = c.paths();
            opt.format = f;
            opt.output = c.folder + QLatin1Char('/') + withSuffix(suggestedBaseName(opt.sources), f);
            start(std::move(opt));
        };
    };
    // a real folder only: recent:/// says folderWritable for its items' own folders, but has no place to put an archive
    const auto writable = [](const MenuContext &c) { return c.folderWritable && c.folder.startsWith(QLatin1Char('/')); };
    // Arke's one compress row (menu/build.rs:934-945): "压缩为“<name>.zip”", named as zipStemForTargets says and made
    // unique where it lands ("name (2).zip")
    const auto zipFor = [](const MenuContext &c, const QString &folder) {
        QList<NamedItem> items;
        for (const MenuItemInfo &i : c.items)
            items.append({i.path, i.isDir});
        const QString zip = QDir(folder).filePath(zipStemForTargets(c.folder, items) + QStringLiteral(".zip"));
        return QFileInfo(zip).exists() || QFileInfo(zip).isSymLink() ? archive::freeName(zip) : zip; // freeName always numbers
    };
    const auto zipInto = [this, zipFor](const MenuContext &c, const QString &folder) {
        CompressOptions opt;
        opt.sources = c.paths();
        opt.format = WriteFormat::Zip;
        opt.output = zipFor(c, folder);
        start(std::move(opt));
    };
    actions.registry().add({
        .id = QStringLiteral("archive.compressZip"),
        .text = tr("压缩为 zip"),
        .icon = QStringLiteral("package"),
        .group = MenuGroup::Compress,
        .order = 50,
        .targets = kAnyItem,
        .visible = writable,
        .run = [zipInto](const MenuContext &c, const QString &) { zipInto(c, c.folder); },
        .label = [zipFor](const MenuContext &c) { return tr("压缩为“%1”").arg(QFileInfo(zipFor(c, c.folder)).fileName()); },
    });
    // split view: the zip goes into the other pane's folder (Arke #1501, menu/archive.rs compress_to_peer)
    actions.registry().add({
        .id = QStringLiteral("archive.compressToPeer"),
        .text = tr("压缩到另一个窗格"),
        .icon = QStringLiteral("columns-2"),
        .group = MenuGroup::Archive,
        .order = 53,
        .targets = kAnyItem,
        .visible = [](const MenuContext &c) { return c.folder.startsWith(u'/') && !peerFolderOf(c.folder).isEmpty(); },
        .run = [zipInto](const MenuContext &c, const QString &) { zipInto(c, peerFolderOf(c.folder)); },
    });
    actions.registry().add({
        .id = QStringLiteral("archive.compress7z"),
        .text = tr("压缩为 7z"),
        .icon = QStringLiteral("package"),
        .group = MenuGroup::Compress,
        .order = 51,
        .targets = kAnyItem,
        .visible = [writable](const MenuContext &c) { return writable(c) && canWrite(WriteFormat::SevenZip); },
        .run = quick(WriteFormat::SevenZip),
    });
    actions.registry().add({
        .id = QStringLiteral("archive.compressTo"),
        .text = tr("压缩到…"),
        .icon = QStringLiteral("package"),
        .group = MenuGroup::Compress,
        .order = 52,
        .targets = kAnyItem,
        .visible = writable,
        .run = [this](const MenuContext &c, const QString &) {
            emit dialogRequested(c.paths(), c.folder, suggestedBaseName(c.paths()));
        },
    });
}

Compressor::~Compressor()
{
    for (CompressJob *j : std::as_const(m_jobs))
        delete j; // cancels and waits; the staging folder goes with it
    if (s_instance == this)
        s_instance = nullptr;
}

void Compressor::setInstance(Compressor *c)
{
    s_instance = c;
}

Compressor *Compressor::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QVariantList Compressor::formats() const
{
    QVariantList out;
    for (const WriteFormatInfo &f : writeFormats())
        out.append(QVariantMap{{QStringLiteral("id"), f.id},
                               {QStringLiteral("suffix"), f.suffix},
                               {QStringLiteral("password"), f.password},
                               {QStringLiteral("encryptNames"), f.encryptNames},
                               {QStringLiteral("available"), canWrite(f.format)}});
    return out;
}

QString Compressor::suggestedName(const QStringList &paths) const
{
    return suggestedBaseName(paths);
}

bool Compressor::exists(const QString &folder, const QString &fileName) const
{
    return !fileName.isEmpty() && QFileInfo(QDir(folder).filePath(fileName)).exists();
}

QString Compressor::freeName(const QString &folder, const QString &fileName) const
{
    return QFileInfo(archive::freeName(QDir(folder).filePath(fileName))).fileName();
}

bool Compressor::compress(const QVariantMap &request)
{
    const auto format = writeFormatFromId(request.value(QStringLiteral("format")).toString());
    QString name = request.value(QStringLiteral("name")).toString().trimmed();
    if (!format || name.isEmpty() || name.contains(QLatin1Char('/')) || name == QLatin1String(".") || name == QLatin1String("..")) {
        emit message(tr("压缩包的名字不能用"), QStringLiteral("error"));
        return false;
    }
    CompressOptions opt;
    opt.sources = request.value(QStringLiteral("paths")).toStringList();
    opt.format = *format;
    opt.output = QDir(request.value(QStringLiteral("folder")).toString()).filePath(withSuffix(name, *format));
    const QString password = request.value(QStringLiteral("password")).toString();
    if (!password.isEmpty())
        opt.password = password;
    opt.encryptNames = !password.isEmpty() && request.value(QStringLiteral("encryptNames")).toBool();
    opt.conflicts = request.value(QStringLiteral("overwrite")).toBool() ? ConflictPolicy::Overwrite : ConflictPolicy::KeepBoth;
    return start(std::move(opt), request.value(QStringLiteral("remember")).toBool()) != 0;
}

quint64 Compressor::start(CompressOptions opt, bool rememberPassword)
{
    if (opt.sources.isEmpty())
        return 0;
    if (!canWrite(opt.format)) {
        emit message(tr("没有 7zz, 不能压缩成 7z"), QStringLiteral("error"));
        return 0;
    }
    const QString password = opt.password.value_or(QString());
    if (rememberPassword && !password.isEmpty())
        PasswordVault::instance().add(password, tr("压缩 %1 时设的").arg(QFileInfo(opt.output).fileName()));
    const QString folder = QFileInfo(opt.output).absolutePath();
    const QString title = tr("压缩为 %1").arg(QFileInfo(opt.output).fileName());
    auto *job = new CompressJob(std::move(opt));
    const quint64 id = m_actions.addTask(title, QStringLiteral("package"),
                                         {[job] { job->cancel(); }, [job](bool p) { p ? job->pause() : job->resume(); }});
    m_jobs.insert(id, job);
    connect(job, &CompressJob::progress, this, [this, id](const Progress &p) {
        QString detail;
        if (p.totalBytes > 0)
            detail = sizeText(p.doneBytes) + QStringLiteral(" / ") + sizeText(p.totalBytes);
        if (!p.current.isEmpty())
            detail += (detail.isEmpty() ? QString() : QStringLiteral(" · ")) + QFileInfo(p.current).fileName();
        m_actions.updateTask(id, p.totalBytes > 0 ? double(p.doneBytes) / double(p.totalBytes) : -1, detail);
    });
    connect(job, &CompressJob::finished, this, [this, id, folder](const Result &r) {
        if (CompressJob *j = m_jobs.take(id))
            j->deleteLater();
        QString detail;
        if (r.ok() && !r.written.isEmpty())
            detail = tr("%1 · %2").arg(QFileInfo(r.written.constFirst()).fileName(), sizeText(QFileInfo(r.written.constFirst()).size()));
        else
            detail = r.status == Status::Cancelled ? tr("已取消") : r.message;
        QStringList select;
        for (const QString &w : r.written)
            select.append(QFileInfo(w).fileName());
        m_actions.finishTask(id, r.ok() || r.status == Status::Cancelled, detail, {folder}, select);
        if (!r.ok() && r.status != Status::Cancelled)
            emit message(tr("压缩失败: %1").arg(r.message), QStringLiteral("error"));
        emit finished(id, r);
    });
    job->start();
    return id;
}

} // namespace erabu
