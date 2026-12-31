// The password vault ("解压密码嗅探加记忆") for QML: the switch, and the remembered passwords as a list the
// settings page shows (masked password, the user's note, where it worked, how often), with remove / add /
// import / export. The engine's PasswordVault keeps the data and does the sniffing; this is only its face.
#pragma once

#include "archive/ArchiveEngine.h"

#include <QAbstractListModel>
#include <QQmlEngine>

namespace erabu {

class Vault : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(QString storeName READ storeName NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    // "" or why nothing can be changed: "newer" (a newer HX-Erabu wrote it), "unreadable" (a keyring secret that
    // does not parse)
    Q_PROPERTY(QString readOnly READ readOnly NOTIFY changed)

public:
    enum Roles { PasswordRole = Qt::UserRole + 1, NoteRole, WhereRole, SuccessesRole, LastUsedRole, AddedRole };

    // vault nullptr: the engine's vault; tests pass their own. Not default constructible on purpose, so QML takes
    // the instance main() sets through create() instead of building a second one (see FileActions)
    explicit Vault(archive::PasswordVault *vault, QObject *parent = nullptr);
    static void setInstance(Vault *v);
    static Vault *create(QQmlEngine *, QJSEngine *);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool enabled() const;
    void setEnabled(bool on);
    QString storeName() const;
    QString readOnly() const { return vault().readOnlyReason(); }
    int count() const { return int(m_records.size()); }

    Q_INVOKABLE void reload();
    Q_INVOKABLE void add(const QString &password, const QString &note);
    Q_INVOKABLE void remove(int row);
    // a local path or file:// URL; .txt = one "password<TAB>note" per line, else JSON. Returns records added / ok
    Q_INVOKABLE int importFrom(const QString &file);
    Q_INVOKABLE bool exportTo(const QString &file);

signals:
    void enabledChanged();
    void changed();

private:
    archive::PasswordVault &vault() const { return m_vault ? *m_vault : archive::PasswordVault::instance(); }
    archive::PasswordVault *m_vault;
    QList<archive::VaultRecord> m_records;
};

} // namespace erabu
