#include "ArchiveBrowser.h"

#include "ArchiveCache.h"
#include "ArchiveTasks.h"
#include "NaturalSort.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QStringDecoder>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

namespace erabu {

namespace a = archive;

struct ArchiveBrowser::Private
{
    a::Detection detection;
    std::unique_ptr<a::ListJob> list;
    std::unique_ptr<a::SniffJob> sniff;
    quint64 generation = 0;     // bumps when another archive opens: late results of the old one are dropped
    QSet<QString> forced;       // files the user asked to open as archives whatever their name says
    int fetchAttempt = 0;
    bool fetchTyped = false;    // m_password came from the prompt and is not verified yet
};

namespace {

constexpr qint64 kPreviewBytes = 64ll << 20; // previews (images, text) need the start of a file at most

struct Fetched
{
    a::Status status = a::Status::Ok;
    QString message;
    QStringList files; // local copies, same order as asked
};

} // namespace

ArchiveBrowser::ArchiveBrowser(FolderModel *files, QObject *parent)
    : QObject(parent), m_files(files), d(std::make_unique<Private>())
{
    m_isArchive = [](const QString &path) { return a::guessFromName(QFileInfo(path).fileName()) != a::Format::Unknown; };
}

ArchiveBrowser::~ArchiveBrowser() = default;

QString ArchiveBrowser::archiveName() const
{
    return QFileInfo(m_archive).fileName();
}

bool ArchiveBrowser::handles(const QString &path) const
{
    return splitArchivePath(path, [this](const QString &file) {
               return file == m_archive || d->forced.contains(file) || m_isArchive(file);
           })
        .has_value();
}

bool ArchiveBrowser::isFolder(const QString &path) const
{
    if (!active() || !(path == m_archive || path.startsWith(m_archive + u'/')))
        return false;
    return m_index.isDir(path.mid(m_archive.size() + 1));
}

void ArchiveBrowser::show(const QString &path)
{
    const auto split = splitArchivePath(path, [this](const QString &file) {
        return file == m_archive || d->forced.contains(file) || m_isArchive(file);
    });
    if (!split)
        return;
    if (split->archive != m_archive)
        openArchive(split->archive);
    m_inner = split->inner;
    refresh();
}

void ArchiveBrowser::leave()
{
    if (!active())
        return;
    ++d->generation;
    d->list.reset();
    d->sniff.reset();
    m_archive.clear();
    m_inner.clear();
    m_index.clear();
    m_password.clear();
    m_prompt.clear();
    m_pendingFetch.clear();
    emit promptChanged();
    emit activeChanged();
    emit stateChanged();
}

void ArchiveBrowser::openArchive(const QString &archive)
{
    leave();
    const quint64 gen = ++d->generation;
    m_archive = archive;
    m_inner.clear();
    m_index.clear();
    m_encoding.clear();
    m_detectedEncoding.clear();
    m_password.clear();
    m_comment.clear();
    m_headersEncrypted = m_sniffing = m_sniffFailed = m_fetchAfterSniff = false;
    m_listing = true;
    m_error.clear();
    m_description.clear();
    m_status = tr("正在读取压缩包…");
    d->detection = {};
    emit activeChanged();
    emit stateChanged();

    // detect reads the head and tail (Deep: the whole file, for an archive hidden in the middle): a worker
    auto *watch = new QFutureWatcher<a::Detection>(this);
    connect(watch, &QFutureWatcher<a::Detection>::finished, this, [this, watch, gen] {
        watch->deleteLater();
        if (gen != d->generation)
            return;
        d->detection = watch->result();
        if (!d->detection.isArchive()) {
            m_listing = false;
            m_error = QStringLiteral("not-archive");
            m_status.clear();
            emit stateChanged();
            refresh();
            return;
        }
        m_description = d->detection.description;
        startListing();
    });
    watch->setFuture(QtConcurrent::run([archive] {
        a::Detection det = a::detect(archive);
        return det.isArchive() ? det : a::detect(archive, a::DetectDepth::Deep);
    }));
}

void ArchiveBrowser::startListing()
{
    const quint64 gen = d->generation;
    m_index.clear();
    m_listing = true;
    a::OpenOptions opt;
    opt.encoding = m_encoding;
    if (!m_password.isEmpty())
        opt.password = m_password;
    const bool vault = a::PasswordVault::instance().enabled();
    opt.sniff = vault;
    opt.remember = vault;
    d->list = std::make_unique<a::ListJob>(d->detection, opt);
    a::ListJob *job = d->list.get();
    connect(job, &a::ListJob::entries, this, [this, gen](const QList<a::Entry> &batch) {
        if (gen != d->generation)
            return;
        m_index.add(batch);
        refresh();
    });
    connect(job, &a::ListJob::passwordRequested, this, [this, gen](const a::PasswordPrompt &p) {
        if (gen != d->generation)
            return;
        // the names themselves are encrypted and no remembered password opened them: nothing to show without one
        m_headersEncrypted = p.headersEncrypted;
        m_status = tr("记住的密码都打不开, 需要密码才能看到内容");
        emit stateChanged();
        ask(QStringLiteral("list"), p.attempt);
    });
    connect(job, &a::ListJob::finished, this, [this, gen](const a::Result &r) {
        if (gen != d->generation)
            return;
        m_listing = false;
        m_comment = r.comment;
        m_detectedEncoding = r.encoding;
        if (!r.password.isEmpty()) {
            m_headersEncrypted = true;
            unlocked(r.password, r.passwordSource, r.passwordSource == QStringLiteral("用户输入"));
        }
        if (!r.ok() && r.status != a::Status::Cancelled)
            m_error = r.message.isEmpty() ? tr("读不出这个压缩包") : r.message;
        if (m_status == tr("正在读取压缩包…"))
            m_status.clear();
        emit stateChanged();
        refresh();
        if (m_index.anyEncrypted() && m_password.isEmpty())
            startSniffing();
    });
    job->start();
}

void ArchiveBrowser::startSniffing()
{
    if (!a::PasswordVault::instance().enabled()) {
        m_sniffFailed = true;
        m_status = tr("加密的压缩包 · 打开里面的文件时输入密码");
        emit stateChanged();
        return;
    }
    const quint64 gen = d->generation;
    m_sniffing = true;
    m_status = tr("加密 · 正在试记住的密码…");
    emit stateChanged();
    d->sniff = std::make_unique<a::SniffJob>(d->detection, m_comment);
    connect(d->sniff.get(), &a::SniffJob::found, this, [this, gen](const QString &pw, const QString &reason) {
        if (gen == d->generation)
            unlocked(pw, reason, false);
    });
    connect(d->sniff.get(), &a::SniffJob::finished, this, [this, gen](const a::SniffResult &r) {
        if (gen != d->generation)
            return;
        m_sniffing = false;
        if (m_password.isEmpty()) {
            m_sniffFailed = true;
            m_status = r.status == a::Status::Unsupported ? tr("加密的压缩包 · 需要 7zz 才能解开")
                                                         : tr("加密 · 记住的密码都不对, 取文件时再问");
            if (m_fetchAfterSniff) {
                m_fetchAfterSniff = false;
                ask(QStringLiteral("fetch"), 0);
            }
        }
        emit stateChanged();
    });
    d->sniff->start();
}

void ArchiveBrowser::unlocked(const QString &password, const QString &reason, bool typed)
{
    m_password = password;
    m_sniffFailed = false;
    m_status = typed ? tr("已解锁") : tr("已用记住的密码解锁");
    if (!typed && !reason.isEmpty())
        m_status += QStringLiteral(" (") + reason + u')';
    if (typed && a::PasswordVault::instance().enabled())
        a::PasswordVault::instance().recordSuccess(password, d->detection);
    emit stateChanged();
    refresh();
    if (!m_pendingFetch.isEmpty() && m_prompt.isEmpty()) {
        const QStringList pending = std::exchange(m_pendingFetch, {});
        m_fetchAfterSniff = false;
        runFetch(pending, m_pendingPurpose);
    }
}

void ArchiveBrowser::refresh()
{
    if (!active())
        return;
    const QString folder = m_inner.isEmpty() ? m_archive : m_archive + u'/' + m_inner;
    std::vector<Entry> rows;
    const QList<a::Entry> children = m_index.children(m_inner);
    rows.reserve(size_t(children.size()));
    for (const a::Entry &ae : children) {
        Entry e;
        e.name = ae.path.section(u'/', -1);
        e.key = naturalSortKey(e.name);
        e.isDir = ae.isDir;
        e.size = ae.isDir ? 0 : std::max<qint64>(0, ae.size);
        e.mtime = ae.modified.isValid() ? ae.modified.toMSecsSinceEpoch() : kUnknownTime;
        e.statted = true;
        e.hidden = e.name.startsWith(u'.');
        e.packed = ae.packedSize;
        e.locked = ae.encrypted && m_password.isEmpty();
        rows.push_back(std::move(e));
    }
    QString error = m_error;
    if (error.isEmpty() && !m_listing && !m_inner.isEmpty() && !m_index.isDir(m_inner))
        error = QStringLiteral("not-found");
    m_files->showEntries(folder, std::move(rows), m_listing, error);
}

void ArchiveBrowser::setEncoding(const QString &encoding)
{
    const QByteArray enc = encoding.toLatin1();
    if (enc == m_encoding)
        return;
    m_encoding = enc;
    // the names are re-read from the bytes the engine kept; nothing is listed again
    m_index.redecode([enc](const QByteArray &raw) { return a::decodeName(raw, enc); });
    emit stateChanged();
    refresh();
}

QVariantList ArchiveBrowser::encodings() const
{
    QString autoText = tr("自动识别");
    if (!m_detectedEncoding.isEmpty()) {
        static const QHash<QByteArray, QString> names{{a::encodings::Utf8, QStringLiteral("UTF-8")},
                                                      {a::encodings::ShiftJis, QStringLiteral("Shift-JIS")},
                                                      {a::encodings::Gbk, QStringLiteral("GBK")},
                                                      {a::encodings::Big5, QStringLiteral("Big5")}};
        autoText += QStringLiteral(" (") + names.value(m_detectedEncoding, QString::fromLatin1(m_detectedEncoding)) + u')';
    }
    return {QVariantMap{{QStringLiteral("id"), QString()}, {QStringLiteral("text"), autoText}},
            QVariantMap{{QStringLiteral("id"), QString::fromLatin1(a::encodings::Utf8)}, {QStringLiteral("text"), QStringLiteral("UTF-8")}},
            QVariantMap{{QStringLiteral("id"), QString::fromLatin1(a::encodings::ShiftJis)}, {QStringLiteral("text"), tr("日文 Shift-JIS (CP932)")}},
            QVariantMap{{QStringLiteral("id"), QString::fromLatin1(a::encodings::Gbk)}, {QStringLiteral("text"), tr("简体中文 GBK (GB18030)")}},
            QVariantMap{{QStringLiteral("id"), QString::fromLatin1(a::encodings::Big5)}, {QStringLiteral("text"), tr("繁体中文 Big5")}}};
}

void ArchiveBrowser::ask(const QString &kind, int attempt)
{
    m_prompt = {{QStringLiteral("kind"), kind},
                {QStringLiteral("archive"), archiveName()},
                {QStringLiteral("attempt"), attempt},
                {QStringLiteral("headersEncrypted"), kind == QLatin1String("list")},
                {QStringLiteral("remember"), a::PasswordVault::instance().enabled()}};
    emit promptChanged();
}

void ArchiveBrowser::answerPassword(const QString &password)
{
    if (m_prompt.isEmpty())
        return;
    const QString kind = m_prompt.value(QStringLiteral("kind")).toString();
    m_prompt.clear();
    emit promptChanged();
    if (kind == QLatin1String("list")) {
        if (d->list)
            d->list->answerPassword(password.isEmpty() ? std::nullopt : std::optional<QString>(password));
        return;
    }
    if (password.isEmpty()) {
        m_pendingFetch.clear();
        return;
    }
    m_password = password;
    d->fetchTyped = true;
    const QStringList pending = std::exchange(m_pendingFetch, {});
    runFetch(pending, m_pendingPurpose);
}

void ArchiveBrowser::open(const QStringList &paths)
{
    QStringList inner;
    for (const QString &p : paths)
        if (p.startsWith(m_archive + u'/') && !isFolder(p))
            inner.append(p.mid(m_archive.size() + 1));
    if (!inner.isEmpty())
        fetch(inner, Purpose::Open);
}

void ArchiveBrowser::preview(const QString &path)
{
    if (active() && path.startsWith(m_archive + u'/') && !isFolder(path))
        fetch({path.mid(m_archive.size() + 1)}, Purpose::Preview);
}

void ArchiveBrowser::fetch(const QStringList &inner, Purpose purpose)
{
    bool needsPassword = false;
    for (const QString &p : inner)
        if (const a::Entry *e = m_index.file(p); e && e->encrypted)
            needsPassword = true;
    if (!needsPassword || !m_password.isEmpty()) {
        runFetch(inner, purpose);
        return;
    }
    m_pendingFetch = inner;
    m_pendingPurpose = purpose;
    if (m_sniffing) {
        // the background sniff may still find it: wait for it rather than ask now
        m_fetchAfterSniff = true;
        return;
    }
    d->fetchAttempt = 0;
    ask(QStringLiteral("fetch"), 0);
}

QString ArchiveBrowser::cacheDir() const
{
    const QFileInfo fi(m_archive);
    const QByteArray key = QCryptographicHash::hash((m_archive + QString::number(fi.size()) + fi.lastModified().toString(Qt::ISODate)).toUtf8(),
                                                    QCryptographicHash::Sha1).toHex().left(16);
    return archivecache::root() + u'/' + QString::fromLatin1(key);
}

void ArchiveBrowser::runFetch(const QStringList &inner, Purpose purpose)
{
    QList<int> indexes;
    QStringList names;
    for (const QString &p : inner) {
        const a::Entry *e = m_index.file(p);
        if (e && !e->isDir && e->index >= 0) {
            indexes.append(e->index);
            names.append(p);
        }
    }
    if (indexes.isEmpty())
        return;
    const quint64 gen = d->generation;
    const a::Detection det = d->detection;
    a::OpenOptions opt;
    opt.encoding = m_encoding;
    opt.sniff = false;
    opt.remember = false; // a typed password is recorded below once it opened the file
    if (!m_password.isEmpty())
        opt.password = m_password;
    const QString dir = cacheDir();
    const qint64 limit = purpose == Purpose::Preview ? kPreviewBytes : -1;

    auto *watch = new QFutureWatcher<Fetched>(this);
    connect(watch, &QFutureWatcher<Fetched>::finished, this, [this, watch, gen, names, purpose] {
        watch->deleteLater();
        if (gen != d->generation)
            return;
        const Fetched f = watch->result();
        if (f.status == a::Status::WrongPassword || f.status == a::Status::NeedPassword) {
            m_password.clear();
            d->fetchTyped = false;
            m_pendingFetch = names;
            m_pendingPurpose = purpose;
            ask(QStringLiteral("fetch"), ++d->fetchAttempt);
            refresh();
            return;
        }
        if (f.status != a::Status::Ok) {
            emit notice(f.message.isEmpty() ? tr("取不出这个文件") : f.message);
            return;
        }
        if (std::exchange(d->fetchTyped, false))
            unlocked(m_password, QStringLiteral("用户输入"), true);
        d->fetchAttempt = 0;
        for (qsizetype i = 0; i < f.files.size(); ++i) {
            if (purpose == Purpose::Preview)
                emit previewReady(m_archive + u'/' + names.at(i), f.files.at(i));
            else if (m_open)
                m_open(QUrl::fromLocalFile(f.files.at(i)));
        }
    });
    watch->setFuture(QtConcurrent::run([det, opt, indexes, names, dir, limit] {
        Fetched out;
        for (qsizetype i = 0; i < indexes.size(); ++i) {
            a::Result r;
            std::unique_ptr<QIODevice> dev = a::openEntry(det, indexes.at(i), opt, &r);
            if (!dev) {
                out.status = r.status == a::Status::Ok ? a::Status::IoError : r.status;
                out.message = r.message;
                return out;
            }
            // the cache mirrors the archive's paths, so an opened file keeps its own name (and its app's title)
            const QString target = QDir::cleanPath(dir + u'/' + names.at(i));
            if (!target.startsWith(dir + u'/')) {
                out.status = a::Status::UnsafePath;
                return out;
            }
            QDir().mkpath(QFileInfo(target).absolutePath());
            QSaveFile file(target);
            if (!file.open(QIODevice::WriteOnly)) {
                out.status = a::Status::IoError;
                out.message = file.errorString();
                return out;
            }
            qint64 copied = 0;
            QByteArray buf(1 << 20, Qt::Uninitialized);
            while (limit < 0 || copied < limit) {
                const qint64 n = dev->read(buf.data(), buf.size());
                if (n < 0) {
                    out.status = a::Status::WrongPassword; // a decrypt failure shows up as a read error
                    return out;
                }
                if (n == 0)
                    break;
                file.write(buf.constData(), n);
                copied += n;
            }
            if (!file.commit()) {
                out.status = a::Status::IoError;
                out.message = file.errorString();
                return out;
            }
            out.files.append(target);
        }
        // least recently used archives go once the cache is over its cap (this one stays)
        archivecache::touch(dir);
        archivecache::prune(archivecache::root(), archivecache::kDefaultCap, 0, {dir});
        return out;
    }));
}

bool ArchiveBrowser::contains(const QString &path) const
{
    return active() && (path == m_archive || path.startsWith(m_archive + u'/'));
}

bool ArchiveBrowser::isForced(const QString &file) const
{
    return d->forced.contains(file);
}

void ArchiveBrowser::openAsFolder(const QString &file)
{
    const QString path = QFileInfo(file).absoluteFilePath();
    d->forced.insert(path);
    emit navigateRequested(path);
}

void ArchiveBrowser::extractWhole(const QStringList &archives, const QString &target)
{
    if (!m_tasks)
        return;
    const ExtractTarget where = target == QLatin1String("here") ? ExtractTarget::Here : ExtractTarget::Subdir;
    QStringList seen;
    for (const QString &p : archives) {
        const QString file = contains(p) ? m_archive : p;
        if (seen.contains(file))
            continue;
        seen.append(file);
        ExtractRequest r{file, extractDestination(file, where), {}, {}, {}};
        if (file == m_archive) {
            r.password = m_password;
            r.encoding = m_encoding;
        }
        m_tasks->extract(r);
    }
}

void ArchiveBrowser::extractSelected(const QStringList &paths, const QString &destination)
{
    if (!m_tasks || !active() || destination.isEmpty())
        return;
    QStringList inner;
    for (const QString &p : paths)
        if (p.startsWith(m_archive + u'/'))
            inner.append(p.mid(m_archive.size() + 1));
    const QList<int> selection = m_index.selection(inner);
    if (selection.isEmpty())
        return; // nothing listed under these (still streaming): extracting "everything" instead would surprise
    m_tasks->extract(ExtractRequest{m_archive, destination, selection, m_password, m_encoding});
}

void ArchiveBrowser::askDestination(const QString &archive, const QStringList &paths)
{
    m_destinationFor = paths;
    emit chooseDestination(contains(archive) ? m_archive : archive, int(paths.size()));
}

void ArchiveBrowser::extractInto(const QString &archive, const QString &folder)
{
    const QString dest = folder.startsWith(QLatin1String("file:")) ? QUrl(folder).toLocalFile() : folder;
    const QStringList paths = std::exchange(m_destinationFor, {});
    if (!m_tasks || dest.isEmpty())
        return;
    if (!paths.isEmpty() && archive == m_archive) {
        extractSelected(paths, dest);
        return;
    }
    ExtractRequest r{archive, dest, {}, {}, {}};
    if (archive == m_archive) {
        r.password = m_password;
        r.encoding = m_encoding;
    }
    m_tasks->extract(r);
}

QString ArchiveBrowser::readText(const QString &file, int maxBytes)
{
    QFile f(file.startsWith(QLatin1String("file:")) ? QUrl(file).toLocalFile() : file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = f.read(maxBytes);
    QStringDecoder utf8(QStringDecoder::Utf8); // stateful: a character cut at maxBytes is held back, not an error
    QString text = utf8.decode(bytes);
    if (utf8.hasError()) {
        QStringDecoder local(QStringDecoder::System);
        text = local.decode(bytes);
    }
    return text;
}

void ArchiveBrowser::force(const QString &file)
{
    d->forced.insert(QFileInfo(file).absoluteFilePath());
}

} // namespace erabu
