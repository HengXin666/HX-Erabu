// What one FileChooser call asks for, parsed from the portal's options, and what the picker answers
#pragma once

#include "FileFilter.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace erabu {

enum class PickMode { Open, Save, SaveFiles };

// a{sv} choices entry: an empty options list makes it a checkbox whose value is "true" / "false"
struct Choice
{
    QString id;
    QString label;
    QList<QPair<QString, QString>> options;
    QString selected;
    bool isCheckbox() const { return options.isEmpty(); }
};

struct PickRequest
{
    PickMode mode = PickMode::Open;
    QString appId;
    QString parentWindow;
    QString title;
    QString acceptLabel;
    bool multiple = false;
    bool directory = false;
    bool modal = true;
    QList<FileFilter> filters;
    int currentFilter = -1;
    QList<Choice> choices;
    QString currentFolder;
    QString currentName;
    QString currentFile;
    QStringList files;

    // options as plain variants: structs are QVariantList, ay is QByteArray (see DBusPlain)
    static PickRequest fromOptions(PickMode mode, const QString &appId, const QString &parentWindow,
                                   const QString &title, const QVariantMap &options);
};

struct PickResult
{
    QStringList uris;
    int filter = -1;
    QList<QPair<QString, QString>> choices;
};

QString pathFromBytes(const QByteArray &bytes);
// ensures the name ends in the filter's first plain extension when it has none ("photo" + *.png -> photo.png)
QString withFilterExtension(const QString &name, const FileFilter &filter);

} // namespace erabu
