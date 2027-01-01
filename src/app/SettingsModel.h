// The rows of one Settings page, or of a search over every page (Arke's settings_panel: draw_page and search.rs), for
// qml/components/settings: each row carries what SettingsRegistry says of it. The values themselves are Prefs'.
#pragma once

#include <QAbstractListModel>
#include <QVariantList>
#include <qqmlintegration.h>

namespace erabu {

struct SettingsRowDef;

class SettingsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString page READ page WRITE setPage NOTIFY pageChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QVariantList pages READ pages CONSTANT)
public:
    enum Role {
        KeyRole = Qt::UserRole + 1, KindRole, TitleRole, DescRole, SubRole, GroupRole, GroupTitleRole, GroupStartRole,
        SettingRole, ChoicesRole, InEffectRole, OwnerRole, ArkeLineRole, PageRole, PageTitleRole
    };
    explicit SettingsModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString page() const { return m_page; }
    void setPage(const QString &p);
    QString query() const { return m_query; }
    void setQuery(const QString &q);
    // [{id, title, icon}] in the order the category list shows them (PAGES, registry.rs:61-117)
    static QVariantList pages();
    Q_INVOKABLE QVariantMap rowAt(int i) const;
    Q_INVOKABLE int indexOfKey(const QString &key) const;

signals:
    void pageChanged();
    void queryChanged();
    void countChanged();

private:
    void rebuild();
    QString m_page = QStringLiteral("General");
    QString m_query;
    QList<const SettingsRowDef *> m_rows;
};

} // namespace erabu
