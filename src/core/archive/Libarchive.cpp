// libarchive backend: everything it reads goes through View, so an Apate head, an image prefix or a numbered split
// needs no copy. Entries are written by hand (not archive_write_disk) into a private staging directory, so paths are
// checked here and the commit step (Engine.cpp) decides about conflicts and links.
#include "Internal.h"

#include <QDir>
#include <QHash>
#include <QFileInfo>

#include <archive.h>
#include <archive_entry.h>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace erabu::archive::detail::la {

void supportFormats(struct archive *a)
{
    // every format of archive_read_support_format_all but mtree: an mtree "archive" is a text manifest that names
    // local files as its entries' data (contents=/etc/...), never something to extract, and plain text inside a .gz
    // passes its bid and then fails ("Can't parse line 7", "Malformed attribute") instead of being the one file it is
    archive_read_support_format_7zip(a);
    archive_read_support_format_ar(a);
    archive_read_support_format_cab(a);
    archive_read_support_format_cpio(a);
    archive_read_support_format_empty(a);
    archive_read_support_format_iso9660(a);
    archive_read_support_format_lha(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    archive_read_support_format_tar(a);
    archive_read_support_format_warc(a);
    archive_read_support_format_xar(a);
    archive_read_support_format_zip(a);
    archive_read_support_filter_all(a);
}

namespace {

struct Reader {
    explicit Reader(const Detection &d) : view(d) {}
    ~Reader()
    {
        if (a)
            archive_read_free(a);
    }
    View view;
    struct archive *a = nullptr;
    qint64 pos = 0;
    QByteArray buf = QByteArray(256 * 1024, Qt::Uninitialized);

    bool open(const QString &password)
    {
        if (!view.open())
            return false;
        a = archive_read_new();
        supportFormats(a);
        archive_read_support_format_raw(a); // a bare .gz/.xz/.zst of one file
        if (!password.isEmpty())
            archive_read_add_passphrase(a, password.toUtf8().constData());
        archive_read_set_callback_data(a, this);
        archive_read_set_read_callback(a, [](struct archive *, void *c, const void **out) -> la_ssize_t {
            auto *r = static_cast<Reader *>(c);
            const qint64 n = r->view.read(r->pos, r->buf.data(), r->buf.size());
            if (n < 0)
                return -1;
            r->pos += n;
            *out = r->buf.constData();
            return la_ssize_t(n);
        });
        archive_read_set_seek_callback(a, [](struct archive *, void *c, la_int64_t off, int whence) -> la_int64_t {
            auto *r = static_cast<Reader *>(c);
            const qint64 base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? r->pos : r->view.size();
            r->pos = std::clamp<qint64>(base + off, 0, r->view.size());
            return r->pos;
        });
        archive_read_set_skip_callback(a, [](struct archive *, void *c, la_int64_t req) -> la_int64_t {
            auto *r = static_cast<Reader *>(c);
            const qint64 n = std::min<qint64>(req, r->view.size() - r->pos);
            r->pos += n;
            return n;
        });
        return archive_read_open1(a) == ARCHIVE_OK;
    }
    QString error() const { return a ? QString::fromUtf8(archive_error_string(a)) : QString(); }
};

Status classify(const QString &err)
{
    if (err.contains(QLatin1String("Incorrect passphrase"), Qt::CaseInsensitive))
        return Status::WrongPassword;
    if (err.contains(QLatin1String("Passphrase required"), Qt::CaseInsensitive))
        return Status::NeedPassword;
    if (err.contains(QLatin1String("not supported"), Qt::CaseInsensitive) || err.contains(QLatin1String("Unsupported"), Qt::CaseInsensitive)
        || err.contains(QLatin1String("Unrecognized archive format")))
        return Status::Unsupported;
    if (err.contains(QLatin1String("CRC"), Qt::CaseInsensitive) || err.contains(QLatin1String("checksum"), Qt::CaseInsensitive))
        return Status::Corrupt;
    return Status::Corrupt;
}

// formats whose names are bytes in some local encoding
bool storesBytes(Format f)
{
    return f == Format::Zip || f == Format::Tar || f == Format::Cpio || f == Format::Lzh || f == Format::Ar || f == Format::Iso
           || f == Format::Gzip || f == Format::Bzip2 || f == Format::Xz || f == Format::Zstd || f == Format::Lzip || f == Format::Lz4
           || f == Format::Rar4 || f == Format::Cab;
}

Entry toEntry(struct archive_entry *e, int index, const Detection &d)
{
    Entry x;
    x.index = index;
    const char *mbs = archive_entry_pathname(e);
    const char *u8 = archive_entry_pathname_utf8(e);
    if (storesBytes(d.format) && mbs)
        x.rawPath = QByteArray(mbs);
    x.path = u8 ? QString::fromUtf8(u8) : mbs ? QString::fromLocal8Bit(mbs) : QString();
    if (d.format == Format::Zip)
        x.rawPath.replace('\\', '/');
    x.size = archive_entry_size_is_set(e) ? archive_entry_size(e) : -1;
    if (archive_entry_mtime_is_set(e))
        x.modified = QDateTime::fromSecsSinceEpoch(archive_entry_mtime(e));
    const auto type = archive_entry_filetype(e);
    x.isDir = type == AE_IFDIR;
    x.isSymlink = type == AE_IFLNK;
    if (x.isSymlink && archive_entry_symlink(e))
        x.linkTarget = QString::fromUtf8(archive_entry_symlink_utf8(e) ? archive_entry_symlink_utf8(e) : archive_entry_symlink(e));
    x.encrypted = archive_entry_is_encrypted(e) || archive_entry_is_data_encrypted(e);
    if (x.path.isEmpty() && d.format != Format::Zip) // raw format: name it after the archive
        x.path = QFileInfo(d.path).completeBaseName();
    return x;
}

} // namespace

bool canRead(const Detection &d)
{
    switch (d.format) {
    case Format::Arj:
    case Format::Wim:
    case Format::Unknown: return false;
    default: break;
    }
    if (d.volumes.scheme == VolumeScheme::RarPart || d.volumes.scheme == VolumeScheme::RarOld || d.volumes.scheme == VolumeScheme::ZipSplit)
        return false;
    return true;
}

ListOutcome list(const Detection &d, const QString &password, const QByteArray &encoding,
                 const std::function<bool(Entry &&)> &onEntry, Control *control)
{
    Q_UNUSED(encoding); // decoding happens in the engine (it may need the first names to guess)
    Reader r(d);
    ListOutcome o;
    if (!r.open(password)) {
        o.status = r.error().contains(QLatin1String("ncrypt")) ? Status::NeedPassword : classify(r.error());
        o.message = r.error();
        return o;
    }
    // a zip's central directory: the comment, and each entry's packed size and CRC (libarchive gives neither; the
    // properties' 压缩后大小 and the ratio need it, as they get it from 7zz's "Packed Size")
    std::optional<ZipDirectory> zipDir;
    QHash<QByteArray, const ZipEntry *> byName;
    if (d.format == Format::Zip) {
        View v(d);
        if (v.open())
            zipDir = readZipDirectory(v);
        if (zipDir)
            for (const ZipEntry &z : zipDir->entries) {
                QByteArray name = z.name;
                name.replace('\\', '/');
                byName.insert(name, &z);
            }
    }
    struct archive_entry *e = nullptr;
    int index = 0;
    int rc;
    while ((rc = archive_read_next_header(r.a, &e)) == ARCHIVE_OK || rc == ARCHIVE_WARN) {
        if (control && !control->checkpoint()) {
            o.status = Status::Cancelled;
            return o;
        }
        Entry x = toEntry(e, index++, d);
        if (!byName.isEmpty()) {
            const char *mbs = archive_entry_pathname(e);
            QByteArray name = mbs ? QByteArray(mbs) : x.path.toUtf8();
            name.replace('\\', '/');
            auto it = byName.constFind(name);
            if (it == byName.cend() && x.isDir && !name.endsWith('/'))
                it = byName.constFind(name + '/');
            if (it != byName.cend()) {
                x.packedSize = (*it)->packed;
                if (x.crc32 == 0)
                    x.crc32 = (*it)->crc;
            }
        }
        if (!onEntry(std::move(x)))
            return o;
        // listing only: no data reads (seekable zip and 7z skip by headers)
    }
    if (rc == ARCHIVE_FATAL) {
        o.status = classify(r.error());
        o.message = r.error();
    }
    if (zipDir)
        o.comment = decode(zipDir->comment, guessEncoding({zipDir->comment}));
    return o;
}

namespace {

// What a name cannot be on this filesystem (too long, a file where a folder must be, ...): the entry is skipped,
// the rest of the archive still extracts. Anything else (space, permissions) fails the extract.
bool nameProblem(int err)
{
    return err == ENAMETOOLONG || err == ENOTDIR || err == EISDIR || err == EEXIST || err == ELOOP || err == EINVAL;
}

// remove whatever an earlier entry of the same name left (never a folder, never through a link)
void clearSlot(const QByteArray &path)
{
    struct stat st {};
    if (lstat(path.constData(), &st) == 0 && !S_ISDIR(st.st_mode))
        ::unlink(path.constData());
}

// a folder chain under root made of real folders only; false when a component is a file or a link
bool makeParents(const QString &root, const QString &rel)
{
    QString at = root;
    const QStringList parts = rel.split(QLatin1Char('/'));
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        at += QLatin1Char('/') + parts.at(i);
        const QByteArray p = QFile::encodeName(at);
        struct stat st {};
        if (lstat(p.constData(), &st) == 0) {
            if (!S_ISDIR(st.st_mode))
                return false;
            continue;
        }
        if (::mkdir(p.constData(), 0755) != 0)
            return false;
    }
    return true;
}

} // namespace

ListOutcome extract(const Detection &d, const QString &password, const QByteArray &encoding, const QSet<int> &selection,
                    const QString &staging, const ProgressSink &progress, Control *control, QStringList *unsafe,
                    const ExtractHooks &hooks)
{
    Reader r(d);
    ListOutcome o;
    if (!r.open(password)) {
        o.status = classify(r.error());
        o.message = r.error();
        return o;
    }
    QDir().mkpath(staging);
    const QString root = QDir(staging).absolutePath();
    struct archive_entry *e = nullptr;
    int index = 0;
    int rc;
    Progress pr;
    pr.totalBytes = r.view.size();
    QByteArray enc = encoding;
    // no encoding given (single pass, nothing listed before): the first name that is not plain ASCII decides it
    bool decided = !encoding.isEmpty() || !storesBytes(d.format);
    qint64 written = 0;
    auto finish = [&] {
        if (hooks.encoding)
            *hooks.encoding = enc;
    };
    struct Link {
        QString target, rel, name;
        QByteArray text;
    };
    QList<Link> links; // made last: no entry may be written through a link from the same archive
    auto skip = [&](const QString &name) {
        if (unsafe)
            unsafe->append(name);
        archive_read_data_skip(r.a);
    };
    while ((rc = archive_read_next_header(r.a, &e)) == ARCHIVE_OK || rc == ARCHIVE_WARN) {
        if (control && !control->checkpoint()) {
            o.status = Status::Cancelled;
            return o;
        }
        const int i = index++;
        if (!selection.isEmpty() && !selection.contains(i)) {
            archive_read_data_skip(r.a);
            continue;
        }
        Entry x = toEntry(e, i, d);
        if (!decided && !x.rawPath.isEmpty()
            && std::any_of(x.rawPath.cbegin(), x.rawPath.cend(), [](char c) { return quint8(c) >= 0x80; })) {
            enc = guessEncoding({x.rawPath});
            decided = true;
        }
        const QString name = x.rawPath.isEmpty() ? x.path : decode(x.rawPath, enc);
        const QString rel = safeRelative(name);
        if (rel.isEmpty()) {
            skip(name);
            continue;
        }
        const QString target = root + QLatin1Char('/') + rel;
        const QByteArray native = QFile::encodeName(target);
        if (hooks.paths)
            hooks.paths->insert(rel, name);
        pr.current = rel;
        if (!makeParents(root, rel)) {
            skip(name);
            continue;
        }
        if (x.isDir) {
            struct stat st {};
            if (lstat(native.constData(), &st) == 0 && !S_ISDIR(st.st_mode))
                ::unlink(native.constData());
            if (::mkdir(native.constData(), 0755) != 0 && errno != EEXIST)
                skip(name);
            continue;
        }
        if (x.isSymlink) {
            links.append({target, rel, name, QFile::encodeName(x.linkTarget)});
            archive_read_data_skip(r.a);
            continue;
        }
        if (const char *hl = archive_entry_hardlink(e)) {
            // a copy of an earlier regular file of this archive, never of anything outside it
            const QString src = safeRelative(QString::fromUtf8(hl));
            struct stat st {};
            const QString srcPath = root + QLatin1Char('/') + src;
            if (!src.isEmpty() && src != rel && lstat(QFile::encodeName(srcPath).constData(), &st) == 0 && S_ISREG(st.st_mode)) {
                clearSlot(native);
                if (!QFile::copy(srcPath, target))
                    skip(name);
            } else {
                skip(name);
            }
            continue;
        }
        // regular file (FIFOs and devices become empty files): a fresh inode, never opened through a link
        clearSlot(native);
        const int fd = ::open(native.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd < 0) {
            const int err = errno;
            if (nameProblem(err)) {
                skip(name);
                continue;
            }
            o.status = err == ENOSPC || err == EDQUOT ? Status::NoSpace : Status::IoError;
            o.message = QStringLiteral("无法写入 %1: %2").arg(rel, QString::fromLocal8Bit(strerror(err)));
            return o;
        }
        QFile f;
        f.open(fd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle);
        const qint64 declared = archive_entry_size_is_set(e) ? archive_entry_size(e) : -1;
        auto fail = [&](Status s, const QString &msg) {
            f.close();
            ::unlink(native.constData());
            o.status = s;
            o.message = msg;
            return o;
        };
        const void *buf = nullptr;
        size_t size = 0;
        la_int64_t offset = 0;
        int dr;
        while ((dr = archive_read_data_block(r.a, &buf, &size, &offset)) == ARCHIVE_OK) {
            if (control && !control->checkpoint())
                return fail(Status::Cancelled, {});
            const qint64 end = qint64(offset) + qint64(size);
            if (offset < 0 || (declared >= 0 && end > declared))
                return fail(Status::Corrupt, QStringLiteral("%1: 解压出的数据比声明的大小 (%2 字节) 多, 包已损坏或是压缩炸弹").arg(rel).arg(declared));
            written += qint64(size);
            if (f.pos() != offset)
                f.seek(offset); // sparse
            if (f.write(static_cast<const char *>(buf), qint64(size)) != qint64(size))
                return fail(Status::NoSpace, f.errorString());
            if (hooks.written) {
                if (const Status g = hooks.written(written); g != Status::Ok)
                    return fail(g, {});
            }
            pr.doneBytes = r.pos;
            if (progress)
                progress(pr);
        }
        if (dr != ARCHIVE_EOF)
            return fail(classify(r.error()), QStringLiteral("%1: %2").arg(rel, r.error()));
        if (archive_entry_perm(e) & 0111)
            ::fchmod(fd, 0744); // f was opened from the descriptor, so it has no name to set permissions by
        f.close();
        if (x.modified.isValid()) {
            QFile t(target);
            if (t.open(QIODevice::Append))
                t.setFileTime(x.modified, QFileDevice::FileModificationTime);
        }
        ++pr.doneFiles;
        if (progress)
            progress(pr);
    }
    if (rc == ARCHIVE_FATAL) {
        o.status = classify(r.error());
        o.message = r.error();
        finish();
        return o;
    }
    // the link text as stored; the commit step removes links that resolve out of the destination
    for (const Link &l : links) {
        if (!makeParents(root, l.rel)) {
            if (unsafe)
                unsafe->append(l.name);
            continue;
        }
        const QByteArray native = QFile::encodeName(l.target);
        clearSlot(native);
        if (::symlink(l.text.constData(), native.constData()) != 0 && unsafe)
            unsafe->append(l.name);
    }
    finish();
    return o;
}

namespace {

class EntryDevice : public QIODevice {
public:
    explicit EntryDevice(std::unique_ptr<Reader> r) : r_(std::move(r)) {}
    bool isSequential() const override { return true; }

protected:
    qint64 readData(char *data, qint64 max) override
    {
        const la_ssize_t n = archive_read_data(r_->a, data, size_t(max));
        if (n < 0) {
            setErrorString(r_->error());
            return -1;
        }
        return n;
    }
    qint64 writeData(const char *, qint64) override { return -1; }

private:
    std::unique_ptr<Reader> r_;
};

} // namespace

std::unique_ptr<QIODevice> open(const Detection &d, int index, const QString &password, Result *result)
{
    auto r = std::make_unique<Reader>(d);
    if (!r->open(password)) {
        if (result) {
            result->status = classify(r->error());
            result->message = r->error();
        }
        return nullptr;
    }
    struct archive_entry *e = nullptr;
    for (int i = 0;; ++i) {
        const int rc = archive_read_next_header(r->a, &e);
        if (rc != ARCHIVE_OK && rc != ARCHIVE_WARN) {
            if (result) {
                result->status = rc == ARCHIVE_EOF ? Status::IoError : classify(r->error());
                result->message = rc == ARCHIVE_EOF ? QStringLiteral("没有这个条目") : r->error();
            }
            return nullptr;
        }
        if (i == index)
            break;
    }
    auto dev = std::make_unique<EntryDevice>(std::move(r));
    dev->open(QIODevice::ReadOnly);
    return dev;
}

bool verify(const Detection &d, const QString &password, int index)
{
    Result res;
    auto dev = open(d, index, password, &res);
    if (!dev)
        return false;
    char buf[65536];
    qint64 n;
    while ((n = dev->read(buf, sizeof buf)) > 0) {
    }
    return n == 0;
}

} // namespace erabu::archive::detail::la
