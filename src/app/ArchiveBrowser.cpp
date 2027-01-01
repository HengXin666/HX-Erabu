#include "ArchiveBrowser.h"

#include "ArchiveCache.h"
#include "ArchiveTasks.h"
#include "NaturalSort.h"
#include "Trash.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QStringDecoder>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <functional>
#include <optional>

namespace erabu {

namespace a = archive;

struct ArchiveBrowser::Private
{
    a::Detection detection;
    std::unique_ptr<a::ListJob> list;
    std::unique_ptr<a::SniffJob> sniff;
    quint64 generation = 0;     // bumps when another archive opens: late results of the old one are dropped
    QSet<QString> forced;       // files the user asked to open as archives whatever their name says
    QSet<QString> nested;       // copies in the cache of archives that are in another one (Unchangeable::Nested)
    int fetchAttempt = 0;
    bool fetchTyped = false;    // m_password came from the prompt and is not verified yet
    zipedit::Stamp stamp;       // the file as it was listed: a change is refused when it differs
    // a change that puts items where something by their name is, asking about each (Arke run.rs:173-176, #1818:
    // Keep both, Replace or Skip, as a copy's)
    struct Clashing
    {
        QList<zipedit::Change> changes;
        QList<int> waiting;     // indices into changes still to ask about
        QString forAll;         // the answer for the rest, once given so
        std::function<void(const QList<zipedit::Change> &)> then;
    };
    std::optional<Clashing> clashing;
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

namespace {

// every pane's browser, oldest first
QList<ArchiveBrowser *> &browsers()
{
    static QList<ArchiveBrowser *> list;
    return list;
}

} // namespace

ArchiveBrowser::ArchiveBrowser(FolderModel *files, QObject *parent)
    : QObject(parent), m_files(files), d(std::make_unique<Private>())
{
    m_isArchive = [](const QString &path) { return a::guessFromName(QFileInfo(path).fileName()) != a::Format::Unknown; };
    // every pane's browser extracts through the one task list (a second pane's too); tests set their own
    m_tasks = ArchiveTasks::instance();
    browsers().append(this);
}

ArchiveBrowser::~ArchiveBrowser()
{
    browsers().removeAll(this);
}

QList<ArchiveBrowser *> ArchiveBrowser::all()
{
    return browsers();
}

QString ArchiveBrowser::folder() const
{
    return m_files ? m_files->folder() : QString();
}

ArchiveBrowser *ArchiveBrowser::forFolder(const QString &folder)
{
    const QString clean = QDir::cleanPath(folder);
    for (ArchiveBrowser *b : std::as_const(browsers()))
        if (b->contains(clean) && b->folder() == clean)
            return b;
    for (ArchiveBrowser *b : std::as_const(browsers()))
        if (b->contains(clean))
            return b;
    for (ArchiveBrowser *b : std::as_const(browsers()))
        if (b->folder() == clean)
            return b;
    return browsers().isEmpty() ? nullptr : browsers().constFirst();
}

ArchiveBrowser *ArchiveBrowser::holding(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
    for (ArchiveBrowser *b : std::as_const(browsers()))
        if (b->contains(clean))
            return b;
    return nullptr;
}

QString ArchiveBrowser::archiveName() const
{
    return QFileInfo(m_archive).fileName();
}

namespace {

// the password that opened each archive this run, by its path: asked once, kept until HX-Erabu quits
QHash<QString, QString> &sessionPasswords()
{
    static QHash<QString, QString> passwords;
    return passwords;
}

} // namespace

bool ArchiveBrowser::zip() const
{
    return active() && d->detection.format == a::Format::Zip;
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
    m_password = sessionPasswords().value(archive);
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
    connect(watch, &QFutureWatcher<a::Detection>::finished, this, [this, watch, gen, archive] {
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
        d->stamp = zipedit::Stamp::of(archive);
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
    sessionPasswords().insert(m_archive, password);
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

void ArchiveBrowser::withCopies(const QStringList &paths, std::function<void(const QStringList &)> then)
{
    QStringList inner;
    for (const QString &p : paths)
        if (active() && p.startsWith(m_archive + u'/') && !isFolder(p))
            inner.append(p.mid(m_archive.size() + 1));
    if (inner.isEmpty())
        return;
    m_copiesThen = std::move(then);
    fetch(inner, Purpose::Copies);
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
            sessionPasswords().remove(m_archive);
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
        // the first time this run: what the program gets is a copy (Arke packed.rs say_copies_stay_copies)
        static bool saidCopy = false;
        if (purpose != Purpose::Preview && !f.files.isEmpty() && !std::exchange(saidCopy, true))
            emit told(tr("打开的是副本，对它的更改不会保存到压缩文件中。"));
        if (purpose == Purpose::Copies) {
            if (auto then = std::exchange(m_copiesThen, {}))
                then(f.files);
            return;
        }
        for (qsizetype i = 0; i < f.files.size(); ++i) {
            if (purpose == Purpose::Preview)
                emit previewReady(m_archive + u'/' + names.at(i), f.files.at(i));
            else if (m_isArchive && m_entersHere && m_isArchive(f.files.at(i)) && m_entersHere(f.files.at(i))) {
                // an archive in this one: into its copy (packed.rs:88-90 `enter`), which can't be changed
                const QString copy = QFileInfo(f.files.at(i)).absoluteFilePath();
                d->nested.insert(copy);
                d->forced.insert(copy);
                emit navigateRequested(copy);
            } else if (m_open)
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

QVariantMap ArchiveBrowser::properties(const QStringList &paths) const
{
    QVariantMap m;
    if (!active() || paths.isEmpty())
        return m;
    QStringList inner;
    for (const QString &p : paths)
        if (contains(p))
            inner.append(p == m_archive ? QString() : p.mid(m_archive.size() + 1));
    if (inner.isEmpty())
        return m;
    static const QMimeDatabase db;
    const QLocale locale;
    const auto sizeText = [&locale](qint64 b) {
        return locale.formattedDataSize(b, 1, QLocale::DataSizeTraditionalFormat) + QStringLiteral(" (")
               + locale.toString(b) + tr(" 字节)");
    };
    const QString first = inner.constFirst();
    const bool single = inner.size() == 1;
    const bool dir = m_index.isDir(first);
    if (single) {
        const QString name = first.isEmpty() ? archiveName() : first.section(u'/', -1);
        m.insert(QStringLiteral("name"), name);
        const QMimeType t = first.isEmpty() ? db.mimeTypeForFile(m_archive)
                            : dir           ? db.mimeTypeForName(QStringLiteral("inode/directory"))
                                            : db.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
        m.insert(QStringLiteral("type"), t.comment() + QStringLiteral(" (") + t.name() + u')');
        m.insert(QStringLiteral("icon"), dir ? QStringLiteral("folder") : QStringLiteral("file"));
        if (!dir) {
            const a::Entry *e = m_index.file(first);
            if (e && e->crc32 != 0)
                m.insert(QStringLiteral("crc"), QStringLiteral("%1").arg(e->crc32, 8, 16, QLatin1Char('0')).toUpper());
        }
    } else {
        m.insert(QStringLiteral("name"), tr("%n 项", nullptr, int(inner.size())));
        m.insert(QStringLiteral("icon"), QStringLiteral("layers"));
    }
    const QString parent = first.contains(u'/') ? first.section(u'/', 0, -2) : QString();
    m.insert(QStringLiteral("location"), first.isEmpty() ? QFileInfo(m_archive).absolutePath()
                                                         : parent.isEmpty() ? m_archive : m_archive + u'/' + parent);
    const ArchiveIndex::Facts f = m_index.facts(inner);
    QString size = sizeText(f.size);
    if (f.files + f.dirs > 0 && (dir || !single))
        size += tr(" · %1 个文件, %2 个文件夹").arg(f.files).arg(f.dirs);
    m.insert(QStringLiteral("size"), size);
    if (f.packed >= 0)
        m.insert(QStringLiteral("packed"), sizeText(f.packed));
    if (f.savedPercent() >= 0)
        m.insert(QStringLiteral("ratio"), QString::number(f.savedPercent()) + u'%');
    if (f.modified.isValid())
        m.insert(QStringLiteral("modified"), QLocale().toString(f.modified.toLocalTime(), QLocale::ShortFormat));
    if (f.encrypted)
        m.insert(QStringLiteral("locked"), tr("需要密码"));
    // why nothing here can be changed, when it can't (Arke properties/archived.rs:135-137 props-fixed)
    if (!changeable() && !m_listing)
        m.insert(QStringLiteral("fixed"), fixedReason());
    return m;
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

void ArchiveBrowser::extractEachInto(const QStringList &archives, const QString &parent)
{
    if (!m_tasks || parent.isEmpty())
        return;
    for (const QString &p : archives) {
        const QString file = contains(p) ? m_archive : p;
        const QString base = archiveFolderName(QFileInfo(file).fileName());
        QString name = base;
        for (int n = 2; QFileInfo::exists(QDir(parent).filePath(name)) && n < 100000; ++n)
            name = QStringLiteral("%1 (%2)").arg(base).arg(n);
        ExtractRequest r{file, QDir(parent).filePath(name), {}, {}, {}};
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

// ---- changing the open zip

bool ArchiveBrowser::nested(const QString &archive) const
{
    return d->nested.contains(archive);
}

bool ArchiveBrowser::changeable() const
{
    return active() && !m_listing && d->detection.isArchive() && !nested(m_archive)
           && zipedit::of(d->detection) == zipedit::Unchangeable::None;
}

QString ArchiveBrowser::fixedReason() const
{
    if (!active() || !d->detection.isArchive())
        return {};
    if (nested(m_archive)) // Arke archive.rs Unchangeable::Nested
        return zipedit::reason(zipedit::Unchangeable::Nested);
    return zipedit::reason(zipedit::of(d->detection));
}

QString ArchiveBrowser::emptyText() const
{
    if (!active() || m_listing || !m_error.isEmpty() || m_headersEncrypted || !m_index.children(QString()).isEmpty())
        return {};
    return tr("这个压缩包是空的");
}

QString ArchiveBrowser::inner(const QString &path) const
{
    const QString clean = QDir::cleanPath(path);
    return clean == m_archive ? QString() : clean.mid(m_archive.size() + 1);
}

void ArchiveBrowser::changeZip(const QList<zipedit::Change> &changes, const QString &selectInFolder,
                               const QStringList &select, const QStringList &trashAfter, const QStringList &removeAfter)
{
    if (!active() || changes.isEmpty())
        return;
    if (!changeable()) {
        // the file changed behind the pane's back (its length no longer the listed one reads as something in front
        // of the zip): said as zipedit::change says it (Arke edit.rs), not as a zip that can't be changed
        const bool changedSince = !m_listing && d->stamp.size >= 0 && !(zipedit::Stamp::of(m_archive) == d->stamp);
        emit notice(m_listing      ? tr("压缩包还在读取, 稍后再改")
                    : changedSince ? tr("%1 在打开之后被更改过。请刷新后重试。").arg(archiveName())
                                   : fixedReason());
        return;
    }
    if (m_changing) {
        emit notice(tr("上一次更改还没写完"));
        return;
    }
    const quint64 gen = d->generation;
    const QString archive = m_archive;
    const zipedit::Stamp listed = d->stamp;
    const QString password = m_password;
    m_changing = true;
    m_status = tr("正在更改压缩文件…");
    emit stateChanged();
    auto *watch = new QFutureWatcher<zipedit::Summary>(this);
    connect(watch, &QFutureWatcher<zipedit::Summary>::finished, this,
            [this, watch, gen, archive, changes, selectInFolder, select, trashAfter, removeAfter] {
        watch->deleteLater();
        const zipedit::Summary r = watch->result();
        // what was only made to be put in (a new empty file, copies staged out of the zip) goes either way
        for (const QString &p : removeAfter)
            QFileInfo(p).isDir() ? void(QDir(p).removeRecursively()) : void(QFile::remove(p));
        // the originals of a move go once the new zip is in place (archive_ops.rs: "in both places, never in none")
        if (r.ok)
            for (const QString &p : trashAfter) {
                if (r.skipped.contains(p))
                    continue;
                // an item kept out (Clash::Skip) stays where it was, and so does a folder something of it stayed in
                QString to;
                for (const zipedit::Change &c : changes)
                    if (c.from == QDir::cleanPath(p))
                        to = c.to;
                const bool kept = std::any_of(r.kept.cbegin(), r.kept.cend(), [&to](const QString &k) {
                    return !to.isEmpty()
                           && (k.compare(to, Qt::CaseInsensitive) == 0 || k.startsWith(to + u'/', Qt::CaseInsensitive));
                });
                if (!kept)
                    Trash::move(p);
            }
        if (gen != d->generation)
            return;
        m_changing = false;
        m_status.clear();
        if (!r.ok) {
            emit stateChanged();
            if (!r.cancelled)
                emit notice(r.error);
            return;
        }
        if (!r.skipped.isEmpty())
            emit told(tr("跳过 %n 项：链接或无法读取", nullptr, int(r.skipped.size())));
        // the zip is another file now: list it again where the pane is
        d->stamp = zipedit::Stamp::of(archive);
        // the rewrite is a whole plain zip again, of another length: the detection's length follows it, or
        // zipedit::of would take the new size for something in front of the zip and refuse the next change
        if (d->detection.payload.offset == 0 && d->detection.payload.length >= 0)
            d->detection.payload.length = QFileInfo(archive).size();
        d->list.reset();
        startListing();
        emit stateChanged();
        emit zipChanged(selectInFolder, select);
    });
    watch->setFuture(QtConcurrent::run([archive, changes, listed, password] {
        return zipedit::change(archive, changes, listed, password);
    }));
}

void ArchiveBrowser::removeItems(const QStringList &paths)
{
    QList<zipedit::Change> changes;
    QStringList tops;
    for (const QString &p : paths)
        if (contains(p) && !inner(p).isEmpty())
            tops.append(inner(p));
    // one in a folder that goes, goes with it
    std::sort(tops.begin(), tops.end());
    QString last;
    for (const QString &t : std::as_const(tops)) {
        if (!last.isEmpty() && (t == last || t.startsWith(last + u'/')))
            continue;
        changes.append(zipedit::Change::remove(t));
        last = t;
    }
    changeZip(changes, folder(), {}, {});
}

void ArchiveBrowser::renameItem(const QString &path, const QString &newName)
{
    const QString name = newName.trimmed();
    const QString from = inner(path);
    if (!contains(path) || from.isEmpty() || name.isEmpty() || name == from.section(u'/', -1))
        return;
    if (name.contains(u'/') || name == QLatin1String(".") || name == QLatin1String("..")) {
        emit notice(tr("名称里不能有 “/”"));
        return;
    }
    const QString parent = from.contains(u'/') ? from.section(u'/', 0, -2) : QString();
    const QString to = parent.isEmpty() ? name : parent + u'/' + name;
    const auto taken = [this, &to] { return m_index.file(to) || m_index.isDir(to); };
    if (name.compare(from.section(u'/', -1), Qt::CaseInsensitive) != 0 && taken()) {
        emit notice(tr("%1 已存在").arg(name));
        return;
    }
    changeZip({zipedit::Change::move(from, to)}, folder(), {name}, {});
}

QString ArchiveBrowser::makeFolder(const QString &folderPath)
{
    if (!contains(folderPath))
        return {};
    const QString parent = inner(folderPath);
    const QString base = tr("新建文件夹");
    QString name = base;
    const auto at = [&parent](const QString &n) { return parent.isEmpty() ? n : parent + u'/' + n; };
    for (int n = 2; (m_index.file(at(name)) || m_index.isDir(at(name))) && n < 100000; ++n)
        name = QStringLiteral("%1 (%2)").arg(base).arg(n);
    changeZip({zipedit::Change::newFolder(at(name))}, folderPath, {name}, {});
    return name;
}

QString ArchiveBrowser::makeFile(const QString &folderPath)
{
    if (!contains(folderPath))
        return {};
    const QString parent = inner(folderPath);
    const auto at = [&parent](const QString &n) { return parent.isEmpty() ? n : parent + u'/' + n; };
    const QString stem = tr("新建文本文件");
    QString name = stem + QStringLiteral(".txt");
    for (int n = 2; (m_index.file(at(name)) || m_index.isDir(at(name))) && n < 100000; ++n)
        name = QStringLiteral("%1 (%2).txt").arg(stem).arg(n);
    // an empty file beside the cache's, put in as any other
    const QString empty = QDir(cacheDir()).filePath(QStringLiteral(".new-%1").arg(QDateTime::currentMSecsSinceEpoch()));
    QDir().mkpath(cacheDir());
    QFile f(empty);
    if (!f.open(QIODevice::WriteOnly)) {
        emit notice(tr("无法创建 %1").arg(name));
        return {};
    }
    f.close();
    changeZip({zipedit::Change::add(empty, at(name))}, folderPath, {name}, {}, {empty});
    return name;
}

void ArchiveBrowser::copyInside(const QStringList &paths, const QString &folderPath)
{
    if (!m_tasks || !contains(folderPath) || !changeable())
        return;
    const QString stage = QDir(cacheDir()).filePath(QStringLiteral("copy-%1").arg(QDateTime::currentMSecsSinceEpoch()));
    QDir().mkpath(stage);
    QStringList in;
    for (const QString &p : paths)
        if (contains(p) && !inner(p).isEmpty())
            in.append(inner(p));
    const QList<int> selection = m_index.selection(in);
    if (selection.isEmpty())
        return;
    const int row = m_tasks->extract(ExtractRequest{m_archive, stage, selection, m_password, m_encoding});
    const quint64 id = m_tasks->idAt(row);
    const QString archive = m_archive;
    auto *c = new QMetaObject::Connection;
    *c = connect(m_tasks, &ArchiveTasks::taskEnded, this,
                 [this, c, id, archive, stage, folderPath](quint64 ended, bool ok, const QStringList &written) {
        if (ended != id)
            return;
        disconnect(*c);
        delete c;
        if (!ok || m_archive != archive || written.isEmpty()) {
            QDir(stage).removeRecursively();
            return;
        }
        QStringList names;
        const QList<zipedit::Change> changes = addChanges(written, folderPath, &names);
        if (changes.isEmpty()) {
            QDir(stage).removeRecursively();
            return;
        }
        settleClashes(changes, [this, folderPath, stage](const QList<zipedit::Change> &settled) {
            changeZip(settled, folderPath, namesOf(settled), {}, {stage});
        });
        if (d->clashing) // asked about: the copies wait for the answer, and go with the change or with a cancel
            return;
    });
}

QList<zipedit::Change> ArchiveBrowser::addChanges(const QStringList &sources, const QString &folderPath, QStringList *names)
{
    const QString parent = inner(folderPath);
    QList<zipedit::Change> changes;
    for (const QString &src : sources) {
        const QString name = QFileInfo(QDir::cleanPath(src)).fileName();
        const QString to = parent.isEmpty() ? name : parent + u'/' + name;
        changes.append(zipedit::Change::add(QDir::cleanPath(src), to));
        names->append(name);
    }
    return changes;
}

bool ArchiveBrowser::taken(const QString &inner) const
{
    return m_index.file(inner) || m_index.isDir(inner);
}

void ArchiveBrowser::settleClashes(const QList<zipedit::Change> &changes,
                                   std::function<void(const QList<zipedit::Change> &)> then)
{
    Private::Clashing c{changes, {}, {}, std::move(then)};
    for (int i = 0; i < changes.size(); ++i)
        if (taken(changes.at(i).to) && changes.at(i).from != changes.at(i).to)
            c.waiting.append(i);
    if (c.waiting.isEmpty()) {
        c.then(changes);
        return;
    }
    d->clashing = std::move(c);
    askClash();
}

void ArchiveBrowser::askClash()
{
    auto &c = *d->clashing;
    while (!c.waiting.isEmpty() && !c.forAll.isEmpty()) {
        const int i = c.waiting.takeFirst();
        applyClash(i, c.forAll);
    }
    if (c.waiting.isEmpty()) {
        auto done = std::move(*d->clashing);
        d->clashing.reset();
        if (!done.changes.isEmpty())
            done.then(done.changes);
        return;
    }
    const zipedit::Change &ch = c.changes.at(c.waiting.constFirst());
    const QLocale locale;
    const auto when = [&locale](const QDateTime &t) { return t.isValid() ? locale.toString(t, QLocale::ShortFormat) : QString(); };
    QVariantMap m{{QStringLiteral("kind"), QStringLiteral("conflict")},
                  {QStringLiteral("archive"), archiveName()},
                  {QStringLiteral("name"), ch.to.section(u'/', -1)},
                  {QStringLiteral("target"), m_archive + u'/' + ch.to},
                  {QStringLiteral("inZip"), true}};
    if (const a::Entry *e = m_index.file(ch.to)) {
        m.insert(QStringLiteral("existingSize"), e->size >= 0 ? locale.formattedDataSize(e->size) : QString());
        m.insert(QStringLiteral("existingModified"), when(e->modified));
    } else {
        m.insert(QStringLiteral("existingSize"), tr("文件夹"));
    }
    if (ch.kind == zipedit::Change::Kind::Add) {
        const QFileInfo fi(ch.from);
        m.insert(QStringLiteral("incomingSize"), fi.isDir() ? tr("文件夹") : locale.formattedDataSize(fi.size()));
        m.insert(QStringLiteral("incomingModified"), when(fi.lastModified()));
    } else if (const a::Entry *e = m_index.file(ch.from)) {
        m.insert(QStringLiteral("incomingSize"), e->size >= 0 ? locale.formattedDataSize(e->size) : QString());
        m.insert(QStringLiteral("incomingModified"), when(e->modified));
    }
    m_prompt = m;
    emit promptChanged();
}

// one answer (ArchivePrompt's conflict card): skip / overwrite / keepBoth
void ArchiveBrowser::applyClash(int i, const QString &choice)
{
    zipedit::Change &ch = d->clashing->changes[i];
    if (choice == QLatin1String("overwrite")) {
        ch.clash = zipedit::Clash::Replace;
    } else if (choice == QLatin1String("keepBoth")) {
        // another name in the same folder, as a copy's "Keep both": "name (2).ext"
        const QString parent = ch.to.contains(u'/') ? ch.to.section(u'/', 0, -2) + u'/' : QString();
        const QString name = ch.to.section(u'/', -1);
        const bool folder = ch.kind == zipedit::Change::Kind::Add ? QFileInfo(ch.from).isDir() : m_index.isDir(ch.from);
        const qsizetype dot = folder ? -1 : name.lastIndexOf(u'.');
        const QString stem = dot > 0 ? name.left(dot) : name, ext = dot > 0 ? name.mid(dot) : QString();
        const auto used = [this, i](const QString &p) {
            if (taken(p))
                return true;
            const auto &all = d->clashing->changes;
            for (int k = 0; k < all.size(); ++k)
                if (k != i && all.at(k).to.compare(p, Qt::CaseInsensitive) == 0)
                    return true;
            return false;
        };
        for (int n = 2;; ++n) {
            const QString candidate = parent + QStringLiteral("%1 (%2)%3").arg(stem).arg(n).arg(ext);
            if (!used(candidate)) {
                ch.to = candidate;
                break;
            }
        }
        ch.clash = zipedit::Clash::Fail;
    } else {
        ch.clash = zipedit::Clash::Skip;
    }
}

void ArchiveBrowser::answerConflict(const QString &choice, bool forAll)
{
    if (!d->clashing || m_prompt.value(QStringLiteral("kind")).toString() != QLatin1String("conflict"))
        return;
    m_prompt.clear();
    emit promptChanged();
    auto &c = *d->clashing;
    if (choice.isEmpty() || choice == QLatin1String("cancel")) { // nothing is changed at all
        d->clashing.reset();
        return;
    }
    applyClash(c.waiting.takeFirst(), choice);
    if (forAll)
        c.forAll = choice;
    askClash();
}

void ArchiveBrowser::putIn(const QStringList &sources, const QString &folderPath, bool move)
{
    if (!contains(folderPath) || sources.isEmpty())
        return;
    QStringList names;
    const QList<zipedit::Change> changes = addChanges(sources, folderPath, &names);
    const QStringList trash = move ? sources : QStringList();
    settleClashes(changes, [this, folderPath, trash](const QList<zipedit::Change> &settled) {
        changeZip(settled, folderPath, namesOf(settled), trash);
    });
}

QStringList ArchiveBrowser::namesOf(const QList<zipedit::Change> &changes)
{
    QStringList names;
    for (const zipedit::Change &c : changes)
        names.append(c.to.section(u'/', -1));
    return names;
}

void ArchiveBrowser::moveInside(const QStringList &paths, const QString &folderPath)
{
    if (!contains(folderPath))
        return;
    const QString parent = inner(folderPath);
    QList<zipedit::Change> changes;
    for (const QString &p : paths) {
        const QString from = inner(p);
        if (!contains(p) || from.isEmpty())
            continue;
        const QString name = from.section(u'/', -1);
        const QString to = parent.isEmpty() ? name : parent + u'/' + name;
        if (to == from)
            continue;
        if (to.startsWith(from + u'/')) {
            emit notice(tr("无法把 %1 移到它自己里面").arg(name));
            return;
        }
        changes.append(zipedit::Change::move(from, to));
    }
    settleClashes(changes, [this, folderPath](const QList<zipedit::Change> &settled) {
        changeZip(settled, folderPath, namesOf(settled), {});
    });
}

void ArchiveBrowser::takeOut(const QStringList &paths, const QString &destination, bool move)
{
    if (!m_tasks || !active() || destination.isEmpty())
        return;
    QStringList mine;
    for (const QString &p : paths)
        if (contains(p) && !inner(p).isEmpty())
            mine.append(QDir::cleanPath(p));
    if (mine.isEmpty())
        return;
    const QList<int> selection = m_index.selection([this, &mine] {
        QStringList in;
        for (const QString &p : mine)
            in.append(inner(p));
        return in;
    }());
    if (selection.isEmpty())
        return;
    // what is taken out lands by its own name, as a copy does: the folder they are in stays behind
    ExtractRequest request{m_archive, destination, selection, m_password, m_encoding};
    QString parent = inner(mine.constFirst()).section(u'/', 0, -2);
    for (const QString &p : std::as_const(mine))
        if (inner(p).section(u'/', 0, -2) != parent)
            parent.clear();
    request.stripPrefix = parent;
    const int row = m_tasks->extract(request);
    if (!move || !changeable())
        return;
    // a move takes them out of the zip once they are complete outside of it (archive_ops.rs)
    const QString archive = m_archive;
    const quint64 id = m_tasks->idAt(row);
    auto *c = new QMetaObject::Connection;
    *c = connect(m_tasks, &ArchiveTasks::taskEnded, this, [this, c, id, archive, mine](quint64 ended, bool ok) {
        if (ended != id)
            return;
        disconnect(*c);
        delete c;
        if (ok && m_archive == archive)
            removeItems(mine);
    });
}

} // namespace erabu
