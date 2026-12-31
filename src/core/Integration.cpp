#include "Integration.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

// a static library's resources are only linked in when something names them
static void initResources()
{
    Q_INIT_RESOURCE(integration);
}

namespace erabu::integration {

namespace {

struct Template
{
    const char *resource;
    const char *path;
    bool executable;
};

constexpr Template kTemplates[] = {
    {":/erabu/integration/hx-erabu.desktop", "applications/hx-erabu.desktop", false},
    {":/erabu/integration/hx-erabu-extract.desktop", "kio/servicemenus/hx-erabu-extract.desktop", true},
    {":/erabu/integration/hx-erabu-find.desktop", "kio/servicemenus/hx-erabu-find.desktop", true},
    {":/erabu/integration/hx-erabu-mime.xml", "mime/packages/hx-erabu.xml", false},
    {":/erabu/integration/hx-erabu.svg", "icons/hicolor/scalable/apps/hx-erabu.svg", false},
};

constexpr char kDeclined[] = "hx-erabu/integration-declined";

QByteArray readResource(const char *name)
{
    QFile f(QString::fromLatin1(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// "Exec=hx-erabu <args>" and "TryExec=hx-erabu" -> the quoted exec; other lines untouched
QByteArray pointExec(const QByteArray &body, const QString &exec)
{
    const QByteArray quoted = quoteExec(exec).toUtf8();
    QList<QByteArray> lines = body.split('\n');
    for (QByteArray &line : lines) {
        for (const QByteArray key : {QByteArray("Exec="), QByteArray("TryExec=")}) {
            const QByteArray prefix = key + "hx-erabu";
            if (line.startsWith(prefix) && (line.size() == prefix.size() || line.at(prefix.size()) == ' '))
                line = key + (key == "TryExec=" ? exec.toUtf8() : quoted) + line.mid(prefix.size());
        }
    }
    return lines.join('\n');
}

} // namespace

QString quoteExec(const QString &exec)
{
    static const QString reserved = QStringLiteral(" \t\n\"'\\><~|&;$*?#()`");
    if (!exec.isEmpty() && std::none_of(exec.begin(), exec.end(), [](QChar c) { return reserved.contains(c); }))
        return exec;
    QString inner;
    for (QChar c : exec) {
        if (c == u'"' || c == u'`' || c == u'$' || c == u'\\')
            inner += u'\\';
        inner += c;
    }
    // the Exec value is itself a string value, where a backslash is written as two
    inner.replace(u'\\', QStringLiteral("\\\\"));
    return u'"' + inner + u'"';
}

QList<File> files(const QString &exec)
{
    static const bool once = (initResources(), true);
    Q_UNUSED(once);
    QList<File> out;
    for (const Template &t : kTemplates) {
        QByteArray data = readResource(t.resource);
        if (QByteArray(t.path).endsWith(".desktop"))
            data = pointExec(data, exec);
        out.append({QString::fromLatin1(t.path), data, t.executable});
    }
    return out;
}

QStringList install(const QString &dataHome, const QString &exec, QString *error)
{
    QStringList written;
    const QDir home(dataHome);
    for (const File &f : files(exec)) {
        const QString target = home.filePath(f.path);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QSaveFile out(target);
        out.setDirectWriteFallback(false);
        if (f.data.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(f.data) != f.data.size() || !out.commit()) {
            if (error)
                *error = target + QStringLiteral(": ") + (f.data.isEmpty() ? QStringLiteral("template missing") : out.errorString());
            return written;
        }
        QFile::Permissions perm = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;
        if (f.executable)
            perm |= QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther;
        QFile::setPermissions(target, perm);
        written.append(target);
    }
    QFile::remove(home.filePath(QString::fromLatin1(kDeclined)));
    return written;
}

QStringList uninstall(const QString &dataHome)
{
    QStringList removed;
    const QDir home(dataHome);
    for (const Template &t : kTemplates) {
        const QString target = home.filePath(QString::fromLatin1(t.path));
        if (QFile::remove(target))
            removed.append(target);
    }
    const QString mark = home.filePath(QString::fromLatin1(kDeclined));
    QDir().mkpath(QFileInfo(mark).absolutePath());
    QFile f(mark);
    if (!f.open(QIODevice::WriteOnly))
        qWarning("hx-erabu: cannot write %s", qPrintable(mark));
    return removed;
}

bool installed(const QString &dataHome)
{
    // every file: an install from an older version (without the videos / pictures row) is brought up to date on
    // the next start
    const QDir home(dataHome);
    return std::all_of(std::begin(kTemplates), std::end(kTemplates),
                       [&home](const Template &t) { return QFileInfo::exists(home.filePath(QString::fromLatin1(t.path))); });
}

bool declined(const QString &dataHome)
{
    return QFileInfo::exists(QDir(dataHome).filePath(QString::fromLatin1(kDeclined)));
}

QString defaultDataHome()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

QString selfExec()
{
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    return appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage;
}

} // namespace erabu::integration
