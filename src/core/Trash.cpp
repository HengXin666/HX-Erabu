#include "Trash.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace erabu::Trash {

namespace {

bool sameDevice(const QString &a, const QString &b)
{
    struct stat sa{}, sb{};
    if (::stat(QFile::encodeName(a).constData(), &sa) != 0 || ::stat(QFile::encodeName(b).constData(), &sb) != 0)
        return false;
    return sa.st_dev == sb.st_dev;
}

bool ensureTrashDirs(const QString &trash)
{
    for (const QString &d : {trash, trash + QStringLiteral("/files"), trash + QStringLiteral("/info")}) {
        if (::mkdir(QFile::encodeName(d).constData(), 0700) != 0 && errno != EEXIST)
            return false;
    }
    return QFileInfo(trash + QStringLiteral("/files")).isDir() && QFileInfo(trash + QStringLiteral("/info")).isDir();
}

QString decodeMountField(QByteArray s)
{
    // mountinfo escapes space, tab, newline and backslash as \ooo
    QByteArray out;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()) {
            bool ok = false;
            const int c = s.mid(i + 1, 3).toInt(&ok, 8);
            if (ok) {
                out.append(char(c));
                i += 3;
                continue;
            }
        }
        out.append(s[i]);
    }
    return QFile::decodeName(out);
}

} // namespace

QString homeTrash()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash");
}

QString mountPointOf(const QString &path)
{
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    QString best = QStringLiteral("/");
    if (!f.open(QIODevice::ReadOnly))
        return best;
    const QString p = QDir::cleanPath(path);
    for (const QByteArray &line : f.readAll().split('\n')) {
        const QList<QByteArray> cols = line.split(' ');
        if (cols.size() < 5)
            continue;
        const QString mp = decodeMountField(cols.at(4));
        if ((p == mp || p.startsWith(mp == QLatin1String("/") ? mp : mp + QLatin1Char('/'))) && mp.size() > best.size())
            best = mp;
    }
    return best;
}

QString topdirTrash(const QString &topdir)
{
    const uint uid = ::getuid();
    // $topdir/.Trash: made by the admin, must be a real directory with the sticky bit
    const QString shared = topdir + QStringLiteral("/.Trash");
    struct stat st{};
    if (::lstat(QFile::encodeName(shared).constData(), &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & S_ISVTX)) {
        const QString mine = shared + QLatin1Char('/') + QString::number(uid);
        if (ensureTrashDirs(mine))
            return mine;
    }
    const QString own = topdir + QStringLiteral("/.Trash-") + QString::number(uid);
    if (::lstat(QFile::encodeName(own).constData(), &st) == 0) {
        if (!S_ISDIR(st.st_mode) || st.st_uid != uid)
            return {};
    }
    return ensureTrashDirs(own) ? own : QString();
}

QByteArray infoText(const QString &pathForInfo, const QDateTime &when)
{
    return "[Trash Info]\nPath=" + QUrl::toPercentEncoding(pathForInfo, "/") + "\nDeletionDate="
           + when.toString(QStringLiteral("yyyy-MM-ddThh:mm:ss")).toLatin1() + "\n";
}

std::optional<TrashedItem> move(const QString &path, Error *error, QString *message)
{
    auto fail = [&](Error e, const QString &msg) -> std::optional<TrashedItem> {
        if (error)
            *error = e;
        if (message)
            *message = msg;
        return std::nullopt;
    };
    if (error)
        *error = Error::None;
    const QFileInfo fi(path);
    const QString abs = QDir::cleanPath(fi.absoluteFilePath());
    if (!fi.exists() && !fi.isSymLink())
        return fail(Error::NotFound, QStringLiteral("not found"));

    QString trash = homeTrash();
    QString infoPathValue = abs;
    QDir().mkpath(QFileInfo(trash).absolutePath());
    // directories, not the file: overlayfs gives a file its lower layer's device
    const QString parent = QFileInfo(abs).absolutePath();
    const bool home = ensureTrashDirs(trash) && sameDevice(parent, trash);
    if (!home) {
        const QString topdir = mountPointOf(QFileInfo(abs).absolutePath());
        trash = topdirTrash(topdir);
        if (trash.isEmpty() || !sameDevice(parent, trash))
            return fail(Error::NoTrash, QStringLiteral("no trash on this drive"));
        infoPathValue = topdir == QLatin1String("/") ? abs.mid(1) : abs.mid(topdir.size() + 1);
    }

    const QString base = fi.fileName();
    const QByteArray info = infoText(infoPathValue, QDateTime::currentDateTime());
    for (int n = 1; n < 10000; ++n) {
        const QString name = n == 1 ? base : base + QStringLiteral(" (") + QString::number(n) + QLatin1Char(')');
        const QString infoFile = trash + QStringLiteral("/info/") + name + QStringLiteral(".trashinfo");
        const QString target = trash + QStringLiteral("/files/") + name;
        const int fd = ::open(QFile::encodeName(infoFile).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0) {
            if (errno == EEXIST)
                continue;
            return fail(Error::Failed, QString::fromLocal8Bit(std::strerror(errno)));
        }
        const bool wrote = ::write(fd, info.constData(), size_t(info.size())) == info.size();
        ::close(fd);
        if (!wrote) {
            QFile::remove(infoFile);
            return fail(Error::Failed, QStringLiteral("cannot write trash info"));
        }
        struct stat st{};
        if (::lstat(QFile::encodeName(target).constData(), &st) == 0) {
            QFile::remove(infoFile); // a stray file without info: take the next name
            continue;
        }
        if (::rename(QFile::encodeName(abs).constData(), QFile::encodeName(target).constData()) == 0)
            return TrashedItem{abs, target, infoFile};
        const int err = errno;
        QFile::remove(infoFile);
        return fail(err == EXDEV ? Error::NoTrash : Error::Failed, QString::fromLocal8Bit(std::strerror(err)));
    }
    return fail(Error::Failed, QStringLiteral("no free name in trash"));
}

bool restore(const TrashedItem &item, QString *message)
{
    struct stat st{};
    if (::lstat(QFile::encodeName(item.originalPath).constData(), &st) == 0) {
        if (message)
            *message = QStringLiteral("exists");
        return false;
    }
    QDir().mkpath(QFileInfo(item.originalPath).absolutePath());
    if (::rename(QFile::encodeName(item.trashedPath).constData(), QFile::encodeName(item.originalPath).constData()) != 0) {
        if (message)
            *message = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    QFile::remove(item.infoPath);
    return true;
}

} // namespace erabu::Trash
