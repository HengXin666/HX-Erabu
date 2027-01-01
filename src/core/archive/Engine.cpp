// list() / extract() / openEntry(): routing between libarchive and 7zz, the password flow (sniff the vault, then
// ask), name decoding, and the extract pipeline: pre-list → safety checks (unsafe paths, space, bomb ratio) →
// backend into a private staging dir inside the destination → commit (conflict policy, links that stay inside) →
// nested archives ("一路解到底").
#include "Internal.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QThread>

#include <sys/stat.h>
#include <unistd.h>

namespace erabu::archive {
using namespace detail;

namespace detail {

QString safeRelative(const QString &path)
{
    QString p = path;
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (p.startsWith(QLatin1Char('/')) || (p.size() > 1 && p.at(1) == QLatin1Char(':')))
        return {};
    QStringList out;
    qsizetype bytes = 0;
    for (const QString &part : p.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (part == QLatin1String("."))
            continue;
        if (part == QLatin1String(".."))
            return {};
        const qsizetype n = QFile::encodeName(part).size();
        if (n > 255)
            return {};
        bytes += n + 1;
        out.append(part);
    }
    if (bytes > 4000)
        return {};
    return out.join(QLatin1Char('/'));
}

SniffResult sniffWithProgress(const Detection &d, const QList<Candidate> &cands, Control *control, int threads,
                              const std::function<void(int, int)> &onProgress);
} // namespace detail

void Control::resume()
{
    paused_.store(false);
}

bool Control::checkpoint()
{
    while (paused_.load() && !cancelled_.load())
        QThread::msleep(50);
    return !cancelled_.load();
}

QString decodeName(const QByteArray &raw, const QByteArray &encoding)
{
    return decode(raw, encoding);
}

QString sevenZipPath()
{
    return sz::binary();
}

namespace {

QString carveDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/hx-erabu/carve");
}

bool storesBytes(Format f)
{
    return f == Format::Zip || f == Format::Tar || f == Format::Cpio || f == Format::Lzh || f == Format::Ar || f == Format::Rar4
           || f == Format::Gzip || f == Format::Bzip2 || f == Format::Xz || f == Format::Zstd || f == Format::Iso;
}

// 7zz for what libarchive cannot do or does worse: encrypted 7z/RAR, RAR at all (when 7zz is there), volume sets
bool preferSevenZip(const Detection &d, const Probe &p)
{
    if (!la::canRead(d))
        return true;
    if (sz::binary().isEmpty())
        return false;
    if (d.format == Format::Rar4 || d.format == Format::Rar5)
        return true;
    if (d.format == Format::SevenZip && p.enc.any())
        return true;
    return false;
}

struct SzFile {
    QString path;
    bool temp = false;
    ~SzFile()
    {
        if (temp)
            dropMaterialized(path);
    }
};

std::unique_ptr<SzFile> szFile(const Detection &d, const QString &dir, Control *control)
{
    auto f = std::make_unique<SzFile>();
    if (needsMaterialize(d)) {
        f->path = materialize(d, dir, control);
        f->temp = true;
    } else {
        f->path = openPath(d);
    }
    return f;
}

// Formats that are one compressed stream: listing them decompresses everything, so extract reads them once
bool streamOnly(Format f)
{
    return f == Format::Gzip || f == Format::Bzip2 || f == Format::Xz || f == Format::Zstd || f == Format::Lzip || f == Format::Lz4;
}

struct Password {
    Status status = Status::Ok;
    QString password;
    QString source;
};

QString summary(const QList<Candidate> &cands)
{
    QMap<QString, int> by;
    for (const Candidate &c : cands)
        ++by[c.reason];
    QStringList out;
    for (auto it = by.cbegin(); it != by.cend(); ++it)
        out.append(QStringLiteral("%1 (%2)").arg(it.key()).arg(it.value()));
    return out.join(QLatin1String(", "));
}

Password ensurePassword(const Detection &d, const OpenOptions &opt, const Probe &p, Control *control)
{
    Password out;
    PasswordVault &vault = PasswordVault::instance();
    QStringList typed;
    if (opt.password && !opt.password->isEmpty())
        typed.append(*opt.password);
    QList<Candidate> cands;
    if (opt.sniff)
        cands = vault.candidates(d, opt.comment, typed);
    else
        for (const QString &t : typed)
            cands.append({t, QStringLiteral("用户输入")});
    if (!cands.isEmpty()) {
        const SniffResult s = sniff(d, cands, control);
        if (s.status == Status::Ok) {
            out.password = s.password;
            out.source = s.reason;
            if (opt.remember && !s.password.isEmpty())
                vault.recordSuccess(s.password, d);
            return out;
        }
        if (s.status == Status::Cancelled || s.status == Status::Unsupported || s.status == Status::IoError) {
            out.status = s.status;
            return out;
        }
    }
    if (!opt.askPassword) {
        out.status = typed.isEmpty() ? Status::NeedPassword : Status::WrongPassword;
        return out;
    }
    PasswordPrompt prompt;
    prompt.archive = QFileInfo(d.path).fileName();
    prompt.headersEncrypted = p.enc.headers;
    if (!cands.isEmpty())
        prompt.triedSources = {summary(cands)};
    for (int attempt = 0;; ++attempt) {
        if (control && control->isCancelled()) {
            out.status = Status::Cancelled;
            return out;
        }
        prompt.attempt = attempt;
        const std::optional<QString> answer = opt.askPassword(prompt);
        if (!answer) {
            out.status = Status::NeedPassword;
            return out;
        }
        const SniffResult s = sniff(d, {{*answer, QStringLiteral("用户输入")}}, control, 1);
        if (s.status == Status::Ok) {
            out.password = *answer;
            out.source = QStringLiteral("用户输入");
            if (opt.remember && vault.enabled())
                vault.recordSuccess(*answer, d);
            return out;
        }
        if (s.status == Status::Cancelled) {
            out.status = s.status;
            return out;
        }
    }
}

// list without the password flow; decoding with a guessed encoding when names are bytes
Result rawList(const Detection &d, const QString &password, const QByteArray &encoding, bool useSevenZip,
               const EntrySink &sink, Control *control)
{
    Result res;
    const bool guess = encoding.isEmpty() && storesBytes(d.format);
    QByteArray enc = encoding;
    QList<Entry> batch;
    bool decided = !guess;
    bool stopped = false;
    auto emitBatch = [&] {
        if (batch.isEmpty() || stopped)
            return;
        if (!sink(batch))
            stopped = true;
        batch.clear();
    };
    auto decideAndFlush = [&] {
        QList<QByteArray> raws;
        for (const Entry &e : batch)
            if (!e.rawPath.isEmpty())
                raws.append(e.rawPath);
        enc = guessEncoding(raws);
        for (Entry &e : batch)
            if (!e.rawPath.isEmpty())
                e.path = decode(e.rawPath, enc);
        decided = true;
    };
    auto onEntry = [&](Entry &&e) {
        if (decided && !e.rawPath.isEmpty())
            e.path = decode(e.rawPath, enc);
        e.isArchive = !e.isDir && guessFromName(e.path) != Format::Unknown;
        batch.append(std::move(e));
        if (!decided && batch.size() >= 512)
            decideAndFlush();
        if (decided && batch.size() >= 256)
            emitBatch();
        return !stopped;
    };
    ListOutcome o;
    std::unique_ptr<SzFile> file;
    if (useSevenZip) {
        file = szFile(d, carveDir(), control);
        o = sz::list(file->path, password, encoding, d.format, onEntry, control);
    } else {
        o = la::list(d, password, encoding, onEntry, control);
        if ((o.status == Status::Unsupported || o.status == Status::Corrupt) && !sz::binary().isEmpty() && batch.isEmpty()) {
            file = szFile(d, carveDir(), control);
            o = sz::list(file->path, password, encoding, d.format, onEntry, control);
        }
    }
    if (!decided)
        decideAndFlush();
    emitBatch();
    res.status = o.status;
    res.message = o.message;
    res.comment = o.comment;
    res.encoding = storesBytes(d.format) ? enc : QByteArray();
    if (res.status == Status::MissingVolumes || (!d.volumes.complete() && res.status != Status::Ok)) {
        res.status = Status::MissingVolumes;
        res.message = QStringLiteral("缺少分卷: %1").arg(d.volumes.missing.join(QLatin1String(", ")));
    }
    return res;
}

} // namespace

Result list(const Detection &d, const OpenOptions &opt, const EntrySink &sink, Control *control)
{
    Result res;
    if (!d.isArchive()) {
        res.status = Status::NotAnArchive;
        res.message = QStringLiteral("不是压缩包");
        return res;
    }
    const Probe p = probe(d);
    QString pw = opt.password.value_or(QString());
    if (p.enc.headers) {
        const Password got = ensurePassword(d, opt, p, control);
        if (got.status != Status::Ok) {
            res.status = got.status;
            res.message = got.status == Status::NeedPassword ? QStringLiteral("需要密码 (文件名也加密了)")
                          : got.status == Status::WrongPassword ? QStringLiteral("密码不对") : QStringLiteral("无法验证密码");
            return res;
        }
        pw = got.password;
        res.passwordSource = got.source;
    }
    Result r = rawList(d, pw, opt.encoding, preferSevenZip(d, p), sink, control);
    r.password = pw;
    r.passwordSource = res.passwordSource;
    return r;
}

namespace {

QString uniqueName(const QString &path)
{
    const QFileInfo fi(path);
    const QString dir = fi.path();
    QString base = fi.fileName(), ext;
    if (!fi.isDir()) {
        const qsizetype dot = base.indexOf(QLatin1Char('.'), 1);
        if (dot > 0) {
            ext = base.mid(dot);
            base = base.left(dot);
        }
    }
    for (int i = 2;; ++i) {
        const QString cand = QStringLiteral("%1/%2 (%3)%4").arg(dir, base).arg(i).arg(ext);
        struct stat st {};
        if (lstat(QFile::encodeName(cand).constData(), &st) != 0)
            return cand;
    }
}

bool lexists(const QString &p)
{
    struct stat st {};
    return lstat(QFile::encodeName(p).constData(), &st) == 0;
}

bool isRealDir(const QString &p)
{
    struct stat st {};
    return lstat(QFile::encodeName(p).constData(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool removeAny(const QString &p)
{
    if (isRealDir(p))
        return QDir(p).removeRecursively();
    return ::unlink(QFile::encodeName(p).constData()) == 0;
}

struct Commit {
    QString root;               // the destination, absolute and clean
    ConflictPolicy policy;
    ConflictResolver resolve;
    QStringList *written;
    QStringList *unsafe;
    QString staged;             // the staging root the moves start from
    const QHash<QString, QString> *paths = nullptr; // staged relative path → entry path in the archive
    bool cancelled = false;

    QStringList links = {};     // every link this commit placed, by its final path

    // Where `link` really points: its target walked one name at a time through the real filesystem, following
    // links on the way (also links placed by this archive, and ones already in the destination); names that do not
    // exist are taken literally. Empty when it loops.
    static QString resolveLink(const QString &link)
    {
        const QByteArray target = readLink(link);
        if (target.isEmpty())
            return {};
        QStringList todo = QFile::decodeName(target).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QString at = target.startsWith('/') ? QString() : QFileInfo(link).absolutePath();
        int hops = 0;
        while (!todo.isEmpty()) {
            const QString c = todo.takeFirst();
            if (c == QLatin1String("."))
                continue;
            if (c == QLatin1String("..")) {
                at = at.section(QLatin1Char('/'), 0, -2);
                continue;
            }
            const QString next = at + QLatin1Char('/') + c;
            struct stat st {};
            if (lstat(QFile::encodeName(next).constData(), &st) == 0 && S_ISLNK(st.st_mode)) {
                if (++hops > 40)
                    return {};
                const QByteArray t = readLink(next);
                todo = QFile::decodeName(t).split(QLatin1Char('/'), Qt::SkipEmptyParts) + todo;
                if (t.startsWith('/'))
                    at.clear();
                continue;
            }
            at = next;
        }
        return at.isEmpty() ? QStringLiteral("/") : at;
    }

    static QByteArray readLink(const QString &link)
    {
        char buf[4096];
        const ssize_t n = ::readlink(QFile::encodeName(link).constData(), buf, sizeof buf);
        return n > 0 && n < ssize_t(sizeof buf) ? QByteArray(buf, int(n)) : QByteArray();
    }

    bool inside(const QString &p) const { return p == root || p.startsWith(root + QLatin1Char('/')); }

    // drop every placed link that resolves out of the destination; dropping one can change where another resolves,
    // so repeat until nothing changes
    void pruneLinks()
    {
        for (bool changed = true; changed;) {
            changed = false;
            for (qsizetype i = 0; i < links.size(); ++i) {
                const QString resolved = resolveLink(links.at(i));
                if (!resolved.isEmpty() && inside(resolved))
                    continue;
                unsafe->append(QDir(root).relativeFilePath(links.at(i)));
                written->removeAll(links.at(i));
                ::unlink(QFile::encodeName(links.at(i)).constData());
                links.removeAt(i--);
                changed = true;
            }
        }
    }

    void move(const QString &srcDir, const QString &dstDir, bool top)
    {
        QDir sd(srcDir);
        const QStringList names = sd.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QString &name : names) {
            if (cancelled)
                return;
            const QString src = srcDir + QLatin1Char('/') + name;
            QString dst = dstDir + QLatin1Char('/') + name;
            QFileInfo si(src);
            const bool link = si.isSymLink(); // kept for now; pruneLinks() drops the ones that resolve out
            if (lexists(dst)) {
                if (isRealDir(src) && isRealDir(dst)) {
                    move(src, dst, false);
                    continue;
                }
                ConflictAnswer a = ConflictAnswer::KeepBoth;
                switch (policy) {
                case ConflictPolicy::KeepBoth: a = ConflictAnswer::KeepBoth; break;
                case ConflictPolicy::Overwrite: a = ConflictAnswer::Overwrite; break;
                case ConflictPolicy::Skip: a = ConflictAnswer::Skip; break;
                case ConflictPolicy::Ask: {
                    Conflict c;
                    c.target = dst;
                    const QString rel = QDir(staged).relativeFilePath(src);
                    c.entryPath = paths ? paths->value(rel, rel) : rel;
                    const QFileInfo di(dst);
                    c.existingIsDir = di.isDir() && !di.isSymLink();
                    c.existingSize = c.existingIsDir ? -1 : di.size();
                    c.existingModified = di.lastModified();
                    c.incomingIsDir = isRealDir(src);
                    c.incomingSize = c.incomingIsDir ? -1 : si.size();
                    c.incomingModified = si.lastModified();
                    a = resolve ? resolve(c) : ConflictAnswer::KeepBoth;
                    if (a == ConflictAnswer::KeepBothAll) { policy = ConflictPolicy::KeepBoth; a = ConflictAnswer::KeepBoth; }
                    if (a == ConflictAnswer::OverwriteAll) { policy = ConflictPolicy::Overwrite; a = ConflictAnswer::Overwrite; }
                    if (a == ConflictAnswer::SkipAll) { policy = ConflictPolicy::Skip; a = ConflictAnswer::Skip; }
                    break;
                }
                }
                if (a == ConflictAnswer::Cancel) {
                    cancelled = true;
                    return;
                }
                if (a == ConflictAnswer::Skip)
                    continue;
                if (a == ConflictAnswer::Overwrite)
                    removeAny(dst);
                else
                    dst = uniqueName(dst);
            }
            if (::rename(QFile::encodeName(src).constData(), QFile::encodeName(dst).constData()) == 0) {
                if (top)
                    written->append(dst);
                if (link)
                    links.append(dst);
            }
        }
    }
};

QList<Entry> collect(const Detection &d, const QString &pw, const QByteArray &enc, bool sevenZip, Control *control, Result *res)
{
    QList<Entry> all;
    *res = rawList(d, pw, enc, sevenZip, [&](const QList<Entry> &b) {
        all += b;
        return true;
    }, control);
    return all;
}

// nested archives under `dir` (written by an extract): by name, by volume, and by magic for files whose names lie
QStringList nestedArchives(const QStringList &written)
{
    QStringList out;
    static const QStringList suspicious = {QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                           QStringLiteral("png"), QStringLiteral("gif"), QStringLiteral("txt"), QStringLiteral("dat"),
                                           QStringLiteral("bin"), QStringLiteral("avi"), QStringLiteral("webm"), QString()};
    auto consider = [&](const QString &path) {
        const QFileInfo fi(path);
        if (!fi.isFile() || fi.isSymLink() || fi.size() < 32)
            return;
        const QString name = fi.fileName().toLower();
        // a non-first volume is opened through its first one
        static const QRegularExpression later(QStringLiteral("\\.part0*([2-9]|\\d{2,})\\.rar$|\\.r\\d\\d$|\\.z\\d\\d$|\\.(0*[2-9]|0*\\d{2,})$"));
        if (later.match(name).hasMatch() && !name.endsWith(QLatin1String(".001")))
            return;
        if (guessFromName(name) != Format::Unknown || suspicious.contains(fi.suffix().toLower()))
            out.append(path);
    };
    for (const QString &w : written) {
        if (QFileInfo(w).isDir() && !QFileInfo(w).isSymLink()) {
            QDirIterator it(w, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
            int n = 0;
            while (it.hasNext() && ++n < 100000)
                consider(it.next());
        } else {
            consider(w);
        }
    }
    return out;
}

// What one extract() may still write, across every nested level: the limits count everything the outermost archive
// produces ("一路解到底" of a 42.zip-style bomb stays bounded), against the outermost archive's size
struct Budget {
    qint64 outerPacked = 1;
    qint64 produced = 0;     // bytes of every level extracted so far
    bool confirmed = false;  // the user said go on past a limit: no more limit questions in this extract
};

Result extractOne(const Detection &d, const ExtractOptions &opt, const ProgressSink &progress, Control *control, int depth,
                  Budget &budget);

void extractNested(const QStringList &written, const ExtractOptions &opt, const QString &parentPassword, const ProgressSink &progress,
                   Control *control, int depth, Result &res, Budget &budget)
{
    if (depth >= opt.maxDepth)
        return;
    for (const QString &path : nestedArchives(written)) {
        if (control && control->isCancelled())
            return;
        Detection nd = detect(path, DetectDepth::Quick);
        if (!nd.isArchive() && guessFromName(QFileInfo(path).fileName()) != Format::Unknown)
            nd = detect(path, DetectDepth::Deep);
        if (!nd.isArchive())
            continue;
        ExtractOptions sub = opt;
        sub.selection.clear();
        sub.conflicts = ConflictPolicy::KeepBoth;
        sub.open.password = parentPassword.isEmpty() ? opt.open.password : std::optional<QString>(parentPassword);
        // one top-level entry: next to the archive; several: in a folder named after it
        const QFileInfo fi(path);
        QString base = fi.completeBaseName();
        static const QRegularExpression vol(QStringLiteral("(\\.part\\d+|\\.7z|\\.zip|\\.rar)$"), QRegularExpression::CaseInsensitiveOption);
        base.remove(vol);
        Result probeRes;
        QSet<QString> roots;
        int count = 0;
        Result lr = list(nd, sub.open, [&](const QList<Entry> &b) {
            for (const Entry &e : b) {
                roots.insert(e.path.section(QLatin1Char('/'), 0, 0, QString::SectionSkipEmpty));
                ++count;
            }
            return roots.size() < 2;
        }, control);
        if (lr.status == Status::NeedPassword || lr.status == Status::WrongPassword || lr.status == Status::Cancelled
            || lr.status == Status::Unsupported) {
            // the listing already sniffed and asked (headers encrypted): asking again for the extract helps nobody
            if (lr.status == Status::Cancelled) {
                res.status = Status::Cancelled;
                return;
            }
            res.message += QStringLiteral("\n内层 %1: %2").arg(fi.fileName(), lr.message);
            continue;
        }
        if (!lr.password.isEmpty())
            sub.open.password = lr.password;
        sub.open.comment = lr.comment; // the inner archive's own comment is its password hint, not the outer one's
        sub.destination = roots.size() <= 1 ? fi.absolutePath() : fi.absolutePath() + QLatin1Char('/') + base;
        Progress pr;
        pr.depth = depth + 1;
        const Result r = extractOne(nd, sub, [&](const Progress &p) {
            Progress q = p;
            q.depth = depth + 1;
            if (progress)
                progress(q);
        }, control, depth + 1, budget);
        if (r.ok()) {
            for (const QString &v : nd.volumes.volumes)
                QFile::remove(v);
            QFile::remove(path);
            res.written.removeAll(path);
        } else if (r.status == Status::Cancelled || r.status == Status::LimitExceeded || r.status == Status::NoSpace) {
            res.status = r.status; // a limit or the space counts for every level: stop here too
            res.message = r.message;
            res.skippedUnsafe += r.skippedUnsafe;
            return;
        } else {
            res.message += QStringLiteral("\n内层 %1: %2").arg(fi.fileName(), r.message);
        }
        res.skippedUnsafe += r.skippedUnsafe;
    }
}

Result extractOne(const Detection &d, const ExtractOptions &opt, const ProgressSink &progress, Control *control, int depth,
                  Budget &budget)
{
    Result res;
    if (!d.isArchive()) {
        res.status = Status::NotAnArchive;
        res.message = QStringLiteral("不是压缩包");
        return res;
    }
    if (!d.volumes.complete()) {
        res.status = Status::MissingVolumes;
        res.message = QStringLiteral("缺少分卷: %1").arg(d.volumes.missing.join(QLatin1String(", ")));
        return res;
    }
    const Probe p = probe(d);
    QString pw = opt.open.password.value_or(QString());
    if (p.enc.any()) {
        OpenOptions o = opt.open;
        const Password got = ensurePassword(d, o, p, control);
        if (got.status != Status::Ok) {
            res.status = got.status;
            res.message = got.status == Status::NeedPassword ? QStringLiteral("需要密码: 密码库里没有能打开它的密码")
                          : got.status == Status::WrongPassword ? QStringLiteral("密码不对") : QStringLiteral("无法验证密码");
            return res;
        }
        pw = got.password;
        res.passwordSource = got.source;
    }
    res.password = pw;
    const bool useSz = preferSevenZip(d, p);
    // a stream-only format (tar.gz, .xz, ...) through libarchive is read once: listing it first would decompress it
    // all, so the safety checks run while writing (unsafe names in the backend, limits and space below)
    const bool single = !useSz && opt.selection.isEmpty() && streamOnly(d.format);

    QList<Entry> entries;
    QSet<int> selection;
    QStringList includeNames, excludeNames;
    QHash<QString, QString> paths; // staged relative path → the entry's path in the archive (for conflicts)
    qint64 total = 0;
    QByteArray enc = opt.open.encoding;
    if (!single) {
        // the whole listing: selection, unsafe names, totals, the encoding
        Result lr;
        entries = collect(d, pw, opt.open.encoding, useSz, control, &lr);
        if (lr.status != Status::Ok) {
            lr.password = pw;
            return lr;
        }
        res.comment = lr.comment;
        if (!opt.selection.isEmpty()) {
            QStringList dirs;
            for (const Entry &e : entries)
                if (opt.selection.contains(e.index)) {
                    selection.insert(e.index);
                    if (e.isDir)
                        dirs.append(e.path.endsWith(QLatin1Char('/')) ? e.path : e.path + QLatin1Char('/'));
                }
            for (const Entry &e : entries)
                for (const QString &dir : dirs)
                    if (e.path.startsWith(dir))
                        selection.insert(e.index);
        }
        if (enc.isEmpty()) {
            QList<QByteArray> raws;
            for (const Entry &e : entries)
                if (!e.rawPath.isEmpty() && raws.size() < 2048)
                    raws.append(e.rawPath);
            enc = raws.isEmpty() ? QByteArray() : guessEncoding(raws);
        }
        for (const Entry &e : entries) {
            if (!selection.isEmpty() && !selection.contains(e.index))
                continue;
            const QString rel = safeRelative(e.path);
            if (rel.isEmpty()) {
                res.skippedUnsafe.append(e.path);
                excludeNames.append(e.path);
                continue;
            }
            paths.insert(rel, e.path);
            if (!selection.isEmpty())
                includeNames.append(e.path);
            if (e.size > 0)
                total += e.size;
        }
    }

    QDir().mkpath(opt.destination);
    const QString dest = QDir(opt.destination).canonicalPath();
    if (dest.isEmpty()) {
        res.status = Status::IoError;
        res.message = QStringLiteral("无法创建目标目录 %1").arg(opt.destination);
        return res;
    }
    // the limits count every nested level against the outermost archive's size (see Budget)
    const qint64 packed = depth == 0 ? std::max<qint64>(1, d.volumes.totalBytes) : budget.outerPacked;
    if (depth == 0)
        budget.outerPacked = packed;
    auto limitFor = [&](qint64 levelBytes) {
        const qint64 bytes = budget.produced + levelBytes;
        if (budget.confirmed)
            return QString();
        if (opt.maxRatio > 0 && double(bytes) / double(packed) > opt.maxRatio)
            return QStringLiteral("解压后是压缩包的 %1 倍 (上限 %2 倍), 可能是压缩炸弹").arg(bytes / packed).arg(opt.maxRatio);
        if (opt.maxTotalBytes > 0 && bytes > opt.maxTotalBytes)
            return QStringLiteral("解压后 %1 MiB, 超过上限 %2 MiB").arg(bytes >> 20).arg(opt.maxTotalBytes >> 20);
        return QString();
    };
    auto confirm = [&](const QString &why) {
        if (!(opt.confirmLimit && opt.confirmLimit(why)))
            return false;
        budget.confirmed = true;
        return true;
    };
    if (!single) {
        // space and bomb checks before writing anything
        const QStorageInfo storage(dest);
        if (storage.isValid() && total > 0 && total > storage.bytesAvailable()) {
            res.status = Status::NoSpace;
            res.message = QStringLiteral("空间不够: 需要 %1 MiB, 剩 %2 MiB").arg(total >> 20).arg(storage.bytesAvailable() >> 20);
            return res;
        }
        const QString limit = limitFor(total);
        if (!limit.isEmpty() && !confirm(limit)) {
            res.status = Status::LimitExceeded;
            res.message = limit;
            return res;
        }
    }

    QTemporaryDir staging(dest + QStringLiteral("/.hx-erabu-XXXXXX"));
    if (!staging.isValid()) {
        res.status = Status::IoError;
        res.message = QStringLiteral("无法在 %1 写入").arg(dest);
        return res;
    }
    ListOutcome o;
    QStringList unsafe;
    auto report = [&](const Progress &p) {
        Progress q = p;
        q.depth = depth;
        if (q.totalBytes == 100 && useSz && total > 0) { // 7zz reports percent
            q.doneBytes = total * p.doneBytes / 100;
            q.totalBytes = total;
        }
        q.totalFiles = single ? -1 : int(entries.size()); // single pass: bytes of the archive read / its size
        if (progress)
            progress(q);
    };
    // the same limits on the bytes actually written, and free space every 32 MiB. A single pass asks here; after a
    // listing the question was asked already, so going past a limit now means the headers lied about the sizes
    la::ExtractHooks hooks;
    QString guardMessage;
    qint64 writtenHere = 0;
    if (single) {
        hooks.encoding = &enc;
        hooks.paths = &paths;
    }
    hooks.written = [&, nextSpaceCheck = qint64(32) << 20](qint64 written) mutable {
        constexpr qint64 kSpaceStep = 32ll << 20, kSpaceReserve = 64ll << 20;
        writtenHere = written;
        if (const QString why = limitFor(written); !why.isEmpty() && (!single || !confirm(why))) {
            guardMessage = single ? why : QStringLiteral("%1 (比包里声明的多)").arg(why);
            return Status::LimitExceeded;
        }
        if (written >= nextSpaceCheck) {
            nextSpaceCheck = written + kSpaceStep;
            const QStorageInfo now(dest);
            if (now.isValid() && now.bytesAvailable() < kSpaceReserve) {
                guardMessage = QStringLiteral("空间不够: 已写 %1 MiB, 只剩 %2 MiB").arg(written >> 20).arg(now.bytesAvailable() >> 20);
                return Status::NoSpace;
            }
        }
        return Status::Ok;
    };
    if (useSz) {
        auto file = szFile(d, staging.path(), control);
        o = sz::extract(file->path, pw, enc, d.format, includeNames, excludeNames, staging.path() + QStringLiteral("/out"), report, control);
    } else {
        o = la::extract(d, pw, enc, selection, staging.path() + QStringLiteral("/out"), report, control, &unsafe, hooks);
        if (o.status == Status::Unsupported && !sz::binary().isEmpty()) {
            QDir(staging.path() + QStringLiteral("/out")).removeRecursively();
            auto file = szFile(d, staging.path(), control);
            o = sz::extract(file->path, pw, enc, d.format, includeNames, excludeNames, staging.path() + QStringLiteral("/out"), report, control);
        }
    }
    if (!guardMessage.isEmpty() && o.status != Status::Ok)
        o.message = guardMessage;
    budget.produced += std::max(total, writtenHere);
    for (const QString &u : o.unsafe) // 7zz leaves a placeholder for a refused link
        if (!u.isEmpty())
            removeAny(staging.path() + QStringLiteral("/out/") + u);
    unsafe += o.unsafe;
    for (const QString &u : unsafe)
        if (!res.skippedUnsafe.contains(u))
            res.skippedUnsafe.append(u);
    if (o.status != Status::Ok) {
        res.status = o.status;
        res.message = o.message;
        return res; // staging is removed with everything in it
    }
    // items taken out of a folder of the archive land in the destination by their own names, as a copy does
    // (Arke remote_shell/archive_ops.rs take_out): the commit starts from that folder in the staging
    QString from = staging.path() + QStringLiteral("/out");
    if (const QString prefix = safeRelative(opt.stripPrefix); !prefix.isEmpty() && isRealDir(from + u'/' + prefix)) {
        from += u'/' + prefix;
        QHash<QString, QString> below;
        for (auto it = paths.cbegin(); it != paths.cend(); ++it)
            if (it.key().startsWith(prefix + u'/'))
                below.insert(it.key().mid(prefix.size() + 1), it.value());
        paths = std::move(below);
    }
    Commit c{dest, opt.conflicts, opt.resolve, &res.written, &res.skippedUnsafe, from, &paths};
    c.move(from, dest, true);
    c.pruneLinks();
    if (c.cancelled) {
        res.status = Status::Cancelled;
        return res;
    }
    if (opt.recursive)
        extractNested(res.written, opt, pw, progress, control, depth, res, budget);
    if (!res.skippedUnsafe.isEmpty() && res.message.isEmpty())
        res.message = QStringLiteral("%1 个条目会写到目标目录外, 已跳过").arg(res.skippedUnsafe.size());
    return res;
}

} // namespace

Result extract(const Detection &d, const ExtractOptions &opt, const ProgressSink &progress, Control *control)
{
    Budget budget;
    return extractOne(d, opt, progress, control, 0, budget);
}

namespace {

class OwnedDevice : public QIODevice {
public:
    OwnedDevice(std::unique_ptr<QIODevice> inner, std::unique_ptr<SzFile> file) : inner_(std::move(inner)), file_(std::move(file))
    {
        open(QIODevice::ReadOnly);
    }
    bool isSequential() const override { return true; }

protected:
    qint64 readData(char *data, qint64 max) override { return inner_->read(data, max); }
    qint64 writeData(const char *, qint64) override { return -1; }

private:
    std::unique_ptr<QIODevice> inner_;
    std::unique_ptr<SzFile> file_;
};

} // namespace

std::unique_ptr<QIODevice> openEntry(const Detection &d, int index, const OpenOptions &opt, Result *result)
{
    Result local;
    Result &res = result ? *result : local;
    const Probe p = probe(d);
    QString pw = opt.password.value_or(QString());
    if (p.enc.any() && pw.isEmpty()) {
        const Password got = ensurePassword(d, opt, p, nullptr);
        if (got.status != Status::Ok) {
            res.status = got.status;
            return nullptr;
        }
        pw = got.password;
    }
    if (!preferSevenZip(d, p))
        if (auto dev = la::open(d, index, pw, &res))
            return dev;
    if (sz::binary().isEmpty())
        return nullptr;
    // 7zz selects by name: find it
    QString path;
    auto file = szFile(d, carveDir(), nullptr);
    sz::list(file->path, pw, opt.encoding, d.format, [&](Entry &&e) {
        if (e.index == index) {
            path = e.path;
            return false;
        }
        return true;
    }, nullptr);
    if (path.isEmpty()) {
        res.status = Status::IoError;
        res.message = QStringLiteral("没有这个条目");
        return nullptr;
    }
    auto inner = sz::open(file->path, path, pw, &res);
    if (!inner)
        return nullptr;
    res.status = Status::Ok;
    return std::make_unique<OwnedDevice>(std::move(inner), std::move(file));
}

} // namespace erabu::archive
