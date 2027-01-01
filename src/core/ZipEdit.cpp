#include "ZipEdit.h"

#include "archive/ArchiveEngine.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <QTimeZone>

#include <algorithm>
#include <cerrno>
#include <functional>
#include <memory>
#include <optional>
#include <QHash>
#include <cstring>

#include <unistd.h>

namespace erabu::zipedit {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("ZipEdit", text);
}

bool cancelled(const std::atomic_bool *cancel)
{
    return cancel && cancel->load();
}

// 7zz on the copy; false and the error on a failure. `in` is the working folder for `a`
bool run7zz(const QStringList &args, const QString &in, QString *error)
{
    const QString exe = archive::sevenZipPath();
    QProcess p;
    if (!in.isEmpty())
        p.setWorkingDirectory(in);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(exe, args);
    if (!p.waitForStarted(10000)) {
        *error = p.errorString();
        return false;
    }
    p.closeWriteChannel();
    p.waitForFinished(-1);
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0)
        return true;
    QString out = QString::fromUtf8(p.readAll()).trimmed();
    const qsizetype at = out.lastIndexOf(QLatin1String("ERROR:"));
    *error = at >= 0 ? out.mid(at + 6).trimmed().section(u'\n', 0, 0) : out.section(u'\n', -1);
    if (error->isEmpty())
        *error = QStringLiteral("7zz exit %1").arg(p.exitCode());
    return false;
}

// `from` mirrored at `to` under stage: files hard-linked (copied across file systems), folders made, links and
// unreadable items left out and listed in skipped. Counts what goes in.
void mirror(const QString &from, const QString &to, const QString &stage, Summary &s)
{
    const QFileInfo fi(from);
    const QString target = QDir(stage).filePath(to);
    if (fi.isSymLink()) {
        s.skipped.append(from);
        return;
    }
    const auto putFile = [&s](const QString &src, const QString &dst) {
        QDir().mkpath(QFileInfo(dst).absolutePath());
        if (::link(QFile::encodeName(src).constData(), QFile::encodeName(dst).constData()) == 0 || QFile::copy(src, dst))
            ++s.files;
        else
            s.skipped.append(src);
    };
    if (fi.isFile()) {
        putFile(from, target);
        return;
    }
    if (!fi.isDir() || !fi.isReadable()) {
        s.skipped.append(from);
        return;
    }
    QDir().mkpath(target);
    ++s.dirs;
    QDirIterator it(from, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString src = it.next();
        const QFileInfo e = it.fileInfo();
        const QString dst = target + src.mid(from.size());
        if (e.isSymLink()) {
            s.skipped.append(src);
        } else if (e.isDir()) {
            QDir().mkpath(dst);
            ++s.dirs;
        } else if (e.isFile()) {
            putFile(src, dst);
        } else {
            s.skipped.append(src);
        }
    }
}

QString clean(const QString &inner)
{
    QString p = QDir::cleanPath(inner);
    while (p.startsWith(u'/'))
        p.remove(0, 1);
    return p == QLatin1String(".") ? QString() : p;
}

// what is in the zip `zip` now: each item's path by its name without case (Arke compares so), with whether it is a
// folder; folders only implied by the paths under them included
struct Item
{
    QString path;
    bool folder = false;
};
using Items = QHash<QString, Item>;

std::optional<Items> listing(const QString &zip, QString *error)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(archive::sevenZipPath(), {QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-ba"),
                                      QStringLiteral("-tzip"), QStringLiteral("-sccUTF-8"), zip});
    if (!p.waitForStarted(10000)) {
        *error = p.errorString();
        return std::nullopt;
    }
    p.closeWriteChannel();
    p.waitForFinished(-1);
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        *error = QString::fromUtf8(p.readAll()).trimmed().section(u'\n', -1);
        return std::nullopt;
    }
    Items items;
    const auto put = [&items](const QString &path, bool folder) {
        const QString key = path.toLower();
        auto it = items.find(key);
        if (it == items.end())
            items.insert(key, {path, folder});
        else if (folder)
            it->folder = true;
    };
    QString path;
    const auto flush = [&](bool folder) {
        if (path.isEmpty())
            return;
        QString clean = QDir::cleanPath(path);
        while (clean.startsWith(u'/'))
            clean.remove(0, 1);
        put(clean, folder);
        for (qsizetype at = clean.lastIndexOf(u'/'); at > 0; at = clean.lastIndexOf(u'/', at - 1))
            put(clean.left(at), true);
        path.clear();
    };
    bool folder = false;
    for (const QString &line : QString::fromUtf8(p.readAll()).split(u'\n')) {
        if (line.startsWith(QLatin1String("Path = "))) {
            flush(folder);
            path = line.mid(7).trimmed();
            folder = false;
        } else if (line.startsWith(QLatin1String("Folder = +"))) {
            folder = true;
        }
    }
    flush(folder);
    return items;
}

const Item *find(const Items &items, const QString &path)
{
    auto it = items.constFind(path.toLower());
    return it == items.cend() ? nullptr : &*it;
}

bool isIn(const QString &path, const QString &folder)
{
    return path.startsWith(folder + u'/', Qt::CaseInsensitive);
}

QString itemExists(const QString &name)
{
    return tr("%1 已存在").arg(name);
}

} // namespace

Unchangeable byName(const QString &fileName)
{
    static const QRegularExpression split(QStringLiteral("\\.(z\\d\\d|zip\\.\\d{3}|\\d{3})$"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (split.match(fileName).hasMatch())
        return Unchangeable::Split;
    return fileName.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive) ? Unchangeable::None : Unchangeable::Format;
}

Unchangeable of(const archive::Detection &d)
{
    if (d.format != archive::Format::Zip)
        return Unchangeable::Format;
    if (d.volumes.scheme != archive::VolumeScheme::Single || d.volumes.volumes.size() > 1)
        return Unchangeable::Split;
    // the zip's bytes are the file's own: from its first byte to its last (detect gives a found zip its length)
    const archive::Payload &p = d.payload;
    const bool whole = p.offset == 0 && (p.length < 0 || p.length == QFileInfo(d.path).size()) && p.head.isEmpty()
                       && p.obfuscation.none() && p.patches.isEmpty();
    if (d.disguise != archive::Disguise::None || !whole)
        return Unchangeable::Program;
    return byName(QFileInfo(d.path).fileName());
}

QString reason(Unchangeable u)
{
    switch (u) {
    case Unchangeable::None: return {};
    case Unchangeable::Format: return tr("只有 zip 文件可以更改。此压缩文件里的项目仍然可以复制出来。");
    case Unchangeable::Split: return tr("此 zip 文件分成了多个文件，所以无法更改");
    case Unchangeable::Program: return tr("此 zip 文件前面还有其他内容（例如自动解压的程序），所以无法更改");
    case Unchangeable::Nested: return tr("此压缩文件在另一个压缩文件里，所以无法更改。里面的项目仍然可以复制出来。");
    }
    return {};
}

Stamp Stamp::of(const QString &file)
{
    const QFileInfo fi(file);
    if (!fi.exists())
        return {};
    return {fi.size(), fi.lastModified(QTimeZone::UTC)};
}

Summary change(const QString &zip, const QList<Change> &changes, const Stamp &listed, const QString &password,
               const std::atomic_bool *cancel)
{
    Summary s;
    const QFileInfo fi(zip);
    const QString name = fi.fileName();
    if (archive::sevenZipPath().isEmpty()) {
        s.error = tr("没有 7zz, 不能更改压缩文件");
        return s;
    }
    if (const Unchangeable u = byName(name); u != Unchangeable::None) {
        s.error = reason(u);
        return s;
    }
    if (!(Stamp::of(zip) == listed)) {
        s.error = tr("%1 在打开之后被更改过。请刷新后重试。").arg(name);
        return s;
    }
    if (changes.isEmpty()) {
        s.ok = true;
        return s;
    }
    // the copy beside the original, in the same folder so the rename replaces it in one step
    const QString copy = fi.absoluteDir().filePath(QStringLiteral(".%1.hx-erabu-%2.zip").arg(name).arg(QCoreApplication::applicationPid()));
    QFile::remove(copy);
    const auto fail = [&s, &copy](const QString &why) {
        QFile::remove(copy);
        s.ok = false;
        s.error = why;
        return s;
    };
    if (!QFile::copy(zip, copy))
        return fail(tr("无法创建 %1").arg(copy));
    QFile(copy).setPermissions(QFile::ReadOwner | QFile::WriteOwner);

    QString error;
    for (const Change &c : changes) {
        if (cancelled(cancel)) {
            QFile::remove(copy);
            s.cancelled = true;
            s.ok = false;
            return s;
        }
        switch (c.kind) {
        case Change::Kind::Delete:
            if (!run7zz({QStringLiteral("d"), QStringLiteral("-tzip"), QStringLiteral("-spd"), QStringLiteral("-y"),
                         QStringLiteral("-bso0"), QStringLiteral("-bsp0"), copy, QStringLiteral("--"), clean(c.to)},
                        {}, &error))
                return fail(error);
            ++s.deleted;
            break;
        case Change::Kind::Move: {
            const QString from = clean(c.from), to = clean(c.to);
            if (to.startsWith(from + u'/'))
                return fail(tr("无法把 %1 移到它自己里面").arg(from.section(u'/', -1)));
            const auto items = listing(copy, &error);
            if (!items)
                return fail(error);
            // what to rename: from to to, and for two folders the items of one into the other (edit.rs:838-889)
            QList<QPair<QString, QString>> renames;
            QStringList removes;
            QString refused;
            bool merged = false; // two folders made one
            std::function<void(const QString &, const QString &)> moveTo = [&](const QString &f, const QString &t) {
                const Item *there = find(*items, t);
                if (!there || there->path == f) {
                    renames.append({f, t});
                    return;
                }
                const Item *self = find(*items, f);
                const bool folder = self && self->folder;
                if (c.clash == Clash::Fail) {
                    refused = there->path;
                    return;
                }
                if (folder && there->folder) {
                    merged = true;
                    QStringList names;
                    for (const Item &i : *items)
                        if (isIn(i.path, f) && !i.path.mid(f.size() + 1).contains(u'/'))
                            names.append(i.path.mid(f.size() + 1));
                    for (const QString &n : names) {
                        moveTo(f + u'/' + n, there->path + u'/' + n);
                        if (!refused.isEmpty())
                            return;
                    }
                    return;
                }
                if (c.clash == Clash::Skip) {
                    s.kept.append(there->path);
                    return;
                }
                if (there->folder) {
                    refused = there->path;
                    return;
                }
                removes.append(there->path);
                renames.append({f, t});
            };
            moveTo(from, to);
            if (!refused.isEmpty())
                return fail(itemExists(refused));
            if (!removes.isEmpty()) {
                QStringList args{QStringLiteral("d"), QStringLiteral("-tzip"), QStringLiteral("-spd"), QStringLiteral("-y"),
                                 QStringLiteral("-bso0"), QStringLiteral("-bsp0"), copy, QStringLiteral("--")};
                if (!run7zz(args + removes, {}, &error))
                    return fail(error);
            }
            for (const auto &[f, t] : renames) {
                if (!run7zz({QStringLiteral("rn"), QStringLiteral("-tzip"), QStringLiteral("-spd"), QStringLiteral("-y"),
                             QStringLiteral("-bso0"), QStringLiteral("-bsp0"), copy, QStringLiteral("--"), f, t},
                            {}, &error))
                    return fail(error);
                ++s.moved;
            }
            // two folders made one: the one moved from goes when nothing stayed in it (edit.rs:879-886)
            if (merged) {
                const auto after = listing(copy, &error);
                if (!after)
                    return fail(error);
                const bool left = std::any_of(after->cbegin(), after->cend(), [&from](const Item &i) { return isIn(i.path, from); });
                if (!left && find(*after, from)
                    && !run7zz({QStringLiteral("d"), QStringLiteral("-tzip"), QStringLiteral("-spd"), QStringLiteral("-y"),
                                QStringLiteral("-bso0"), QStringLiteral("-bsp0"), copy, QStringLiteral("--"), from},
                               {}, &error))
                    return fail(error);
            }
            break;
        }
        case Change::Kind::Add:
        case Change::Kind::NewFolder: {
            // beside the zip, so the files are hard links rather than copies; the system's temp folder else
            auto stage = std::make_unique<QTemporaryDir>(fi.absoluteDir().filePath(QStringLiteral(".hx-erabu-stage-XXXXXX")));
            if (!stage->isValid())
                stage = std::make_unique<QTemporaryDir>();
            if (!stage->isValid())
                return fail(tr("无法创建 %1").arg(QDir::tempPath()));
            const QString root = stage->path();
            const QString to = clean(c.to);
            if (to.isEmpty())
                return fail(tr("无法创建 %1").arg(c.to));
            QStringList removes; // files of the zip the new ones replace (Clash::Replace)
            if (c.kind == Change::Kind::NewFolder) {
                const auto items = listing(copy, &error);
                if (!items)
                    return fail(error);
                if (const Item *there = find(*items, to))
                    return fail(itemExists(there->path));
                QDir().mkpath(QDir(root).filePath(to));
                ++s.dirs;
            } else {
                const auto items = listing(copy, &error);
                if (!items)
                    return fail(error);
                if (const Item *there = find(*items, to); there && c.clash == Clash::Fail)
                    return fail(itemExists(there->path));
                mirror(c.from, to, root, s);
                if (!QFileInfo::exists(QDir(root).filePath(to)))
                    break; // a link, or nothing that could be read: skipped
                // what is in the way, item by item (edit.rs:779-812): folders become one, the rest as the clash says
                QStringList staged{to};
                QDirIterator it(QDir(root).filePath(to), QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                                QDirIterator::Subdirectories);
                while (it.hasNext())
                    staged.append(it.next().mid(root.size() + 1));
                std::sort(staged.begin(), staged.end());
                QString passed, refused;
                for (const QString &p : staged) {
                    if (!passed.isEmpty() && isIn(p, passed))
                        continue;
                    const Item *there = find(*items, p);
                    if (!there)
                        continue;
                    const QString onDisk = QDir(root).filePath(p);
                    const bool folder = QFileInfo(onDisk).isDir();
                    if (there->folder && folder)
                        continue; // what is in it goes into the one there
                    if (c.clash == Clash::Skip) {
                        s.kept.append(there->path);
                        if (folder) {
                            passed = p;
                            QDir(onDisk).removeRecursively();
                        } else {
                            QFile::remove(onDisk);
                            --s.files;
                        }
                        continue;
                    }
                    if (there->folder || c.clash == Clash::Fail) {
                        refused = there->path;
                        break;
                    }
                    removes.append(there->path); // a file, replaced
                }
                if (!refused.isEmpty())
                    return fail(itemExists(refused));
                if (!QFileInfo::exists(QDir(root).filePath(to)))
                    break; // all of it kept out
            }
            if (!removes.isEmpty()) {
                QStringList args{QStringLiteral("d"), QStringLiteral("-tzip"), QStringLiteral("-spd"), QStringLiteral("-y"),
                                 QStringLiteral("-bso0"), QStringLiteral("-bsp0"), copy, QStringLiteral("--")};
                if (!run7zz(args + removes, {}, &error))
                    return fail(error);
            }
            QStringList args{QStringLiteral("a"), QStringLiteral("-tzip"), QStringLiteral("-spd"), QStringLiteral("-y"),
                             QStringLiteral("-bso0"), QStringLiteral("-bsp0")};
            if (!password.isEmpty())
                args.append(QStringLiteral("-p") + password);
            args << copy << QStringLiteral("--") << to;
            if (!run7zz(args, root, &error))
                return fail(error);
            break;
        }
        }
    }
    // read back before it replaces anything (edit.rs: "read back and as asked for")
    if (!run7zz({QStringLiteral("l"), QStringLiteral("-tzip"), QStringLiteral("-bso0"), copy}, {}, &error))
        return fail(tr("更改后的 zip 文件读回来不正确，所以保留原来的文件，没有更改"));
    if (cancelled(cancel)) {
        QFile::remove(copy);
        s.cancelled = true;
        return s;
    }
    if (!(Stamp::of(zip) == listed))
        return fail(tr("%1 在打开之后被更改过。请刷新后重试。").arg(name));
    QFile(copy).setPermissions(fi.permissions());
    if (::rename(QFile::encodeName(copy).constData(), QFile::encodeName(zip).constData()) != 0)
        return fail(tr("无法替换 zip 文件，原来的文件没有更改：%1").arg(QString::fromLocal8Bit(strerror(errno))));
    s.ok = true;
    return s;
}

} // namespace erabu::zipedit
