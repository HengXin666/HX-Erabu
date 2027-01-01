// Network places on Linux: what Arke's "Add network location" dialog builds from its form (crates/app/src/net_dialog.rs
// :383 `target`, :411 `remote_url`), how gvfs mounts it (`gio mount`, Arke crates/platform/src/linux/smb.rs:120) and
// where gvfsd-fuse then shows it (<runtime>/gvfs/<mount spec>), and what a saved location is called
// (crates/app/src/place_names.rs:110 `share_label`, :154 `remote_label`).
// Arke signs in to SFTP, WebDAV and FTP with its own clients (crates/remote); HX-Erabu has none, so those go through
// gvfs as SMB does (docs/arke-parity/sidebar.md N-rows). Saved locations are bookmarks in KDE's places file with the
// URL Dolphin's "Add Network Folder" writes (smb://, sftp://, ftp://, webdav(s)://), so Dolphin lists them too
#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace erabu {

struct NetForm
{
    QString protocol; // smb | sftp | webdav | ftp (Arke net_dialog.rs:86 `Protocol`)
    QString folder;   // smb: \\server\share or smb://server/share
    QString host;     // the others: a name, an address, or a whole URL (which wins over port and path)
    QString port;
    QString path;
    QString user;
};

struct NetTarget
{
    QUrl url;      // as the places file keeps it
    QString error; // the reason to show, empty when url is good
};

// the location the form describes, or why not (Arke's texts: 请输入共享文件夹... / 请输入服务器名称或地址 / 请输入用户名 /
// 请检查服务器名称和端口)
NetTarget netTarget(const NetForm &form);

// the URL gio mounts for a places URL: webdav(s):// is gvfs's dav(s)://, fish:// and ssh:// are sftp://
QString gioUrl(const QUrl &url);
// the folder gvfsd-fuse shows `url` in under `root` (gvfsRoot()), with its path below the mount; empty when it is
// not mounted. Matched as gvfs names its mounts: smb-share:server=,share=; sftp:host=,port=,user=; ftp:host=;
// dav:host=,ssl=true,prefix=; host names in any case
QString gvfsFolderFor(const QUrl &url, const QString &root);

// the lines gio mount is answered with when it asks who signs in: the user, the domain (DOMAIN\user gives it, empty
// takes gio's default) and the password (Arke smb.rs:108 `answers`)
QString gioAnswers(const QString &user, const QString &password);
// gio's error without its name and the location (Arke smb.rs:161 `reason`): "gio: smb://nas/x/: Failed to mount
// Windows share: Permission denied" is "Failed to mount Windows share: Permission denied"
QString gioReason(const QString &stderrText);

// a saved location's default name: "<folder>（<server>）", or the server (with its port when not the default one)
QString netLabel(const QUrl &url);
// a typed name as Arke keeps one (place_names.rs:296 `clean_name`): no control characters, trimmed, 64 at most
QString cleanName(const QString &name);

} // namespace erabu
