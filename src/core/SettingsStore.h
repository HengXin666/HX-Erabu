// The user's settings, as Arke keeps them (crates/app/src/settings.rs): one JSON object whose fields carry Arke's own
// names and defaults (Settings, settings.rs:1045; Settings::default, settings.rs:1498-1678), so a value means here what
// it means there. Kept in $XDG_CONFIG_HOME/hx-erabu/settings.json (Arke: %APPDATA%\Arke\settings.json, settings.rs:7)
// through HX-UI-Qt's StateFile (schema 1, "version"): a file of a newer HX-Erabu is read but never written, a broken one
// is moved aside, keys this build does not know are written back as they were (Settings::other, settings.rs:180-191).
//
// Only what differs from a default is stored, as Arke writes only when a setting changes (settings.rs:9-11): a key at
// its default is left out of the file. Values are checked as Arke's reader does (settings/read.rs, lenient_field,
// settings.rs:141-152): an enum value this build does not know reads as the default, a number is clamped to its range.
//
// Qt Core only; the app wraps it for QML (src/app/Prefs.cpp) and saves it 500 ms after a change (SAVE_DELAY).
#pragma once

#include "update/state_file.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

namespace erabu {

struct SettingSpec
{
    enum class Kind { Bool, Int, String, Enum, Color, List, Map, OptString, OptInt };
    QString key;          // the field of settings.json, Arke's name
    Kind kind;
    QJsonValue def;       // Arke's default (Null for an Option that is None)
    QStringList choices;  // Enum: the values Arke's serde writes (snake_case); Color: the words besides #rrggbb
    int min = 0, max = 0; // Int / OptInt: the range it is clamped to
    int arkeLine = 0;     // the line of crates/app/src/settings.rs where Settings::default sets it
    bool userData = false; // the user's own lists: "Reset all" leaves them (registry.rs Holds::UserData)
    bool system = false;   // reaches outside the window (autostart, the desktop's default file manager): "Reset all"
                           // leaves it, as Arke's Row::windows (registry.rs:404-406)
};

class SettingsStore
{
public:
    explicit SettingsStore(QString file);
    static QString defaultFile();
    static const QList<SettingSpec> &specs();
    static const SettingSpec *spec(const QString &key);

    QVariant value(const QString &key) const;
    QJsonValue json(const QString &key) const;
    // checked as Arke reads it; true when the value changed. An unknown key is refused
    bool set(const QString &key, const QVariant &value);
    bool isDefault(const QString &key) const;
    bool reset(const QString &key);
    // every setting back to its default except the user's own lists and what reaches outside the window
    // (reset.rs reset_all: "Reset all" keeps them); the keys that changed
    QStringList resetAll();
    QStringList changedKeys() const;

    // a backup (settings/export.rs): the settings with the export mark, and reading one back. On a file that is not a
    // HX-Erabu (or Arke) settings export, nothing changes and error says why
    QJsonObject exportJson() const;
    QStringList importJson(const QJsonObject &o, QString *error);

    bool save();
    bool readOnly() const { return m_readOnly; }
    // there was no settings file: the very first run (Arke workspace/welcome.rs:9, the welcome page opens by itself)
    bool firstRun() const { return m_firstRun; }
    QString path() const { return m_file.path(); }
    static constexpr int schema = 1;
    static constexpr const char *exportMark = "hx_erabu_settings_export"; // EXPORT_MARK (export.rs:61)
    static constexpr const char *arkeExportMark = "arke_settings_export";

    // the normalized form of a value for this spec, or an undefined QJsonValue when it cannot be read
    static QJsonValue normalize(const SettingSpec &s, const QJsonValue &v);

private:
    hxui::update::StateFile m_file;
    QJsonObject m_values; // only the keys off their default
    bool m_readOnly = false;
    bool m_firstRun = false;
};

} // namespace erabu
