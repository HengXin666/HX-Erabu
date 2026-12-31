#include "Vault.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QUrl>

namespace erabu {

namespace {

QPointer<Vault> g_vault;

QString localPath(const QString &file)
{
    return file.startsWith(QLatin1String("file:")) ? QUrl(file).toLocalFile() : file;
}

} // namespace

Vault::Vault(archive::PasswordVault *vault, QObject *parent) : QAbstractListModel(parent), m_vault(vault)
{
    // records load on reload(), when the settings page opens: the portal service never touches the vault
}

void Vault::setInstance(Vault *v)
{
    g_vault = v;
}

Vault *Vault::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(g_vault, QJSEngine::CppOwnership);
    return g_vault;
}

int Vault::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_records.size());
}

QHash<int, QByteArray> Vault::roleNames() const
{
    return {{PasswordRole, "password"}, {NoteRole, "note"}, {WhereRole, "where"},
            {SuccessesRole, "successes"}, {LastUsedRole, "lastUsed"}, {AddedRole, "added"}};
}

QVariant Vault::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const archive::VaultRecord &r = m_records[index.row()];
    const QLocale loc = QLocale::system();
    switch (role) {
    case PasswordRole: return r.password; // the page masks it until the user asks to see it
    case NoteRole: return r.note;
    case WhereRole: {
        QStringList where;
        for (const QString &f : r.folders.mid(0, 2))
            where.append(QDir::toNativeSeparators(QFileInfo(f).fileName().isEmpty() ? f : QFileInfo(f).fileName()));
        if (!r.names.isEmpty())
            where.append(r.names.first());
        return where.join(QStringLiteral(" · "));
    }
    case SuccessesRole: return r.successes;
    case LastUsedRole: return r.lastUsed.isValid() ? loc.toString(r.lastUsed.toLocalTime(), QLocale::ShortFormat) : QString();
    case AddedRole: return r.added.isValid() ? loc.toString(r.added.toLocalTime(), QLocale::ShortFormat) : QString();
    }
    return {};
}

bool Vault::enabled() const
{
    return vault().enabled();
}

void Vault::setEnabled(bool on)
{
    if (on == enabled())
        return;
    vault().setEnabled(on);
    emit enabledChanged();
}

QString Vault::storeName() const
{
    return vault().storeName();
}

void Vault::reload()
{
    beginResetModel();
    m_records = vault().records();
    endResetModel();
    emit changed();
}

void Vault::add(const QString &password, const QString &note)
{
    if (password.isEmpty())
        return;
    vault().add(password, note);
    reload();
}

void Vault::remove(int row)
{
    if (row < 0 || row >= rowCount())
        return;
    vault().remove(m_records[row].password);
    reload();
}

int Vault::importFrom(const QString &file)
{
    const int n = vault().importFrom(localPath(file));
    reload();
    return n;
}

bool Vault::exportTo(const QString &file)
{
    return vault().exportTo(localPath(file));
}

} // namespace erabu
