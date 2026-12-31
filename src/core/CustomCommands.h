// The user's own commands for the context menu, kept in $XDG_CONFIG_HOME/hx-erabu/commands.json. Each is an
// external program run with the selection: {file} (the first item, or the folder on empty space), {files} (every
// item, one argument each when it stands alone), {dir} (the folder shown). The command line is split like a shell
// would (quotes, backslashes) but never run through one; write `sh -c '...' sh {files}` for pipes and globs.
// The file is a StateFile of schema 1 ("version"): a file of a newer HX-Erabu is listed but never written, keys this
// build does not know (top level and per command) are written back
#pragma once

#include "MenuRegistry.h"
#include "update/state_file.h"

#include <QJsonObject>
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
    QJsonObject unknown;        // keys of a newer build, written back as they were

    bool operator==(const CustomCommand &o) const = default;
};

class CustomCommands
{
public:
    explicit CustomCommands(QString file = defaultFile());
    static QString defaultFile();

    const QList<CustomCommand> &commands() const { return m_commands; }
    void setCommands(QList<CustomCommand> commands) { m_commands = std::move(commands); }
    bool load();                // false when the file is missing or broken (the list is then empty; a broken file is
                                // kept as commands.json.corrupt-<time>)
    bool save();                // atomic; false (file untouched) when it is read-only or the write failed
    bool readOnly() const { return m_readOnly; } // the file is of a newer HX-Erabu
    QString error() const { return m_file.error(); }
    QString file() const { return m_file.path(); }
    static constexpr int schema = 1; // 0: the file before it had "version"

    // the commands that apply to this click
    QList<int> applicable(const MenuContext &context) const;
    // argv for a command and a click; empty when the command line is empty or a quote is left open
    static QStringList expand(const QString &command, const MenuContext &context, QString *error = nullptr);
    // shell-like split: "a 'b c'" -> a, b c; \ escapes outside single quotes; false on an open quote
    static bool split(const QString &line, QStringList *out);

private:
    hxui::update::StateFile m_file;
    QList<CustomCommand> m_commands;
    bool m_readOnly = false;
};

} // namespace erabu
