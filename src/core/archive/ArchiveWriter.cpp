// ArchiveWriter: walk the sources once, write the archive into a hidden folder beside the output (libarchive in
// process, or 7zz as a child process reading the password on stdin), then rename it into place.
#include "ArchiveWriter.h"

#include "Internal.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QMetaObject>
#include <QMutex>
#include <QPointer>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QThreadPool>
#include <QWaitCondition>

#include <archive.h>
#include <archive_entry.h>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace erabu::archive {

using namespace detail;

// ---- the format table ------------------------------------------------------------------------------------------

const QList<WriteFormatInfo> &writeFormats()
{
    static const QList<WriteFormatInfo> table = {
        {WriteFormat::Zip, QStringLiteral("zip"), QStringLiteral(".zip"), true, false, false},
        {WriteFormat::SevenZip, QStringLiteral("7z"), QStringLiteral(".7z"), true, true, true},
        {WriteFormat::TarZst, QStringLiteral("tar.zst"), QStringLiteral(".tar.zst"), false, false, false},
        {WriteFormat::TarGz, QStringLiteral("tar.gz"), QStringLiteral(".tar.gz"), false, false, false},
    };
    return table;
}

const WriteFormatInfo &writeFormatInfo(WriteFormat f)
{
    for (const WriteFormatInfo &i : writeFormats())
        if (i.format == f)
            return i;
    return writeFormats().constFirst();
}

std::optional<WriteFormat> writeFormatFromId(const QString &id)
{
    const QString s = id.trimmed().toLower();
    for (const WriteFormatInfo &i : writeFormats())
        if (i.id == s)
            return i.format;
    if (s == QLatin1String("tzst") || s == QLatin1String("zst"))
        return WriteFormat::TarZst;
    if (s == QLatin1String("tgz") || s == QLatin1String("gz"))
        return WriteFormat::TarGz;
    if (s == QLatin1String("7zip"))
        return WriteFormat::SevenZip;
    return std::nullopt;
}

std::optional<WriteFormat> writeFormatForPath(const QString &path)
{
    const QString n = QFileInfo(path).fileName().toLower();
    if (n.endsWith(QLatin1String(".tzst")))
        return WriteFormat::TarZst;
    if (n.endsWith(QLatin1String(".tgz")))
        return WriteFormat::TarGz;
    for (const WriteFormatInfo &i : writeFormats())
        if (n.endsWith(i.suffix) && n.size() > i.suffix.size())
            return i.format;
    return std::nullopt;
}

QString withSuffix(const QString &name, WriteFormat f)
{
    const QString &suffix = writeFormatInfo(f).suffix;
    return name.endsWith(suffix, Qt::CaseInsensitive) ? name : name + suffix;
}

QString suggestedBaseName(const QStringList &sources)
{
    if (sources.size() == 1) {
        const QFileInfo fi(QDir::cleanPath(sources.constFirst()));
        if (fi.isDir() && !fi.isSymLink())
            return fi.fileName().isEmpty() ? QStringLiteral("归档") : fi.fileName();
        QString n = fi.fileName();
        static const QRegularExpression ext(QStringLiteral("(\\.tar)?\\.[^.]{1,8}$"));
        const QString stripped = QString(n).remove(ext);
        return stripped.isEmpty() ? n : stripped;
    }
    const QString parent = sources.isEmpty() ? QString() : QFileInfo(QDir::cleanPath(sources.constFirst())).absoluteDir().dirName();
    return parent.isEmpty() ? QStringLiteral("归档") : parent;
}

QString freeName(const QString &path)
{
    const QFileInfo fi(path);
    const QString dir = fi.absolutePath();
    QString name = fi.fileName();
    // keep a double extension whole: "a.tar.gz" -> "a (2).tar.gz"
    static const QRegularExpression ext(QStringLiteral("((\\.tar)?\\.[^.]{1,8})$"));
    const auto m = ext.match(name);
    const QString suffix = m.hasMatch() && m.capturedStart(1) > 0 ? m.captured(1) : QString();
    const QString stem = name.left(name.size() - suffix.size());
    for (int i = 2;; ++i) {
        const QString candidate = dir + QLatin1Char('/') + stem + QStringLiteral(" (%1)").arg(i) + suffix;
        struct stat st {};
        if (::lstat(QFile::encodeName(candidate).constData(), &st) != 0)
            return candidate;
    }
}

namespace {

// ---- the sources -------------------------------------------------------------------------------------------------

struct Item {
    enum Kind { File, Dir, Link } kind = File;
    QString path;      // on disk
    QString name;      // in the archive, '/'-separated
    qint64 size = 0;   // File only
};

struct Walk {
    QList<Item> items;
    qint64 bytes = 0;
    int files = 0;
    QString error;
    QString skip; // the output itself, when it lies inside a source
};

bool walkOne(const QString &path, const QString &name, Walk &w, Control *control)
{
    if (control && control->isCancelled())
        return false;
    if (path == w.skip)
        return true;
    struct stat st {};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) {
        w.error = QStringLiteral("找不到: %1").arg(path);
        return false;
    }
    Item it;
    it.path = path;
    it.name = name;
    if (S_ISLNK(st.st_mode)) {
        it.kind = Item::Link;
    } else if (S_ISDIR(st.st_mode)) {
        it.kind = Item::Dir;
        w.items.append(it);
        QDir dir(path);
        const QStringList children = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                                                   QDir::Name);
        if (children.isEmpty() && !dir.isReadable()) {
            w.error = QStringLiteral("读不了文件夹: %1").arg(path);
            return false;
        }
        for (const QString &c : children)
            if (!walkOne(path + QLatin1Char('/') + c, name + QLatin1Char('/') + c, w, control))
                return false;
        return true;
    } else if (S_ISREG(st.st_mode)) {
        it.size = st.st_size;
        w.bytes += st.st_size;
    } else {
        return true; // sockets, fifos, devices: not archive material
    }
    ++w.files;
    w.items.append(it);
    return true;
}

Walk walkSources(const QStringList &sources, const QString &output, Control *control)
{
    Walk w;
    w.skip = QFileInfo(output).absoluteFilePath();
    for (const QString &s : sources) {
        const QString abs = QDir::cleanPath(QFileInfo(s).absoluteFilePath());
        const QString name = QFileInfo(abs).fileName();
        if (name.isEmpty()) {
            w.error = QStringLiteral("不能压缩根目录: %1").arg(s);
            return w;
        }
        if (!walkOne(abs, name, w, control))
            return w;
    }
    return w;
}

Result fail(Status s, const QString &message)
{
    Result r;
    r.status = s;
    r.message = message;
    return r;
}

// ---- libarchive: zip, tar.zst, tar.gz ----------------------------------------------------------------------------

struct Writer {
    struct archive *a = archive_write_new();
    ~Writer() { archive_write_free(a); }
    Status error(const QString &what, QString *message) const
    {
        const int e = archive_errno(a);
        const char *s = archive_error_string(a);
        *message = what + (s ? QStringLiteral(": ") + QString::fromUtf8(s) : QString());
        return e == ENOSPC || e == EDQUOT ? Status::NoSpace : Status::IoError;
    }
};

enum class LaOutcome { Done, NoAes };

Result writeLibarchive(const CompressOptions &opt, const Walk &w, const QString &file, const ProgressSink &progress,
                       Control *control, LaOutcome *outcome)
{
    *outcome = LaOutcome::Done;
    Writer wr;
    struct archive *a = wr.a;
    const QString password = opt.password.value_or(QString());
    const QByteArray level = QByteArray::number(opt.level);
    switch (opt.format) {
    case WriteFormat::Zip:
        archive_write_set_format_zip(a);
        archive_write_set_format_option(a, "zip", "hdrcharset", "UTF-8");
        if (opt.level == 0)
            archive_write_set_format_option(a, "zip", "compression", "store");
        else if (opt.level > 0)
            archive_write_set_format_option(a, "zip", "compression-level", level.constData());
        if (!password.isEmpty()) {
            if (archive_write_set_format_option(a, "zip", "encryption", "aes256") != ARCHIVE_OK) {
                *outcome = LaOutcome::NoAes;
                return {};
            }
            archive_write_set_passphrase(a, password.toUtf8().constData());
        }
        break;
    case WriteFormat::TarZst:
    case WriteFormat::TarGz:
        archive_write_set_format_pax_restricted(a);
        if (opt.format == WriteFormat::TarZst) {
            archive_write_add_filter_zstd(a);
            if (opt.level >= 0)
                archive_write_set_filter_option(a, "zstd", "compression-level", QByteArray::number(std::max(1, opt.level * 2)).constData());
        } else {
            archive_write_add_filter_gzip(a);
            if (opt.level >= 0)
                archive_write_set_filter_option(a, "gzip", "compression-level", level.constData());
        }
        break;
    case WriteFormat::SevenZip:
        return fail(Status::Unsupported, QStringLiteral("7z 由 7zz 写"));
    }
    Result r;
    if (archive_write_open_filename(a, QFile::encodeName(file).constData()) != ARCHIVE_OK) {
        r.status = wr.error(QStringLiteral("写不了压缩包"), &r.message);
        return r;
    }
    Progress pr;
    pr.totalBytes = w.bytes;
    pr.totalFiles = w.files;
    QByteArray buf(1 << 20, Qt::Uninitialized);
    for (const Item &it : w.items) {
        if (control && !control->checkpoint())
            return fail(Status::Cancelled, QStringLiteral("已取消"));
        struct stat st {};
        if (::lstat(QFile::encodeName(it.path).constData(), &st) != 0)
            return fail(Status::IoError, QStringLiteral("找不到: %1").arg(it.path));
        archive_entry *e = archive_entry_new();
        const auto freeEntry = qScopeGuard([e] { archive_entry_free(e); });
        archive_entry_copy_stat(e, &st);
        archive_entry_set_pathname_utf8(e, it.name.toUtf8().constData());
        if (it.kind == Item::Link) {
            QByteArray target(PATH_MAX, Qt::Uninitialized);
            const ssize_t n = ::readlink(QFile::encodeName(it.path).constData(), target.data(), size_t(target.size()));
            if (n < 0)
                return fail(Status::IoError, QStringLiteral("读不了链接: %1").arg(it.path));
            target.truncate(n);
            archive_entry_set_symlink_utf8(e, QFile::decodeName(target).toUtf8().constData());
            archive_entry_set_size(e, 0);
        } else if (it.kind == Item::Dir) {
            archive_entry_set_size(e, 0);
        }
        QFile in(it.path);
        if (it.kind == Item::File && !in.open(QIODevice::ReadOnly))
            return fail(Status::IoError, QStringLiteral("读不了: %1 (%2)").arg(it.path, in.errorString()));
        if (archive_write_header(a, e) < ARCHIVE_WARN) {
            r.status = wr.error(QStringLiteral("写不了 %1").arg(it.name), &r.message);
            return r;
        }
        pr.current = it.name;
        if (it.kind == Item::File) {
            qint64 left = it.size;
            while (left > 0) {
                if (control && !control->checkpoint())
                    return fail(Status::Cancelled, QStringLiteral("已取消"));
                const qint64 n = in.read(buf.data(), std::min<qint64>(buf.size(), left));
                if (n <= 0)
                    return fail(Status::IoError, QStringLiteral("读不了: %1 (%2)").arg(it.path, in.errorString()));
                if (archive_write_data(a, buf.constData(), size_t(n)) < 0) {
                    r.status = wr.error(QStringLiteral("写不了 %1").arg(it.name), &r.message);
                    return r;
                }
                left -= n;
                pr.doneBytes += n;
                if (progress)
                    progress(pr);
            }
            ++pr.doneFiles;
        }
        if (archive_write_finish_entry(a) < ARCHIVE_WARN) {
            r.status = wr.error(QStringLiteral("写不了 %1").arg(it.name), &r.message);
            return r;
        }
        if (progress)
            progress(pr);
    }
    if (archive_write_close(a) != ARCHIVE_OK) {
        r.status = wr.error(QStringLiteral("写不完压缩包"), &r.message);
        return r;
    }
    return r;
}

// ---- 7zz: 7z, and zip with AES when libarchive has none ----------------------------------------------------------

Result writeSevenZip(const CompressOptions &opt, const Walk &w, const QString &file, WriteFormat format,
                     const ProgressSink &progress, Control *control)
{
    const QString bin = sz::binary();
    if (bin.isEmpty())
        return fail(Status::Unsupported, QStringLiteral("没有 7zz, 不能写 7z"));
    QTemporaryFile list;
    if (!list.open())
        return fail(Status::IoError, QStringLiteral("写不了临时文件"));
    for (const QString &s : opt.sources)
        list.write(QDir::cleanPath(QFileInfo(s).absoluteFilePath()).toUtf8() + '\n');
    list.flush();
    const QString password = opt.password.value_or(QString());
    QStringList args{QStringLiteral("a"), QStringLiteral("-bsp1"), QStringLiteral("-bb0"), QStringLiteral("-y"),
                     QStringLiteral("-sccUTF-8"), QStringLiteral("-scsUTF-8"), QStringLiteral("-snl"),
                     QStringLiteral("-xr!.hx-erabu-part-*")};
    if (format == WriteFormat::SevenZip) {
        args << QStringLiteral("-t7z");
        if (opt.encryptNames && !password.isEmpty())
            args << QStringLiteral("-mhe=on");
    } else {
        args << QStringLiteral("-tzip") << QStringLiteral("-mcu=on");
        if (!password.isEmpty())
            args << QStringLiteral("-mem=AES256");
    }
    if (opt.level >= 0)
        args << QStringLiteral("-mx=%1").arg(std::clamp(opt.level, 0, 9));
    if (!password.isEmpty())
        args << QStringLiteral("-p"); // no value: 7zz asks "Enter password:" and reads it from stdin
    // no "--": 7zz would take the list file literally after it. Both paths are absolute, so neither reads as a switch
    args << file << QStringLiteral("@") + list.fileName();

    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    p.setProcessEnvironment(env);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(bin, args);
    if (!p.waitForStarted(10000))
        return fail(Status::Unsupported, QStringLiteral("7zz 启动不了"));
    if (!password.isEmpty())
        p.write(password.toUtf8() + '\n');
    p.closeWriteChannel();

    static const QRegularExpression pct(QStringLiteral("^\\s*(\\d+)%(?:\\s+(\\d+))?(?:\\s+[+U=-]\\s+(.*))?"));
    Progress pr;
    pr.totalBytes = w.bytes;
    pr.totalFiles = w.files;
    QString output;
    QByteArray pending;
    bool cancelled = false;
    while (true) {
        if (control && control->isCancelled()) {
            p.kill();
            p.waitForFinished(5000);
            cancelled = true;
            break;
        }
        if (control && control->isPaused()) {
            ::kill(pid_t(p.processId()), SIGSTOP);
            control->checkpoint();
            ::kill(pid_t(p.processId()), SIGCONT);
            continue;
        }
        const bool more = p.waitForReadyRead(200) || p.bytesAvailable() > 0;
        pending += p.readAll();
        // 7zz redraws its progress line with backspaces (to a pipe too), so \b ends a line like \n and \r do
        while (true) {
            qsizetype nl = -1;
            for (qsizetype i = 0; i < pending.size(); ++i) {
                const char c = pending.at(i);
                if (c == '\n' || c == '\r' || c == '\b') {
                    nl = i;
                    break;
                }
            }
            if (nl < 0)
                break;
            const QByteArray line = pending.left(nl);
            pending.remove(0, nl + 1);
            if (line.trimmed().isEmpty())
                continue;
            const QString s = QString::fromUtf8(line);
            if (output.size() < 64 * 1024)
                output += s + QLatin1Char('\n');
            const auto m = pct.match(s);
            if (m.hasMatch()) {
                pr.doneBytes = w.bytes * m.captured(1).toInt() / 100;
                if (!m.captured(2).isEmpty())
                    pr.doneFiles = m.captured(2).toInt();
                if (!m.captured(3).isEmpty())
                    pr.current = m.captured(3).trimmed();
                if (progress)
                    progress(pr);
            }
        }
        if (!more && p.state() == QProcess::NotRunning)
            break;
    }
    if (cancelled)
        return fail(Status::Cancelled, QStringLiteral("已取消"));
    p.waitForFinished(-1);
    output += QString::fromUtf8(pending);
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
        pr.doneBytes = w.bytes;
        pr.doneFiles = w.files;
        if (progress)
            progress(pr);
        return {};
    }
    QStringList lines;
    for (const QString &l : output.split(QLatin1Char('\n')))
        if (l.contains(QLatin1String("ERROR")) || l.contains(QLatin1String("WARNING")) || l.contains(QLatin1String("errno")))
            lines.append(l.trimmed());
    const QString message = QStringLiteral("7zz: ") + lines.mid(0, 5).join(QLatin1String("; "));
    if (output.contains(QLatin1String("No space left"), Qt::CaseInsensitive) || output.contains(QLatin1String("not enough space"), Qt::CaseInsensitive))
        return fail(Status::NoSpace, message);
    // exit 1 = warnings (a file it could not read): the archive would be missing something, so it is not kept
    return fail(p.exitCode() == 1 ? Status::IoError : Status::Corrupt, message);
}

// ---- putting it in place -----------------------------------------------------------------------------------------

bool renameNoReplace(const QString &from, const QString &to, int *err)
{
    const QByteArray f = QFile::encodeName(from), t = QFile::encodeName(to);
    if (::renameat2(AT_FDCWD, f.constData(), AT_FDCWD, t.constData(), RENAME_NOREPLACE) == 0)
        return true;
    *err = errno;
    if (errno != EINVAL && errno != ENOSYS)
        return false;
    // a filesystem without RENAME_NOREPLACE: link() refuses an existing name too
    if (::link(f.constData(), t.constData()) == 0) {
        ::unlink(f.constData());
        return true;
    }
    *err = errno;
    return false;
}

Result commit(const QString &tmp, const QString &output, ConflictPolicy policy)
{
    Result r;
    QString target = output;
    if (policy == ConflictPolicy::Overwrite) {
        if (::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(target).constData()) != 0)
            return fail(Status::IoError, QStringLiteral("放不到 %1: %2").arg(target, QString::fromLocal8Bit(strerror(errno))));
    } else {
        for (int tries = 0;; ++tries) {
            int err = 0;
            if (renameNoReplace(tmp, target, &err))
                break;
            if (err != EEXIST || tries > 1000)
                return fail(Status::IoError, QStringLiteral("放不到 %1: %2").arg(target, QString::fromLocal8Bit(strerror(err))));
            target = freeName(output);
        }
    }
    r.written = {target};
    return r;
}

} // namespace

Result compress(const CompressOptions &opt, const ProgressSink &progress, Control *control)
{
    const WriteFormatInfo &info = writeFormatInfo(opt.format);
    const bool encrypted = opt.password && !opt.password->isEmpty();
    if (encrypted && !info.password)
        return fail(Status::Unsupported, QStringLiteral("%1 不能加密, 要密码请选 zip 或 7z").arg(info.id));
    if (opt.encryptNames && !info.encryptNames)
        return fail(Status::Unsupported, QStringLiteral("只有 7z 能加密文件名"));
    if (opt.encryptNames && !encrypted)
        return fail(Status::Unsupported, QStringLiteral("加密文件名需要密码"));
    if (opt.sources.isEmpty())
        return fail(Status::IoError, QStringLiteral("没有要压缩的文件"));
    if (opt.output.isEmpty())
        return fail(Status::IoError, QStringLiteral("没有给压缩包的名字"));
    const QString output = QFileInfo(opt.output).absoluteFilePath();
    const QFileInfo outInfo(output);
    if (outInfo.isDir())
        return fail(Status::IoError, QStringLiteral("%1 是个文件夹").arg(output));
    if (!QDir().mkpath(outInfo.absolutePath()))
        return fail(Status::IoError, QStringLiteral("建不了文件夹 %1").arg(outInfo.absolutePath()));

    // an existing output is decided before any work
    ConflictPolicy policy = opt.conflicts;
    if (outInfo.exists() || outInfo.isSymLink()) {
        if (policy == ConflictPolicy::Ask) {
            Conflict c;
            c.target = output;
            c.existingSize = outInfo.size();
            c.existingModified = outInfo.lastModified();
            switch (opt.resolve ? opt.resolve(c) : ConflictAnswer::KeepBoth) {
            case ConflictAnswer::Overwrite:
            case ConflictAnswer::OverwriteAll: policy = ConflictPolicy::Overwrite; break;
            case ConflictAnswer::Skip:
            case ConflictAnswer::SkipAll: policy = ConflictPolicy::Skip; break;
            case ConflictAnswer::Cancel: return fail(Status::Cancelled, QStringLiteral("已取消"));
            default: policy = ConflictPolicy::KeepBoth;
            }
        }
        if (policy == ConflictPolicy::Skip) {
            Result r;
            r.message = QStringLiteral("%1 已经存在, 跳过").arg(outInfo.fileName());
            return r;
        }
    }
    if (policy == ConflictPolicy::Ask)
        policy = ConflictPolicy::KeepBoth; // appeared while writing: never replace what nobody agreed to replace

    const Walk w = walkSources(opt.sources, output, control);
    if (control && control->isCancelled())
        return fail(Status::Cancelled, QStringLiteral("已取消"));
    if (!w.error.isEmpty())
        return fail(Status::IoError, w.error);

    // the hidden folder beside the output: same filesystem, so the last step is one rename
    QTemporaryDir staging(outInfo.absolutePath() + QStringLiteral("/.hx-erabu-part-XXXXXX"));
    if (!staging.isValid())
        return fail(Status::IoError, QStringLiteral("%1 里写不了: %2").arg(outInfo.absolutePath(), staging.errorString()));
    const QString tmp = staging.filePath(outInfo.fileName());

    Result r;
    if (info.needs7zz) {
        r = writeSevenZip(opt, w, tmp, opt.format, progress, control);
    } else {
        LaOutcome outcome;
        r = writeLibarchive(opt, w, tmp, progress, control, &outcome);
        if (outcome == LaOutcome::NoAes) {
            QFile::remove(tmp);
            r = writeSevenZip(opt, w, tmp, opt.format, progress, control);
        }
    }
    if (control && control->isCancelled())
        return fail(Status::Cancelled, QStringLiteral("已取消"));
    if (!r.ok())
        return r; // staging (and the partial archive in it) goes with it
    return commit(tmp, output, policy);
}

// ---- CompressJob -------------------------------------------------------------------------------------------------

struct CompressJob::Private {
    CompressOptions opt;
    Control control;
    QMutex mutex;
    QWaitCondition cond;
    std::optional<ConflictAnswer> answer;
    QSemaphore finished{0};
    bool started = false;
};

CompressJob::CompressJob(CompressOptions opt, QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    static const bool registered = [] {
        qRegisterMetaType<Result>();
        qRegisterMetaType<Progress>();
        return true;
    }();
    Q_UNUSED(registered);
    d->opt = std::move(opt);
}

CompressJob::~CompressJob()
{
    d->control.cancel();
    if (d->started)
        d->finished.acquire();
}

void CompressJob::start()
{
    if (d->started)
        return;
    d->started = true;
    Private *p = d.get();
    QPointer<CompressJob> self(this);
    auto post = [self](auto fn) { QMetaObject::invokeMethod(self.data(), std::move(fn), Qt::QueuedConnection); };
    CompressOptions opt = p->opt;
    if (opt.conflicts == ConflictPolicy::Ask)
        opt.resolve = [p, self, post](const Conflict &c) {
            const QString target = c.target;
            post([self, target] { if (self) Q_EMIT self->conflict(target); });
            QMutexLocker lock(&p->mutex);
            while (!p->answer && !p->control.isCancelled())
                p->cond.wait(&p->mutex, 100);
            const ConflictAnswer a = p->control.isCancelled() ? ConflictAnswer::Cancel : *p->answer;
            p->answer.reset();
            return a;
        };
    QThreadPool::globalInstance()->start([p, self, opt, post] {
        QElapsedTimer throttle;
        throttle.start();
        const Result r = compress(opt, [&](const Progress &pr) {
            if (throttle.elapsed() < 100)
                return;
            throttle.restart();
            post([self, pr] { if (self) Q_EMIT self->progress(pr); });
        }, &p->control);
        post([self, r] { if (self) Q_EMIT self->finished(r); });
        p->finished.release();
    });
}

void CompressJob::pause() { d->control.pause(); }
void CompressJob::resume() { d->control.resume(); }
void CompressJob::cancel() { d->control.cancel(); }
bool CompressJob::isPaused() const { return d->control.isPaused(); }

void CompressJob::answerConflict(ConflictAnswer answer)
{
    QMutexLocker lock(&d->mutex);
    d->answer = answer;
    d->cond.wakeAll();
}

} // namespace erabu::archive
