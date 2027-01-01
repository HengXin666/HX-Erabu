// Network locations mounted through gvfs with `gio mount`, as Arke mounts SMB shares on Linux
// (crates/platform/src/linux/smb.rs:120 `mount`): the user, domain and password go to gio's input, never on its
// command line; a location mounted already is not mounted again; the reason a mount failed is gio's own. HX-Erabu
// mounts SFTP, WebDAV and FTP locations the same way (Arke has clients of its own for those). Asynchronous: gio
// waits on the server, the window does not
#pragma once

#include <QHash>
#include <QObject>
#include <QUrl>

class QProcess;

namespace erabu {

class NetMounts : public QObject
{
    Q_OBJECT
public:
    explicit NetMounts(QString gvfsRoot, QObject *parent = nullptr);
    ~NetMounts() override; // a gio still waiting on its server is stopped, not left to a destroyed QProcess
    // off: mount and unmount start no gio (tests, which have no gvfs to talk to)
    void setEnabled(bool on) { m_enabled = on; }
    // the folder the location is shown in, when gvfs has it mounted
    QString folderOf(const QUrl &url) const;
    bool busy(const QUrl &url) const { return m_running.contains(url.toString()); }
    // mounts the location; credentials empty: as gvfs can by itself (the keyring, a guest, anonymous FTP)
    void mount(const QUrl &url, const QString &user = QString(), const QString &password = QString());
    void unmount(const QUrl &url);
    // whether gio is there to mount with (Arke smb.rs:33 `can_mount`)
    static bool canMount();

signals:
    // folder: where it is shown; error: gio's reason; login: gio asked who signs in and got no answer
    void mounted(const QUrl &url, const QString &folder, const QString &error, bool login);
    void unmounted(const QUrl &url, const QString &error);
    void busyChanged();

private:
    QString m_root;
    QHash<QString, QProcess *> m_running;
    bool m_enabled = true;
};

} // namespace erabu
