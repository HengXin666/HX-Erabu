#include "SettingsModel.h"

#include "SettingsRegistry.h"

namespace erabu {

SettingsModel::SettingsModel(QObject *parent)
    : QAbstractListModel(parent)
{
    rebuild();
}

int SettingsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant SettingsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const SettingsRowDef &r = *m_rows.at(index.row());
    switch (role) {
    case KeyRole: return r.key;
    case KindRole: return r.kind;
    case TitleRole: return r.title;
    case DescRole: return r.desc;
    case SubRole: return r.sub;
    case GroupRole: return r.group;
    case GroupTitleRole: return SettingsRegistry::groupTitle(r.group);
    case GroupStartRole: {
        // a search lists hits without their groups; a page draws a heading over each group's first row
        if (!m_query.isEmpty())
            return index.row() == 0 || m_rows.at(index.row() - 1)->page != r.page;
        return index.row() == 0 || m_rows.at(index.row() - 1)->group != r.group;
    }
    case SettingRole: return r.setting;
    case ChoicesRole: {
        QVariantList out;
        for (const auto &[value, label] : r.choices)
            out.append(QVariantMap{{QStringLiteral("value"), value}, {QStringLiteral("label"), label}});
        return out;
    }
    case InEffectRole: return SettingsRegistry::inEffect(r);
    case OwnerRole: return r.owner;
    case ArkeLineRole: return r.arkeLine;
    case PageRole: return r.page;
    case PageTitleRole:
        for (const SettingsPageDef &p : SettingsRegistry::pages())
            if (p.id == r.page)
                return p.title;
        return QString();
    }
    return {};
}

QHash<int, QByteArray> SettingsModel::roleNames() const
{
    return {{KeyRole, "key"},          {KindRole, "kind"},         {TitleRole, "title"},        {DescRole, "desc"},
            {SubRole, "sub"},          {GroupRole, "group"},       {GroupTitleRole, "groupTitle"},
            {GroupStartRole, "groupStart"}, {SettingRole, "setting"}, {ChoicesRole, "choices"},
            {InEffectRole, "inEffect"}, {OwnerRole, "owner"},       {ArkeLineRole, "arkeLine"}, {PageRole, "page"},
            {PageTitleRole, "pageTitle"}};
}

void SettingsModel::setPage(const QString &p)
{
    if (p == m_page)
        return;
    m_page = p;
    emit pageChanged();
    rebuild();
}

void SettingsModel::setQuery(const QString &q)
{
    if (q == m_query)
        return;
    m_query = q;
    emit queryChanged();
    rebuild();
}

void SettingsModel::rebuild()
{
    beginResetModel();
    m_rows = m_query.trimmed().isEmpty() ? SettingsRegistry::rowsOf(m_page) : SettingsRegistry::search(m_query);
    endResetModel();
    emit countChanged();
}

QVariantList SettingsModel::pages()
{
    QVariantList out;
    for (const SettingsPageDef &p : SettingsRegistry::shownPages())
        out.append(QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("title"), p.title}, {QStringLiteral("icon"), p.icon}});
    return out;
}

QVariantMap SettingsModel::rowAt(int i) const
{
    QVariantMap m;
    const QHash<int, QByteArray> roles = roleNames();
    for (auto it = roles.begin(); it != roles.end(); ++it)
        m.insert(QString::fromLatin1(it.value()), data(index(i), it.key()));
    return m;
}

int SettingsModel::indexOfKey(const QString &key) const
{
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows.at(i)->key == key)
            return i;
    return -1;
}

} // namespace erabu
