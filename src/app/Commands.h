// Commands: Arke's commands (CommandList, commands.rs) for QML. It lists them for Settings › Keyboard shortcuts and the
// command palette, says which keys each has now (the user's or the defaults, in Qt's spelling for Shortcut), records
// new keys, and runs one: run(id) emits triggered(id), which the window (qml/Main.qml) hands to what does it. The
// window tells it which commands HX-Erabu can run (available); the palette lists only those, as Arke's lists the
// commands that exist. Recently run commands go first in the palette (recent_commands, RECENT_MAX 8, commands.rs:79-80)
// while "Remember commands you run" is on (remember_commands).
#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

namespace erabu {

class Prefs;

class Commands : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QStringList available READ available WRITE setAvailable NOTIFY availableChanged)
    Q_PROPERTY(int revision READ revision NOTIFY keysChanged) // bumps when any command's keys change
    Q_PROPERTY(int count READ rowCount NOTIFY availableChanged)
public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, KeysRole, KeyTextRole, DefaultKeysRole, ChangedRole, AvailableRole, GlobalRole, ArkeLineRole };
    explicit Commands(Prefs *prefs, QObject *parent = nullptr);
    static Commands *create(QQmlEngine *, QJSEngine *);
    static void setInstance(Commands *c);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QStringList available() const { return m_available; }
    void setAvailable(const QStringList &ids);
    int revision() const { return m_revision; }

    // the command's keys now, in Qt's spelling ("Ctrl+Shift+P"), for Shortcut.sequences
    Q_INVOKABLE QStringList sequences(const QString &id) const;
    // what the window binds for it: its keys, and a Shift+digit key also by its symbol (Ctrl+Shift+1 and Ctrl+!), as
    // some layouts deliver the shifted digit; one Shortcut holds both, so the two never meet as an ambiguous key
    Q_INVOKABLE QStringList bindings(const QString &id) const;
    // the first of them as the palette and tooltips show it ("" when it has none); with_key (commands.rs) joins it
    Q_INVOKABLE QString keyText(const QString &id) const;
    Q_INVOKABLE QString name(const QString &id) const;
    // the commands (available or not) that have this key now, other than exceptId
    Q_INVOKABLE QStringList holders(const QString &qtKey, const QString &exceptId = {}) const;
    // the keys of id become these (Qt spelling); a key another command had is taken from it (shortcuts.take)
    Q_INVOKABLE void setKeys(const QString &id, const QStringList &qtKeys);
    Q_INVOKABLE void addKey(const QString &id, const QString &qtKey);
    Q_INVOKABLE void removeKey(const QString &id, const QString &qtKey);
    Q_INVOKABLE void resetKeys(const QString &id);
    Q_INVOKABLE void resetAllKeys();
    Q_INVOKABLE bool isChanged(const QString &id) const;
    // the palette's list: [{id, name, key}] of the available commands, the recently run first
    Q_INVOKABLE QVariantList paletteCommands() const;
    Q_INVOKABLE void run(const QString &id);
    // a key press as the shortcuts page records it ("Ctrl+Shift+K"); "" for a modifier alone
    Q_INVOKABLE static QString keyOf(int key, int modifiers);

signals:
    void availableChanged();
    void keysChanged();
    void triggered(const QString &id);

private:
    QJsonObject overrides() const;
    void setOverrides(const QJsonObject &o);
    Prefs *m_prefs;
    QStringList m_available;
    int m_revision = 0;
};

} // namespace erabu
