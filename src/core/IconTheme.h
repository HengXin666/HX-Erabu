// File and folder icons from the VS Code file icon theme the user picked (workbench.iconTheme), read from the
// theme's JSON: fileNames, fileExtensions, languageIds, folderNames. Empty paths mean "use the KDE theme"
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

namespace erabu {

class IconTheme
{
public:
    IconTheme() = default;
    // themeJson: the theme file an extension contributes (contributes.iconThemes[].path)
    static IconTheme fromThemeFile(const QString &themeJson);
    // finds settings.json and the extension of the selected theme under the given VS Code config homes
    static IconTheme fromVsCode(const QStringList &settingsFiles, const QStringList &extensionDirs);
    static IconTheme loadInstalled();

    bool isValid() const { return !m_file.isEmpty() || !m_folder.isEmpty(); }
    QString id() const { return m_id; }
    QString fileIcon(const QString &fileName) const;
    QString folderIcon(const QString &folderName, bool expanded = false) const;

private:
    QString m_id;
    QHash<QString, QString> m_defs; // definition id -> absolute svg path
    QHash<QString, QString> m_names;
    QHash<QString, QString> m_exts;
    QHash<QString, QString> m_langs;
    QHash<QString, QString> m_folderNames;
    QHash<QString, QString> m_folderNamesOpen;
    QString m_file;
    QString m_folder;
    QString m_folderOpen;
    QString path(const QString &def) const { return m_defs.value(def); }
};

// strips // and /* */ comments and trailing commas so QJsonDocument can read VS Code's JSONC
QByteArray stripJsonc(const QByteArray &in);

} // namespace erabu
