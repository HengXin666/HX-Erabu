#include "IconTheme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace erabu {

namespace {

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(stripJsonc(f.readAll())).object();
}

QHash<QString, QString> lowerMap(const QJsonObject &o)
{
    QHash<QString, QString> out;
    for (auto it = o.constBegin(); it != o.constEnd(); ++it)
        out.insert(it.key().toLower(), it.value().toString());
    return out;
}

// extensions VS Code maps to a language id rather than listing them in fileExtensions
const QHash<QString, QString> &languageOfExtension()
{
    static const QHash<QString, QString> m = {
        {QStringLiteral("c"), QStringLiteral("c")},           {QStringLiteral("h"), QStringLiteral("c")},
        {QStringLiteral("cpp"), QStringLiteral("cpp")},       {QStringLiteral("cc"), QStringLiteral("cpp")},
        {QStringLiteral("cxx"), QStringLiteral("cpp")},       {QStringLiteral("hpp"), QStringLiteral("cpp")},
        {QStringLiteral("hh"), QStringLiteral("cpp")},        {QStringLiteral("cs"), QStringLiteral("csharp")},
        {QStringLiteral("css"), QStringLiteral("css")},       {QStringLiteral("go"), QStringLiteral("go")},
        {QStringLiteral("html"), QStringLiteral("html")},     {QStringLiteral("htm"), QStringLiteral("html")},
        {QStringLiteral("java"), QStringLiteral("java")},     {QStringLiteral("js"), QStringLiteral("javascript")},
        {QStringLiteral("mjs"), QStringLiteral("javascript")}, {QStringLiteral("cjs"), QStringLiteral("javascript")},
        {QStringLiteral("jsx"), QStringLiteral("javascriptreact")}, {QStringLiteral("json"), QStringLiteral("json")},
        {QStringLiteral("jsonc"), QStringLiteral("jsonc")},   {QStringLiteral("kt"), QStringLiteral("kotlin")},
        {QStringLiteral("lua"), QStringLiteral("lua")},       {QStringLiteral("md"), QStringLiteral("markdown")},
        {QStringLiteral("php"), QStringLiteral("php")},       {QStringLiteral("py"), QStringLiteral("python")},
        {QStringLiteral("rb"), QStringLiteral("ruby")},       {QStringLiteral("rs"), QStringLiteral("rust")},
        {QStringLiteral("sh"), QStringLiteral("shellscript")}, {QStringLiteral("bash"), QStringLiteral("shellscript")},
        {QStringLiteral("zsh"), QStringLiteral("shellscript")}, {QStringLiteral("sql"), QStringLiteral("sql")},
        {QStringLiteral("swift"), QStringLiteral("swift")},   {QStringLiteral("ts"), QStringLiteral("typescript")},
        {QStringLiteral("tsx"), QStringLiteral("typescriptreact")}, {QStringLiteral("xml"), QStringLiteral("xml")},
        {QStringLiteral("yaml"), QStringLiteral("yaml")},     {QStringLiteral("yml"), QStringLiteral("yaml")},
        {QStringLiteral("txt"), QStringLiteral("plaintext")}, {QStringLiteral("ini"), QStringLiteral("ini")},
        {QStringLiteral("bat"), QStringLiteral("bat")},       {QStringLiteral("dart"), QStringLiteral("dart")},
        {QStringLiteral("tex"), QStringLiteral("latex")},     {QStringLiteral("cmake"), QStringLiteral("cmake")},
    };
    return m;
}

} // namespace

QByteArray stripJsonc(const QByteArray &in)
{
    QByteArray out;
    out.reserve(in.size());
    bool str = false;
    for (qsizetype i = 0; i < in.size(); ++i) {
        const char c = in[i];
        if (str) {
            out += c;
            if (c == '\\' && i + 1 < in.size())
                out += in[++i];
            else if (c == '"')
                str = false;
            continue;
        }
        if (c == '"') {
            str = true;
            out += c;
        } else if (c == '/' && i + 1 < in.size() && in[i + 1] == '/') {
            while (i < in.size() && in[i] != '\n')
                ++i;
            out += '\n';
        } else if (c == '/' && i + 1 < in.size() && in[i + 1] == '*') {
            i += 2;
            while (i + 1 < in.size() && !(in[i] == '*' && in[i + 1] == '/'))
                ++i;
            ++i;
        } else if (c == ',') {
            qsizetype j = i + 1;
            while (j < in.size() && QChar::isSpace(static_cast<uchar>(in[j])))
                ++j;
            if (j >= in.size() || (in[j] != '}' && in[j] != ']'))
                out += c;
        } else {
            out += c;
        }
    }
    return out;
}

IconTheme IconTheme::fromThemeFile(const QString &themeJson)
{
    IconTheme t;
    const QJsonObject o = readJson(themeJson);
    if (o.isEmpty())
        return t;
    const QDir base = QFileInfo(themeJson).absoluteDir();
    const QJsonObject defs = o.value(QStringLiteral("iconDefinitions")).toObject();
    for (auto it = defs.constBegin(); it != defs.constEnd(); ++it) {
        const QString rel = it.value().toObject().value(QStringLiteral("iconPath")).toString();
        if (!rel.isEmpty())
            t.m_defs.insert(it.key(), QDir::cleanPath(base.absoluteFilePath(rel)));
    }
    t.m_names = lowerMap(o.value(QStringLiteral("fileNames")).toObject());
    t.m_exts = lowerMap(o.value(QStringLiteral("fileExtensions")).toObject());
    t.m_langs = lowerMap(o.value(QStringLiteral("languageIds")).toObject());
    t.m_folderNames = lowerMap(o.value(QStringLiteral("folderNames")).toObject());
    t.m_folderNamesOpen = lowerMap(o.value(QStringLiteral("folderNamesExpanded")).toObject());
    t.m_file = t.path(o.value(QStringLiteral("file")).toString());
    t.m_folder = t.path(o.value(QStringLiteral("folder")).toString());
    t.m_folderOpen = t.path(o.value(QStringLiteral("folderExpanded")).toString());
    return t;
}

IconTheme IconTheme::fromVsCode(const QStringList &settingsFiles, const QStringList &extensionDirs)
{
    QString id;
    for (const QString &s : settingsFiles) {
        id = readJson(s).value(QStringLiteral("workbench.iconTheme")).toString();
        if (!id.isEmpty())
            break;
    }
    if (id.isEmpty())
        return {};
    for (const QString &dir : extensionDirs) {
        const QFileInfoList exts = QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (const QFileInfo &ext : exts) {
            const QJsonObject pkg = readJson(ext.absoluteFilePath() + QStringLiteral("/package.json"));
            const QJsonArray themes = pkg.value(QStringLiteral("contributes")).toObject().value(QStringLiteral("iconThemes")).toArray();
            for (const QJsonValue &v : themes) {
                const QJsonObject th = v.toObject();
                if (th.value(QStringLiteral("id")).toString() != id)
                    continue;
                IconTheme t = fromThemeFile(QDir(ext.absoluteFilePath()).absoluteFilePath(th.value(QStringLiteral("path")).toString()));
                t.m_id = id;
                if (t.isValid())
                    return t;
            }
        }
    }
    return {};
}

IconTheme IconTheme::loadInstalled()
{
    const QString home = QDir::homePath();
    const QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME", home + QStringLiteral("/.config"));
    return fromVsCode({cfg + QStringLiteral("/Code/User/settings.json"), cfg + QStringLiteral("/Code - OSS/User/settings.json"),
                       cfg + QStringLiteral("/VSCodium/User/settings.json")},
                      {home + QStringLiteral("/.vscode/extensions"), home + QStringLiteral("/.vscode-oss/extensions")});
}

QString IconTheme::fileIcon(const QString &fileName) const
{
    const QString lower = fileName.toLower();
    if (auto it = m_names.constFind(lower); it != m_names.constEnd())
        return path(*it);
    // longest compound extension first: "d.ts" before "ts"
    for (qsizetype dot = lower.indexOf(QLatin1Char('.')); dot >= 0; dot = lower.indexOf(QLatin1Char('.'), dot + 1)) {
        if (auto it = m_exts.constFind(lower.mid(dot + 1)); it != m_exts.constEnd())
            return path(*it);
    }
    const QString ext = lower.section(QLatin1Char('.'), -1);
    if (lower.contains(QLatin1Char('.'))) {
        if (auto lang = languageOfExtension().constFind(ext); lang != languageOfExtension().constEnd()) {
            if (auto it = m_langs.constFind(*lang); it != m_langs.constEnd())
                return path(*it);
        }
    }
    return m_file;
}

QString IconTheme::folderIcon(const QString &folderName, bool expanded) const
{
    const QString lower = folderName.toLower();
    const auto &names = expanded ? m_folderNamesOpen : m_folderNames;
    if (auto it = names.constFind(lower); it != names.constEnd())
        return path(*it);
    return expanded && !m_folderOpen.isEmpty() ? m_folderOpen : m_folder;
}

} // namespace erabu
