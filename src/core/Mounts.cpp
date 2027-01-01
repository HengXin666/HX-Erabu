#include "Mounts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QUrl>

#include <unistd.h>

#include <algorithm>
#include <iterator>

namespace erabu {

namespace {

// mountinfo writes a space, tab, newline and backslash in a name as \040, \011, \012, \134
QByteArray unescape(const QByteArray &field)
{
    QByteArray out;
    out.reserve(field.size());
    for (qsizetype i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 3 < field.size()) {
            const QByteArray oct = field.mid(i + 1, 3);
            if (std::all_of(oct.cbegin(), oct.cend(), [](char c) { return c >= '0' && c <= '7'; })) {
                out += static_cast<char>(oct.toInt(nullptr, 8));
                i += 3;
                continue;
            }
        }
        out += field[i];
    }
    return out;
}

// file systems on another machine (Arke mounts.rs is_network_type)
constexpr const char *networkTypes[] = {"nfs",       "nfs4",  "cifs",       "smb3",        "smbfs",
                                         "ncpfs",     "afs",   "9p",         "ceph",        "glusterfs",
                                         "davfs",     "fuse.sshfs", "fuse.rclone", "fuse.gvfsd-fuse"};

// file systems that hold the system's own state, not the user's files (Arke mounts.rs is_system_type)
constexpr const char *systemTypes[] = {
    "proc",      "sysfs",      "devtmpfs",    "devpts",    "tmpfs",       "ramfs",     "securityfs",
    "cgroup",    "cgroup2",    "pstore",      "efivarfs",  "bpf",         "autofs",    "mqueue",
    "debugfs",   "tracefs",    "hugetlbfs",   "fusectl",   "configfs",    "binfmt_misc", "squashfs",
    "overlay",   "nsfs",       "rpc_pipefs",  "fuse.portal", "fuse.gvfsd-fuse", "fuse.snapfuse", "fuse.lxcfs"};

template<std::size_t N>
bool oneOf(const QString &s, const char *const (&list)[N])
{
    return std::any_of(std::begin(list), std::end(list), [&](const char *t) { return s == QLatin1String(t); });
}

bool under(const QString &path, const QString &top)
{
    return path == top || path.startsWith(top.endsWith(QLatin1Char('/')) ? top : top + QLatin1Char('/'));
}

// %XX in a gvfs folder name
QString decodePart(const QString &value)
{
    return QUrl::fromPercentEncoding(value.toUtf8());
}

} // namespace

bool Mount::isNetwork() const
{
    return oneOf(fsType, networkTypes);
}

bool Mount::isListed(const QString &home) const
{
    if (options.contains(QLatin1String("x-gvfs-hide")) || oneOf(fsType, systemTypes))
        return false;
    if (path == QLatin1String("/") || options.contains(QLatin1String("x-gvfs-show")))
        return true;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const bool hidden = std::any_of(parts.cbegin(), parts.cend(), [](const QString &c) { return c.startsWith(QLatin1Char('.')); });
    const bool userPlace = under(path, QStringLiteral("/media")) || under(path, QStringLiteral("/run/media"))
                           || under(path, QStringLiteral("/mnt"))
                           || (home != QLatin1String("/") && under(path, home) && path != home);
    return userPlace && !hidden;
}

bool Mount::isStorage() const
{
    if (options.contains(QLatin1String("x-gvfs-hide")) || oneOf(fsType, systemTypes))
        return false;
    // an AppImage shows its own files as a FUSE mount named after it (fuse.HX-Erabu.AppImage)
    if (fsType.endsWith(QLatin1String(".AppImage")) || device.endsWith(QLatin1String(".AppImage")))
        return false;
    if (path == QLatin1String("/"))
        return true;
    if (under(path, QStringLiteral("/run/media")))
        return true;
    for (const char *top : {"/proc", "/sys", "/dev", "/run", "/snap", "/var/lib/snapd", "/var/lib/docker", "/var/lib/containers"})
        if (under(path, QLatin1String(top)))
            return false;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    return std::none_of(parts.cbegin(), parts.cend(), [](const QString &c) { return c.startsWith(QLatin1Char('.')); });
}

bool Mount::isWhole() const
{
    if (root.isEmpty() || root == QLatin1String("/"))
        return true;
    // btrfs mounts a subvolume by its path: /@home with subvol=/@home is that subvolume whole
    if (fsType == QLatin1String("btrfs"))
        for (const QString &o : options)
            if (o.startsWith(QLatin1String("subvol=")) && o.mid(7) == root)
                return true;
    return false;
}

QList<Mount> parseMountInfo(const QByteArray &mountinfo)
{
    QList<Mount> out;
    for (const QByteArray &line : mountinfo.split('\n')) {
        // id parent major:minor root mountpoint options [optional...] - fstype source superoptions
        const QList<QByteArray> f = line.split(' ');
        if (f.size() < 6)
            continue;
        const qsizetype dash = f.indexOf("-", 6);
        if (dash < 0 || dash + 1 >= f.size())
            continue;
        Mount m;
        m.path = QString::fromUtf8(unescape(f.at(4)));
        m.fsType = QString::fromUtf8(f.at(dash + 1));
        m.device = dash + 2 < f.size() ? QString::fromUtf8(unescape(f.at(dash + 2))) : QString();
        const QByteArray superOptions = dash + 3 < f.size() ? f.at(dash + 3) : QByteArray();
        for (const QByteArray &opts : {f.at(5), superOptions})
            for (const QByteArray &o : opts.split(','))
                if (!o.isEmpty())
                    m.options.append(QString::fromUtf8(unescape(o)));
        m.label = m.path.section(QLatin1Char('/'), -1);
        m.root = QString::fromUtf8(unescape(f.at(3)));
        m.devNo = QString::fromUtf8(f.at(2));
        out.append(m);
    }
    return out;
}

QList<Mount> currentMounts()
{
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return parseMountInfo(f.readAll());
}

QList<Drive> listedDrives(const QList<Mount> &mounts, const QString &home,
                          const std::function<QString(const QString &)> &labelOf)
{
    QList<const Mount *> listed;
    for (const Mount &m : mounts) {
        if (!m.isListed(home))
            continue;
        listed.removeIf([&](const Mount *o) { return o->path == m.path; });
        listed.append(&m);
    }
    std::stable_sort(listed.begin(), listed.end(), [](const Mount *a, const Mount *b) {
        return a->path == QLatin1String("/") && b->path != QLatin1String("/");
    });
    QList<Drive> out;
    for (const Mount *m : std::as_const(listed)) {
        Drive d;
        d.path = m->path;
        d.root = m->path == QLatin1String("/");
        d.remote = m->isNetwork();
        if (d.remote)
            d.label = m->device;
        else if (!d.root) {
            d.label = labelOf ? labelOf(m->device) : QString();
            if (d.label.isEmpty())
                d.label = m->label;
        }
        out.append(d);
    }
    return out;
}

QList<Drive> currentDrives(const QString &home)
{
    QList<Drive> drives = listedDrives(currentMounts(), home, [](const QString &s) { return deviceLabel(s); });
    for (Drive &d : drives) {
        if (d.remote)
            continue; // a share that doesn't answer would hold up the list
        const QStorageInfo s(d.path);
        if (s.isValid() && s.isReady()) {
            d.free = s.bytesAvailable();
            d.total = s.bytesTotal();
        }
    }
    return drives;
}

QList<Drive> storageDrives(const QList<Mount> &mounts, const QString &home,
                           const std::function<QString(const QString &)> &labelOf)
{
    // a point mounted twice shows what is mounted last (Arke shell.rs:141)
    QList<const Mount *> listed;
    for (const Mount &m : mounts) {
        if (!m.isStorage())
            continue;
        listed.removeIf([&](const Mount *o) { return o->path == m.path; });
        listed.append(&m);
    }
    // each file system once: the first whole mount of it; a folder of it bound elsewhere only where Arke lists it
    QList<const Mount *> kept;
    QStringList seen;
    for (const Mount *m : std::as_const(listed)) {
        const bool network = m->isNetwork();
        const QString key = m->devNo + QLatin1Char('|') + m->root;
        if (!network && m->isWhole()) {
            if (!m->devNo.isEmpty() && seen.contains(key))
                continue;
            seen.append(key);
        } else if (!network && !m->isListed(home)) {
            continue;
        }
        kept.append(m);
    }
    std::stable_sort(kept.begin(), kept.end(), [](const Mount *a, const Mount *b) {
        return a->path == QLatin1String("/") && b->path != QLatin1String("/");
    });
    QList<Drive> out;
    for (const Mount *m : std::as_const(kept)) {
        Drive d;
        d.path = m->path;
        d.root = m->path == QLatin1String("/");
        d.remote = m->isNetwork();
        d.device = m->device;
        d.fsType = m->fsType;
        if (d.remote)
            d.label = m->device;
        else if (!d.root) {
            d.label = labelOf ? labelOf(m->device) : QString();
            if (d.label.isEmpty())
                d.label = m->label;
        }
        out.append(d);
    }
    return out;
}

QList<Drive> currentStorageDrives(const QString &home)
{
    QList<Drive> drives = storageDrives(currentMounts(), home, [](const QString &s) { return deviceLabel(s); });
    for (Drive &d : drives) {
        if (d.remote)
            continue; // a share that doesn't answer would hold up the list
        const QStorageInfo s(d.path);
        if (s.isValid() && s.isReady()) {
            d.free = s.bytesAvailable();
            d.total = s.bytesTotal();
        }
    }
    return drives;
}

DiskClass diskClass(const QString &device, const QString &sys)
{
    DiskClass c;
    if (!device.startsWith(QLatin1Char('/')))
        return c;
    const QString real = QFileInfo(device).canonicalFilePath();
    const QString name = (real.isEmpty() ? device : real).section(QLatin1Char('/'), -1);
    if (name.isEmpty())
        return c;
    const auto digits = [](QStringView s) {
        return !s.isEmpty() && std::all_of(s.begin(), s.end(), [](QChar ch) { return ch.isDigit(); });
    };
    c.optical = (name.startsWith(QLatin1String("sr")) && digits(QStringView(name).mid(2)))
                || (name.startsWith(QLatin1String("scd")) && digits(QStringView(name).mid(3)));
    const QString link = QFileInfo(sys + QStringLiteral("/class/block/") + name).canonicalFilePath();
    if (link.isEmpty())
        return c;
    const QStringList parts = link.split(QLatin1Char('/'));
    c.usb = std::any_of(parts.cbegin(), parts.cend(), [](const QString &part) { return part.startsWith(QLatin1String("usb")); });
    // a partition's flag is its disk's, one folder up
    QString disk = link;
    if (QFileInfo::exists(link + QStringLiteral("/partition")))
        disk = QFileInfo(link).absolutePath();
    QFile f(disk + QStringLiteral("/removable"));
    if (f.open(QIODevice::ReadOnly))
        c.removable = f.readAll().trimmed() == "1";
    return c;
}

QString udevUnescape(const QString &linkName)
{
    const QByteArray b = linkName.toUtf8();
    QByteArray out;
    for (qsizetype i = 0; i < b.size(); ++i) {
        if (b[i] == '\\' && i + 3 < b.size() && b[i + 1] == 'x') {
            bool ok = false;
            const int v = b.mid(i + 2, 2).toInt(&ok, 16);
            if (ok) {
                out += static_cast<char>(v);
                i += 3;
                continue;
            }
        }
        out += b[i];
    }
    return QString::fromUtf8(out);
}

QString deviceLabel(const QString &source, const QString &byLabelDir)
{
    if (!source.startsWith(QLatin1Char('/')))
        return {};
    const QString device = QFileInfo(source).canonicalFilePath();
    if (device.isEmpty())
        return {};
    const QDir dir(byLabelDir);
    for (const QFileInfo &link : dir.entryInfoList(QDir::System | QDir::Files | QDir::NoDotAndDotDot)) {
        if (link.canonicalFilePath() == device)
            return udevUnescape(link.fileName());
    }
    return {};
}

QString formatSize(qint64 bytes)
{
    // Arke core/format.rs:69-86
    static const char *const units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    constexpr double step = 1024.0;
    if (bytes < 0)
        bytes = 0;
    if (double(bytes) < step)
        return QStringLiteral("%1 B").arg(bytes);
    double value = double(bytes);
    int unit = 0;
    while (value >= step && unit < int(std::size(units)) - 1) {
        value /= step;
        ++unit;
    }
    return QStringLiteral("%1 %2").arg(QString::number(value, 'f', value < 10.0 ? 1 : 0), QLatin1String(units[unit]));
}

QString gvfsRoot()
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString base = runtime.startsWith(QLatin1Char('/')) ? runtime : QStringLiteral("/run/user/%1").arg(::getuid());
    return base + QStringLiteral("/gvfs");
}

QList<Share> gvfsShares(const QString &root)
{
    QList<Share> out;
    const QDir dir(root);
    for (const QString &name : dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System, QDir::Name)) {
        if (!name.startsWith(QLatin1String("smb-share:")))
            continue;
        QString server, share;
        for (const QString &part : name.mid(10).split(QLatin1Char(','))) {
            const qsizetype eq = part.indexOf(QLatin1Char('='));
            if (eq < 0)
                continue;
            const QString key = part.left(eq);
            if (key == QLatin1String("server"))
                server = decodePart(part.mid(eq + 1));
            else if (key == QLatin1String("share"))
                share = decodePart(part.mid(eq + 1));
        }
        if (!server.isEmpty() && !share.isEmpty())
            out.append({server, share, dir.filePath(name)});
    }
    return out;
}

} // namespace erabu
