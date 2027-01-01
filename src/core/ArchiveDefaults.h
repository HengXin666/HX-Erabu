// HX-Erabu as the program that opens archives: the `[Default Applications]` entries of the user's mimeapps.list for
// every archive type the desktop entry lists, the way Arke makes itself the program that opens folders
// (Arke platform/src/linux/folder_handler.rs). What was there before goes in a record first and is put back by
// unregister; an entry the user changed since is left as it is, and every other line of the files stays as it was.
//
// The XDG MIME Applications spec reads the user's `$desktop-mimeapps.list` files before `mimeapps.list`, so a type's
// default goes in the first of the desktop's own files that names one for it (the one that counts), else in
// mimeapps.list. HX-Erabu goes first in the value and the programs named before stay behind it, so they still open
// the type when HX-Erabu is gone.
//
// Like Arke's register (folder_handler.rs:118-165), every install (setup.sh integrate runs it on each update, as each
// Arke start with the setting on registers again, takeover.rs:101-133) makes HX-Erabu first again where it is not;
// the record keeps the first value replaced. Only unregister leaves a default the user changed since.
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace erabu::integration {

struct DefaultsPlaces
{
    QString configHome;  // $XDG_CONFIG_HOME, where the user's mimeapps.list files are
    QStringList desktops; // $XDG_CURRENT_DESKTOP lowercased: their own lists come first
    QString record;      // what was replaced, to put back
    static DefaultsPlaces user(const QString &dataHome);
};

struct DefaultsChanged
{
    int files = 0;      // lists written
    int leftAlone = 0;  // unregister: defaults the user changed since, not put back
};

// the MimeType= list of a desktop entry's text
QStringList mimeTypesOf(const QByteArray &desktopEntry);

// makes desktopId the default for each of types; std::nullopt and error on a failed read or write
std::optional<DefaultsChanged> registerDefaults(const DefaultsPlaces &places, const QString &desktopId,
                                                const QStringList &types, QString *error = nullptr);
// puts back what registerDefaults replaced and removes the record
std::optional<DefaultsChanged> unregisterDefaults(const DefaultsPlaces &places, const QString &desktopId,
                                                  QString *error = nullptr);
bool defaultsRecorded(const DefaultsPlaces &places);

// the default for mime in text's [Default Applications] group (the last one, as GLib reads a key given twice)
std::optional<QString> defaultValue(const QString &text, const QString &mime);
// text with mime's default set to value, or taken out for std::nullopt; every other line as it was
QString withDefault(const QString &text, const QString &mime, const std::optional<QString> &value);

} // namespace erabu::integration
