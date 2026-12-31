// The user's own commands for the context menu, kept in $XDG_CONFIG_HOME/hx-erabu/commands.json. Each is an
// external program run with the selection: {file} (the first item, or the folder on empty space), {files} (every
// item, one argument each when it stands alone), {dir} (the folder shown). The command line is split like a shell
// would (quotes, backslashes) but never run through one; write `sh -c '...' sh {files}` for pipes and globs
#pragma once

#include "MenuRegistry.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace erabu {

struct CustomCommand
{
    QString name;
    QString command;            // e.g. `kitty --hold du -sh {files}`
    MenuTargets targets = kAnyItem;
    QStringList mimeTypes;      // empty: any; else as MenuAction::mimeTypes
    QString icon = QStringLiteral("square-terminal"); // Lucide name, a theme icon name or an image path

    bool operator==(const CustomCommand &o) const = default;
};

class CustomCommands
{
public:
    explicit CustomCommands(QString file = defaultFile());
    static QString defaultFile();

    const QList<CustomCommand> &commands() const { return m_commands; }
    void setCommands(QList<CustomCommand> commands) { m_commands = std::move(commands); }
    bool load();                // false when the file is missing or broken (the list is then empty)
    bool save() const;          // atomic
    QString file() const { return m_file; }

    // the commands that apply to this click
    QList<int> applicable(const MenuContext &context) const;
    // argv for a command and a click; empty when the command line is empty or a quote is left open
    static QStringList expand(const QString &command, const MenuContext &context, QString *error = nullptr);
    // shell-like split: "a 'b c'" -> a, b c; \ escapes outside single quotes; false on an open quote
    static bool split(const QString &line, QStringList *out);

private:
    QString m_file;
    QList<CustomCommand> m_commands;
};

} // namespace erabu
