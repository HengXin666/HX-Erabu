#include "NetMounts.h"

#include "NetPlaces.h"

#include <QProcess>
#include <QStandardPaths>

namespace erabu {

NetMounts::NetMounts(QString gvfsRoot, QObject *parent)
    : QObject(parent), m_root(std::move(gvfsRoot))
{
}

NetMounts::~NetMounts()
{
    for (QProcess *p : std::as_const(m_running)) {
        p->disconnect(this);
        p->kill();
        p->waitForFinished(1000);
    }
}

bool NetMounts::canMount()
{
    return !QStandardPaths::findExecutable(QStringLiteral("gio")).isEmpty();
}

QString NetMounts::folderOf(const QUrl &url) const
{
    return gvfsFolderFor(url, m_root);
}

void NetMounts::mount(const QUrl &url, const QString &user, const QString &password)
{
    const QString key = url.toString();
    if (m_running.contains(key) || !m_enabled)
        return;
    // mounted already: nothing to do (smb.rs:126)
    const QString there = folderOf(url);
    if (!there.isEmpty()) {
        emit mounted(url, there, QString(), false);
        return;
    }
    if (!canMount()) {
        emit mounted(url, QString(), tr("没有找到 gio，无法连接网络位置（需要 gvfs）"), false);
        return;
    }
    QUrl target = url;
    if (!user.isEmpty() && target.userName().isEmpty() && url.scheme() != QLatin1String("smb"))
        target.setUserName(user.section(QLatin1Char('\\'), -1));
    QStringList args{QStringLiteral("mount")};
    // FTP without a user signs in as anonymous, as Arke's FTP client does
    if (url.scheme() == QLatin1String("ftp") && user.isEmpty() && target.userName().isEmpty())
        args << QStringLiteral("-a");
    args << QStringLiteral("--") << gioUrl(target);
    auto *p = new QProcess(this);
    p->setProgram(QStringLiteral("gio"));
    p->setArguments(args);
    m_running.insert(key, p);
    emit busyChanged();
    const bool answered = !user.isEmpty() || !password.isEmpty();
    connect(p, &QProcess::finished, this, [this, p, url, key, answered](int code, QProcess::ExitStatus status) {
        m_running.remove(key);
        p->deleteLater();
        const QString out = QString::fromLocal8Bit(p->readAllStandardOutput());
        const QString err = QString::fromLocal8Bit(p->readAllStandardError());
        emit busyChanged();
        if (status == QProcess::NormalExit && code == 0) {
            const QString folder = folderOf(url);
            emit mounted(url, folder, folder.isEmpty() ? tr("%1 已挂载，但没有出现在 gvfs 文件夹中").arg(url.toDisplayString()) : QString(),
                         false);
            return;
        }
        // asked for a password with nothing to answer: the sign-in dialog asks the user
        const bool asked = out.contains(QLatin1String("Password")) || out.contains(QLatin1String("User"))
                           || err.contains(QLatin1String("Password")) || err.contains(QLatin1String("password"));
        emit mounted(url, QString(), gioReason(err.isEmpty() ? out : err), !answered && asked);
    });
    p->start();
    // closed after this either way: a gio asking again (a wrong password) reads the end and gives up (smb.rs:133)
    // SMB asks the user, the domain and the password in that order (smb.rs:108); SFTP, WebDAV and FTP with the user in
    // the URL ask the password alone
    if (answered)
        p->write((url.scheme() == QLatin1String("smb") ? gioAnswers(user, password) : password + QLatin1Char('\n')).toUtf8());
    p->closeWriteChannel();
}

void NetMounts::unmount(const QUrl &url)
{
    if (!m_enabled)
        return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, url](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        const QString err = QString::fromLocal8Bit(p->readAllStandardError());
        emit unmounted(url, status == QProcess::NormalExit && code == 0 ? QString() : gioReason(err));
    });
    p->start(QStringLiteral("gio"), {QStringLiteral("mount"), QStringLiteral("-u"), QStringLiteral("--"), gioUrl(url)});
}

} // namespace erabu
