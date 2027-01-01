// Prefs: the user's settings (SettingsStore, Arke's settings.json fields) for QML, one property per field, bindable and
// writable: `Prefs.theme`, `Prefs.show_hidden = true`. A write is checked as Arke reads the file (an unknown enum value
// or a value out of range is refused, the property keeps its value) and saved 500 ms after the last change (SAVE_DELAY,
// crates/app/src/settings.rs:47), on quit at the latest. Resets, the backup and the settings file are the Settings
// page's (reset.rs, settings/export.rs, about.rs).
#pragma once

#include "SettingsStore.h"

#include <QJsonObject>
#include <QQmlPropertyMap>
#include <QTimer>
#include <qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

namespace erabu {

class Prefs : public QQmlPropertyMap
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int changedCount READ changedCount NOTIFY anyChanged)
    Q_PROPERTY(bool readOnly READ readOnly CONSTANT)
    // no settings file when HX-Erabu started (welcome.rs:9: the welcome page is then the first tab); never in --shot
    // or --self-test, which start from a settings file of their own that is not there yet (HX_ERABU_NO_WELCOME)
    Q_PROPERTY(bool firstRun READ firstRun CONSTANT)
public:
    explicit Prefs(const QString &file, QObject *parent = nullptr);
    ~Prefs() override;
    static Prefs *create(QQmlEngine *, QJSEngine *);
    static void setInstance(Prefs *p);
    static Prefs *instance();

    SettingsStore &store() { return m_store; }
    // a write from C++ (the same checks as one from QML)
    Q_INVOKABLE bool set(const QString &key, const QVariant &value);
    Q_INVOKABLE QVariant get(const QString &key) const { return m_store.value(key); }
    Q_INVOKABLE bool isDefault(const QString &key) const { return m_store.isDefault(key); }
    Q_INVOKABLE QVariant defaultOf(const QString &key) const;
    Q_INVOKABLE void reset(const QString &key);
    // "Reset this page": the settings the page's rows hold; the names of what changed (reset.rs)
    Q_INVOKABLE QStringList resetPage(const QString &page);
    Q_INVOKABLE int changedOn(const QString &page) const;
    // "Reset all": everything but the user's own lists and what reaches outside the window
    Q_INVOKABLE QStringList resetAll();
    // the settings as they are, for an undo of a reset or an import (settings.reset_undo, backup.undo)
    Q_INVOKABLE QVariant snapshot() const;
    Q_INVOKABLE void restore(const QVariant &snapshot);
    // a list setting with item in it or not (home_hidden, home_folded)
    Q_INVOKABLE void setInList(const QString &key, const QString &item, bool in);
    Q_INVOKABLE bool inList(const QString &key, const QString &item) const;

    // backup (settings/export.rs): the file written, or "" and error; importFrom answers the keys it changed
    Q_INVOKABLE QString exportTo(const QString &dir);
    Q_INVOKABLE QVariantMap importFrom(const QString &file);
    Q_INVOKABLE QString settingsFile() const { return m_store.path(); }
    int changedCount() const { return int(m_store.changedKeys().size()); }
    bool readOnly() const { return m_store.readOnly(); }
    bool firstRun() const { return m_store.firstRun() && qEnvironmentVariableIsEmpty("HX_ERABU_NO_WELCOME"); }
    // writes now when a change waits
    Q_INVOKABLE void flush();

    // the welcome page's presets, "Where are you coming from?" (onboarding.rs:21-161): id, label and each setting it
    // sets; a setting settings.json does not hold (a list column of another area) is left out
    Q_INVOKABLE static QVariantList presets();
    // sets a preset's settings as their controls in Settings do; returns the keys it changed
    Q_INVOKABLE QStringList applyPreset(const QString &id);

signals:
    void changed(const QString &key);
    void anyChanged();

protected:
    QVariant updateValue(const QString &key, const QVariant &input) override;

private:
    void publish(const QStringList &keys);
    SettingsStore m_store;
    QTimer m_save;
    bool m_migrated = false; // new_tab "home" moved to the home folder on load (#69)
};

} // namespace erabu
