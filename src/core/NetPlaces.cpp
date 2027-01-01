#include "NetPlaces.h"

#include <QCoreApplication>
#include <QDir>
#include <QHash>

namespace erabu {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("erabu::Places", text);
}

int defaultPort(const QString &scheme)
{
    if (scheme == QLatin1String("sftp") || scheme == QLatin1String("ssh") || scheme == QLatin1String("fish"))
        return 22;
    if (scheme == QLatin1String("ftp"))
        return 21;
    if (scheme == QLatin1String("webdav") || scheme == QLatin1String("dav") || scheme == QLatin1String("http"))
        return 80;
    if (scheme == QLatin1String("webdavs") || scheme == QLatin1String("davs") || scheme == QLatin1String("https"))
        return 443;
    return -1;
}

// a gvfs folder name: smb-share:server=nas,share=media,user=bob
struct Spec
{
    QString type;
    QHash<QString, QString> keys;
};

Spec specOf(const QString &name)
{
    Spec s;
    const qsizetype colon = name.indexOf(QLatin1Char(':'));
    if (colon <= 0)
        return s;
    s.type = name.left(colon);
    for (const QString &part : name.mid(colon + 1).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const qsizetype eq = part.indexOf(QLatin1Char('='));
        if (eq > 0)
            s.keys.insert(part.left(eq), QUrl::fromPercentEncoding(part.mid(eq + 1).toUtf8()));
    }
    return s;
}

bool same(const QString &a, const QString &b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

QString trimSlashes(QString p)
{
    while (p.endsWith(QLatin1Char('/')))
        p.chop(1);
    return p;
}

} // namespace

NetTarget netTarget(const NetForm &form)
{
    NetTarget t;
    if (form.protocol == QLatin1String("smb")) {
        QString text = form.folder.trimmed();
        if (text.startsWith(QLatin1Char('"')) && text.endsWith(QLatin1Char('"')) && text.size() >= 2)
            text = text.mid(1, text.size() - 2).trimmed();
        if (text.startsWith(QLatin1String("smb://"), Qt::CaseInsensitive))
            text = QStringLiteral("\\\\") + text.mid(6);
        text.replace(QLatin1Char('/'), QLatin1Char('\\'));
        // needs both a server and a share (net_dialog.rs:389)
        QStringList parts;
        if (text.startsWith(QLatin1String("\\\\")))
            parts = text.mid(2).split(QLatin1Char('\\'), Qt::SkipEmptyParts);
        if (parts.size() < 2) {
            t.error = tr("请输入共享文件夹，例如 \\\\server\\share");
            return t;
        }
        QUrl url;
        url.setScheme(QStringLiteral("smb"));
        url.setHost(parts.takeFirst());
        url.setPath(QLatin1Char('/') + parts.join(QLatin1Char('/')));
        if (!url.isValid() || url.host().isEmpty()) {
            t.error = tr("请检查服务器名称和端口");
            return t;
        }
        t.url = url;
        return t;
    }
    const QString host = form.host.trimmed();
    const QString user = form.user.trimmed();
    // a whole URL pasted into the Server field wins (also the way to use plain http) (net_dialog.rs:415)
    if (host.contains(QLatin1String("://"))) {
        QUrl url(host);
        if (!url.isValid() || url.host().isEmpty()) {
            t.error = tr("请输入服务器名称或地址");
            return t;
        }
        if (url.scheme() == QLatin1String("https"))
            url.setScheme(QStringLiteral("webdavs"));
        else if (url.scheme() == QLatin1String("http"))
            url.setScheme(QStringLiteral("webdav"));
        if (url.userName().isEmpty() && !user.isEmpty())
            url.setUserName(user);
        url.setPassword(QString()); // never kept (net_dialog.rs:328)
        t.url = url;
        return t;
    }
    if (host.isEmpty()) {
        t.error = tr("请输入服务器名称或地址");
        return t;
    }
    if (form.protocol == QLatin1String("sftp") && user.isEmpty()) {
        t.error = tr("请输入用户名");
        return t;
    }
    const QString scheme = form.protocol == QLatin1String("sftp") ? QStringLiteral("sftp")
                           : form.protocol == QLatin1String("ftp") ? QStringLiteral("ftp")
                                                                   : QStringLiteral("webdavs");
    QUrl url;
    url.setScheme(scheme);
    url.setHost(host);
    if (!user.isEmpty())
        url.setUserName(user);
    const QString port = form.port.trimmed();
    if (!port.isEmpty()) {
        bool ok = false;
        const int n = port.toInt(&ok);
        if (!ok || n <= 0 || n > 65535) {
            t.error = tr("请检查服务器名称和端口");
            return t;
        }
        if (n != defaultPort(scheme))
            url.setPort(n);
    }
    QString path = form.path.trimmed();
    if (!path.startsWith(QLatin1Char('/')))
        path.prepend(QLatin1Char('/'));
    url.setPath(path, QUrl::DecodedMode); // built from parts, so names are literal
    if (!url.isValid() || url.host().isEmpty()) {
        t.error = tr("请检查服务器名称和端口");
        return t;
    }
    t.url = url;
    return t;
}

QString gioUrl(const QUrl &in)
{
    QUrl url = in;
    const QString s = url.scheme();
    if (s == QLatin1String("webdav"))
        url.setScheme(QStringLiteral("dav"));
    else if (s == QLatin1String("webdavs"))
        url.setScheme(QStringLiteral("davs"));
    else if (s == QLatin1String("fish") || s == QLatin1String("ssh"))
        url.setScheme(QStringLiteral("sftp"));
    url.setPassword(QString());
    return url.toString(QUrl::FullyEncoded);
}

QString gvfsFolderFor(const QUrl &url, const QString &root)
{
    const QDir dir(root);
    if (root.isEmpty() || !dir.exists())
        return {};
    QString scheme = url.scheme();
    if (scheme == QLatin1String("fish") || scheme == QLatin1String("ssh"))
        scheme = QStringLiteral("sftp");
    const QString path = url.path(QUrl::FullyDecoded);
    for (const QString &name : dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System, QDir::Name)) {
        const Spec s = specOf(name);
        QString below;
        if (scheme == QLatin1String("smb")) {
            const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            if (s.type != QLatin1String("smb-share") || parts.isEmpty() || !same(s.keys.value(QStringLiteral("server")), url.host())
                || !same(s.keys.value(QStringLiteral("share")), parts.first()))
                continue;
            below = parts.mid(1).join(QLatin1Char('/'));
        } else if (scheme == QLatin1String("sftp") || scheme == QLatin1String("ftp")) {
            if (s.type != scheme || !same(s.keys.value(QStringLiteral("host")), url.host()))
                continue;
            const int port = s.keys.value(QStringLiteral("port")).toInt();
            if ((port > 0 ? port : defaultPort(scheme)) != url.port(defaultPort(scheme)))
                continue;
            if (!url.userName().isEmpty() && s.keys.contains(QStringLiteral("user"))
                && s.keys.value(QStringLiteral("user")) != url.userName())
                continue;
            below = path;
        } else if (scheme.contains(QLatin1String("dav"))) {
            const bool ssl = scheme.endsWith(QLatin1Char('s'));
            if (s.type != QLatin1String("dav") || !same(s.keys.value(QStringLiteral("host")), url.host())
                || (s.keys.value(QStringLiteral("ssl")) == QLatin1String("true")) != ssl)
                continue;
            const int port = s.keys.value(QStringLiteral("port")).toInt();
            if ((port > 0 ? port : defaultPort(scheme)) != url.port(defaultPort(scheme)))
                continue;
            if (!url.userName().isEmpty() && s.keys.contains(QStringLiteral("user"))
                && s.keys.value(QStringLiteral("user")) != url.userName())
                continue;
            const QString prefix = trimSlashes(s.keys.value(QStringLiteral("prefix")));
            if (!prefix.isEmpty() && path != prefix && !path.startsWith(prefix + QLatin1Char('/')))
                continue;
            below = path.mid(prefix.size());
        } else {
            continue;
        }
        QString folder = dir.filePath(name);
        below = trimSlashes(below);
        while (below.startsWith(QLatin1Char('/')))
            below.remove(0, 1);
        if (!below.isEmpty())
            folder += QLatin1Char('/') + below;
        return folder;
    }
    return {};
}

QString gioAnswers(const QString &user, const QString &password)
{
    const qsizetype slash = user.indexOf(QLatin1Char('\\'));
    const QString domain = slash >= 0 ? user.left(slash) : QString();
    const QString name = slash >= 0 ? user.mid(slash + 1) : user;
    return name + QLatin1Char('\n') + domain + QLatin1Char('\n') + password + QLatin1Char('\n');
}

QString gioReason(const QString &stderrText)
{
    QString line;
    const QStringList lines = stderrText.split(QLatin1Char('\n'));
    for (auto it = lines.crbegin(); it != lines.crend(); ++it)
        if (!it->trimmed().isEmpty()) {
            line = it->trimmed();
            break;
        }
    if (line.startsWith(QLatin1String("gio: ")))
        line = line.mid(5);
    // "<scheme>://<location>: <why>"
    const qsizetype scheme = line.indexOf(QLatin1String("://"));
    if (scheme > 0 && scheme < 10) {
        const qsizetype colon = line.indexOf(QLatin1String(": "), scheme + 3);
        if (colon > 0)
            return line.mid(colon + 2);
    }
    return line;
}

QString netLabel(const QUrl &url)
{
    QString host = url.host();
    if (host.contains(QLatin1Char(':')))
        host = QLatin1Char('[') + host + QLatin1Char(']');
    const int port = url.port(-1);
    if (port > 0 && port != defaultPort(url.scheme()))
        host += QLatin1Char(':') + QString::number(port);
    const QString path = trimSlashes(url.path(QUrl::FullyDecoded));
    const QString name = path.section(QLatin1Char('/'), -1);
    if (name.isEmpty())
        return host;
    return tr("%1（%2）").arg(name, host);
}

QString cleanName(const QString &name)
{
    QString out;
    for (const QChar c : name)
        if (c.category() != QChar::Other_Control)
            out += c;
    out = out.trimmed();
    if (out.size() > 64)
        out.truncate(64);
    return out;
}

} // namespace erabu
