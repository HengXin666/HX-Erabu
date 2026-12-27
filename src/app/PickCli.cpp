#include "PickCli.h"

#include "DBusPlain.h"
#include "PortalService.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <QUrl>

#include <climits>
#include <cstdio>

namespace erabu {

QList<FileFilter> parseKdialogFilter(const QString &text)
{
    QList<FileFilter> out;
    static const QRegularExpression qtStyle(QStringLiteral("^(.*)\\(([^)]*)\\)\\s*$"));
    for (const QString &raw : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString line = raw.trimmed();
        FileFilter f;
        QString patterns;
        if (const qsizetype bar = line.indexOf(QLatin1Char('|')); bar >= 0) {
            patterns = line.left(bar);
            f.name = line.mid(bar + 1).trimmed();
        } else if (const auto m = qtStyle.match(line); m.hasMatch()) {
            f.name = m.captured(1).trimmed();
            patterns = m.captured(2);
        } else {
            patterns = line;
        }
        for (const QString &p : patterns.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts)) {
            const bool mime = p.contains(QLatin1Char('/')) && !p.contains(QLatin1Char('*')) ? true : p.endsWith(QLatin1String("/*"));
            f.patterns.append({mime ? FilterPattern::Mime : FilterPattern::Glob, p});
        }
        if (f.name.isEmpty())
            f.name = patterns.trimmed();
        if (!f.patterns.isEmpty())
            out.append(f);
    }
    return out;
}

int runPickCli(const QStringList &args)
{
    QTextStream err(stderr);
    QString method = QStringLiteral("OpenFile");
    QVariantMap options;
    QString title;
    QString start;
    QString filterText;
    bool urls = false;
    bool separate = false;
    bool directory = false;
    QStringList rest;
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &a = args[i];
        if (a == QLatin1String("--getopenfilename") || a == QLatin1String("--getopenurl")) {
            urls = a.endsWith(QLatin1String("url"));
        } else if (a == QLatin1String("--getsavefilename") || a == QLatin1String("--getsaveurl")) {
            method = QStringLiteral("SaveFile");
            urls = a.endsWith(QLatin1String("url"));
        } else if (a == QLatin1String("--getexistingdirectory")) {
            directory = true;
        } else if (a == QLatin1String("--multiple")) {
            options.insert(QStringLiteral("multiple"), true);
        } else if (a == QLatin1String("--separate-output")) {
            separate = true;
        } else if (a == QLatin1String("--title") && i + 1 < args.size()) {
            title = args[++i];
        } else if (a == QLatin1String("--help") || a == QLatin1String("-h")) {
            QTextStream(stdout) << "usage: hx-pick --getopenfilename|--getsavefilename|--getexistingdirectory [start] [filter]\n"
                                   "               [--multiple] [--separate-output] [--title T]\n";
            return 0;
        } else if (a.startsWith(QLatin1String("--"))) {
            err << "hx-pick: ignoring " << a << "\n";
        } else {
            rest.append(a);
        }
    }
    if (!rest.isEmpty())
        start = rest.at(0);
    if (rest.size() > 1)
        filterText = rest.at(1);
    if (directory)
        options.insert(QStringLiteral("directory"), true);

    if (!start.isEmpty()) {
        if (start.startsWith(QLatin1String("file://")))
            start = QUrl(start).toLocalFile();
        const QFileInfo fi(QDir::current().absoluteFilePath(start));
        const QString folder = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
        options.insert(QStringLiteral("current_folder"), QFile::encodeName(folder) + '\0');
        if (!fi.isDir() && method == QLatin1String("SaveFile"))
            options.insert(QStringLiteral("current_name"), fi.fileName());
        else if (!fi.isDir() && fi.exists())
            options.insert(QStringLiteral("current_file"), QFile::encodeName(fi.absoluteFilePath()) + '\0');
    }
    const QList<FileFilter> filters = parseKdialogFilter(filterText);
    if (!filters.isEmpty()) {
        QList<DBusFilter> df;
        for (const FileFilter &f : filters)
            df.append(DBusFilter::from(f));
        options.insert(QStringLiteral("filters"), QVariant::fromValue(df));
    }

    registerDBusTypes();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        err << "hx-pick: no session bus\n";
        return 2;
    }
    const QString busName = qEnvironmentVariable("HX_ERABU_BUS", QString::fromLatin1(kBusName));
    QDBusMessage call = QDBusMessage::createMethodCall(busName, QLatin1String(kObjectPath),
                                                       QStringLiteral("org.freedesktop.impl.portal.FileChooser"), method);
    const QString handle = QStringLiteral("/org/hx/erabu/pick/p%1").arg(QCoreApplication::applicationPid());
    call << QVariant::fromValue(QDBusObjectPath(handle)) << QStringLiteral("hx-pick") << QString() << title
         << options;
    const QDBusMessage reply = bus.call(call, QDBus::Block, INT_MAX);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2) {
        err << "hx-pick: " << reply.errorMessage() << "\n";
        return 2;
    }
    if (reply.arguments().at(0).toUInt() != 0)
        return 1;
    const QVariantMap results = toPlain(qdbus_cast<QVariantMap>(reply.arguments().at(1)));
    QStringList out;
    for (const QVariant &u : results.value(QStringLiteral("uris")).toList())
        out.append(urls ? u.toString() : QUrl(u.toString()).toLocalFile());
    QTextStream(stdout) << out.join(separate ? QStringLiteral("\n") : QStringLiteral(" ")) << "\n";
    return 0;
}

} // namespace erabu
