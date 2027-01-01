// The status row's texts for one list (Arke crates/app/src/explorer/status_chip.rs): the folder's item count, the
// hidden items, the folder's own size once asked for by a click on the count (status_total.rs), and with a selection
// how many are selected, their size and for one item its dates. One per list (each pane has its own): give it the
// list's FolderModel and selected rows; qml/components/list/StatusBar.qml draws it.
#pragma once

#include "FolderModel.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace erabu {

class ListStatus : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // a FolderModel (QObject here: the core types are not registered with QML)
    Q_PROPERTY(QObject *model READ modelObject WRITE setModelObject NOTIFY modelChanged)
    Q_PROPERTY(QVariantList rows READ rows WRITE setRows NOTIFY rowsChanged)
    // the key that shows hidden items, for the hint ("" for none)
    Q_PROPERTY(QString hiddenKey READ hiddenKey WRITE setHiddenKey NOTIFY textsChanged)
    // the folder's size after the count (status_total.rs), toggled by a click on the count
    Q_PROPERTY(bool totalShown READ totalShown WRITE setTotalShown NOTIFY textsChanged)
    Q_PROPERTY(bool totalAvailable READ totalAvailable NOTIFY textsChanged)
    Q_PROPERTY(QString info READ info NOTIFY textsChanged)
    Q_PROPERTY(QString selection READ selection NOTIFY textsChanged)

public:
    explicit ListStatus(QObject *parent = nullptr);

    FolderModel *model() const { return m_model; }
    void setModel(FolderModel *m);
    QObject *modelObject() const { return m_model; }
    void setModelObject(QObject *o) { setModel(qobject_cast<FolderModel *>(o)); }
    QVariantList rows() const { return m_rows; }
    void setRows(const QVariantList &rows);
    QString hiddenKey() const { return m_hiddenKey; }
    void setHiddenKey(const QString &k);
    bool totalShown() const { return m_totalShown; }
    void setTotalShown(bool on);
    bool totalAvailable() const;
    QString info() const { return m_info; }
    QString selection() const { return m_selection; }

    Q_INVOKABLE void toggleTotal() { setTotalShown(!m_totalShown); }

signals:
    void modelChanged();
    void rowsChanged();
    void textsChanged();

private:
    void update();

    QPointer<FolderModel> m_model;
    QVariantList m_rows;
    QString m_hiddenKey = QStringLiteral("Ctrl+H");
    void hideTotal();
    bool m_totalShown = false;
    QString m_info;
    QString m_selection;
    QMetaObject::Connection m_conns[6];
};

} // namespace erabu
