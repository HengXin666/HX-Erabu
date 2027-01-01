// Settings rows whose behaviour another part of the window already has (#69): each setting of settings.json (Prefs)
// is written to the property of the object that does it, now and on every later change, so the row on the Settings
// page works. main.cpp makes the links (kLinked); the rows they serve are SettingsRegistry's inEffectElsewhere, and a
// row nothing reads is not shown.
//   archives_as_folders   -> Picker.archivesAsFolders (Arke explorer/enter.rs:91, settings_panel/files.rs:164-171)
//   folder_sizes          -> each side's FolderModel.folderSizes (Arke settings.rs:1605)
//   confirm_recycle       -> FileActions.confirmRecycle (Arke settings.rs:1599)
//   warn_extension_change -> FileActions.warnExtensionChange (Arke ops/rename.rs, settings.rs:1600)
#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

namespace erabu {

class Prefs;

struct SettingLink
{
    QString setting;        // the settings.json field
    QPointer<QObject> target;
    QByteArray property;    // the target's property it is written to
};

// writes each link's setting to its target now and on every later change of it
void linkSettings(Prefs *prefs, const QList<SettingLink> &links);

} // namespace erabu
