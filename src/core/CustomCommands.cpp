#include "CustomCommands.h"

#include <QJsonArray>
#include <QStandardPaths>

namespace erabu {

namespace {

const struct
{
    MenuTarget target;
    const char *name;
} kTargetNames[] = {{MenuTarget::Empty, "empty"}, {MenuTarget::File, "file"}, {MenuTarget::Folder, "folder"}, {MenuTarget::Multi, "multi"}};

const QStringList kCommandKeys = {QStringLiteral("name"), QStringLiteral("command"), QStringLiteral("targets"),
                                  QStringLiteral("mimeTypes"), QStringLiteral("icon")};

} // namespace

CustomCommands::CustomCommands(QString file)
    : m_file(std::move(file), schema, {QStringLiteral("commands")}, QStringLiteral("version"))
{
}

QString CustomCommands::defaultFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/hx-erabu/commands.json");
}

bool CustomCommands::load()
{
    m_commands.clear();
    // version 0 has the same shape
    const auto loaded = m_file.load();
    m_readOnly = loaded.status == hxui::update::StateFile::Status::Newer;
    if (loaded.status == hxui::update::StateFile::Status::Missing || loaded.status == hxui::update::StateFile::Status::Corrupt)
        return false;
    for (const QJsonValue &v : loaded.data.value(QStringLiteral("commands")).toArray()) {
        const QJsonObject o = v.toObject();
        CustomCommand c;
        c.name = o.value(QStringLiteral("name")).toString().trimmed();
        c.command = o.value(QStringLiteral("command")).toString().trimmed();
        if (c.name.isEmpty() || c.command.isEmpty())
            continue;
        if (o.contains(QStringLiteral("targets"))) {
            c.targets = 0;
            for (const QJsonValue &t : o.value(QStringLiteral("targets")).toArray()) {
                for (const auto &n : kTargetNames) {
                    if (t.toString() == QLatin1String(n.name))
                        c.targets |= MenuTargets(n.target);
                }
            }
            if (c.targets == 0)
                c.targets = kAnyItem;
        }
        for (const QJsonValue &m : o.value(QStringLiteral("mimeTypes")).toArray())
            c.mimeTypes.append(m.toString());
        if (o.contains(QStringLiteral("icon")))
            c.icon = o.value(QStringLiteral("icon")).toString();
        for (auto it = o.constBegin(); it != o.constEnd(); ++it)
            if (!kCommandKeys.contains(it.key()))
                c.unknown.insert(it.key(), it.value());
        m_commands.append(c);
    }
    return true;
}

bool CustomCommands::save()
{
    if (m_readOnly)
        return false;
    QJsonArray list;
    for (const CustomCommand &c : m_commands) {
        QJsonArray targets;
        for (const auto &n : kTargetNames) {
            if (c.targets & MenuTargets(n.target))
                targets.append(QLatin1String(n.name));
        }
        QJsonObject o = c.unknown;
        o.insert(QStringLiteral("name"), c.name);
        o.insert(QStringLiteral("command"), c.command);
        o.insert(QStringLiteral("targets"), targets);
        o.insert(QStringLiteral("icon"), c.icon);
        if (!c.mimeTypes.isEmpty())
            o.insert(QStringLiteral("mimeTypes"), QJsonArray::fromStringList(c.mimeTypes));
        list.append(o);
    }
    return m_file.save(QJsonObject{{QStringLiteral("commands"), list}});
}

QList<int> CustomCommands::applicable(const MenuContext &context) const
{
    QList<int> out;
    for (int i = 0; i < m_commands.size(); ++i) {
        const CustomCommand &c = m_commands[i];
        if (!(c.targets & MenuTargets(context.target)))
            continue;
        if (!c.mimeTypes.isEmpty()) {
            if (context.items.isEmpty())
                continue;
            bool all = true;
            for (const MenuItemInfo &item : context.items)
                all = all && MenuRegistry::mimeMatches(item.mime, c.mimeTypes);
            if (!all)
                continue;
        }
        out.append(i);
    }
    return out;
}

bool CustomCommands::split(const QString &line, QStringList *out)
{
    out->clear();
    QString cur;
    bool inWord = false;
    QChar quote;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar ch = line[i];
        if (quote == QLatin1Char('\'')) {
            if (ch == QLatin1Char('\''))
                quote = QChar();
            else
                cur += ch;
        } else if (quote == QLatin1Char('"')) {
            if (ch == QLatin1Char('"'))
                quote = QChar();
            else if (ch == QLatin1Char('\\') && i + 1 < line.size() && QStringLiteral("\"\\$`").contains(line[i + 1]))
                cur += line[++i];
            else
                cur += ch;
        } else if (ch == QLatin1Char('\'') || ch == QLatin1Char('"')) {
            quote = ch;
            inWord = true;
        } else if (ch == QLatin1Char('\\') && i + 1 < line.size()) {
            cur += line[++i];
            inWord = true;
        } else if (ch.isSpace()) {
            if (inWord)
                out->append(cur);
            cur.clear();
            inWord = false;
        } else {
            cur += ch;
            inWord = true;
        }
    }
    if (!quote.isNull())
        return false;
    if (inWord)
        out->append(cur);
    return true;
}

QStringList CustomCommands::expand(const QString &command, const MenuContext &context, QString *error)
{
    QStringList words;
    if (!split(command, &words)) {
        if (error)
            *error = QStringLiteral("unclosed quote");
        return {};
    }
    const QStringList files = context.items.isEmpty() ? QStringList{context.folder} : context.paths();
    const QString file = files.value(0);
    QStringList argv;
    for (const QString &w : std::as_const(words)) {
        if (w == QLatin1String("{files}")) {
            argv += files;
            continue;
        }
        // one pass, so a path that itself contains "{dir}" stays as it is
        QString a;
        for (qsizetype i = 0; i < w.size();) {
            const auto take = [&](QLatin1String key, const QString &value) {
                if (!QStringView(w).mid(i).startsWith(key))
                    return false;
                a += value;
                i += key.size();
                return true;
            };
            if (!take(QLatin1String("{files}"), files.join(QLatin1Char(' '))) && !take(QLatin1String("{file}"), file)
                && !take(QLatin1String("{dir}"), context.folder))
                a += w[i++];
        }
        argv.append(a);
    }
    if (argv.isEmpty() && error)
        *error = QStringLiteral("empty command");
    return argv;
}

} // namespace erabu
