#include "ListStatus.h"

#include "ListText.h"

#include <QDateTime>

namespace erabu {

ListStatus::ListStatus(QObject *parent) : QObject(parent) {}

void ListStatus::setModel(FolderModel *m)
{
    if (m == m_model)
        return;
    for (auto &c : m_conns)
        disconnect(c);
    m_model = m;
    if (m) {
        m_conns[0] = connect(m, &FolderModel::countChanged, this, &ListStatus::update);
        m_conns[1] = connect(m, &FolderModel::loadingChanged, this, &ListStatus::update);
        m_conns[2] = connect(m, &FolderModel::totalsChanged, this, &ListStatus::update);
        // status_total.rs:16: "Leaving the folder, or searching, hides it again, and stops the walk"
        m_conns[3] = connect(m, &FolderModel::filterTextChanged, this, [this] {
            if (m_model && !m_model->filterText().isEmpty())
                hideTotal();
            update();
        });
        m_conns[4] = connect(m, &FolderModel::folderChanged, this, [this] {
            hideTotal();
            update();
        });
        m_conns[5] = connect(m, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &, const QModelIndex &,
                                                                                  const QList<int> &roles) {
            if (!m_rows.isEmpty() && (roles.isEmpty() || roles.contains(FolderModel::SizeRole)))
                update();
        });
    }
    emit modelChanged();
    update();
}

void ListStatus::setRows(const QVariantList &rows)
{
    if (rows == m_rows)
        return;
    m_rows = rows;
    emit rowsChanged();
    update();
}

void ListStatus::setHiddenKey(const QString &k)
{
    if (k == m_hiddenKey)
        return;
    m_hiddenKey = k;
    update();
}

bool ListStatus::totalAvailable() const
{
    // status_total.rs:50-56: in a folder that is listed, not while searching
    return m_model && !m_model->loading() && m_model->error().isEmpty() && !m_model->folder().isEmpty()
           && m_model->filterText().isEmpty();
}

void ListStatus::hideTotal()
{
    if (!m_totalShown)
        return;
    m_totalShown = false;
    if (m_model)
        m_model->stopTotal();
}

void ListStatus::setTotalShown(bool on)
{
    if (on && !totalAvailable())
        on = false;
    if (on == m_totalShown)
        return;
    if (!on) {
        hideTotal(); // another click hides it and stops the walk
        update();
        return;
    }
    m_totalShown = true;
    if (m_model)
        m_model->folderTotal(true); // the walk of the subfolders starts on the click
    update();
}

void ListStatus::update()
{
    QString info, selection;
    if (m_model && m_model->error().isEmpty()) {
        listtext::FolderInfo f;
        f.shown = m_model->rowCount();
        f.listed = m_model->listedCount();
        f.filtering = !m_model->filterText().isEmpty();
        f.hidden = m_model->hiddenCount();
        f.hiddenKey = m_hiddenKey;
        f.loading = m_model->loading();
        if (m_totalShown) {
            const QVariantMap t = m_model->folderTotal(false);
            f.totalShown = true;
            f.totalFiles = t.value(QStringLiteral("files")).toLongLong();
            f.hasFolders = t.value(QStringLiteral("hasFolders")).toBool();
            const QString state = t.value(QStringLiteral("state")).toString();
            f.totalState = state == QLatin1String("known") ? 2 : state == QLatin1String("computing") ? 1 : 0;
            f.total = t.value(QStringLiteral("total")).toLongLong();
        }
        info = listtext::folderInfo(f);
        if (!m_rows.isEmpty()) {
            const QVariantMap t = m_model->totals(m_rows);
            listtext::SelectionInfo s;
            s.count = t.value(QStringLiteral("count")).toLongLong();
            s.bytes = t.value(QStringLiteral("bytes")).toLongLong();
            s.unsized = m_model->folderSizes() ? 0 : t.value(QStringLiteral("unsized")).toLongLong();
            s.computing = t.value(QStringLiteral("computing")).toLongLong();
            const qint64 m = t.value(QStringLiteral("modified")).toLongLong(), c = t.value(QStringLiteral("created")).toLongLong();
            if (m)
                s.modified = QDateTime::fromMSecsSinceEpoch(m);
            if (c)
                s.created = QDateTime::fromMSecsSinceEpoch(c);
            selection = listtext::selectionInfo(s, QDateTime::currentDateTime());
        }
    }
    if (info == m_info && selection == m_selection)
        return;
    m_info = info;
    m_selection = selection;
    emit textsChanged();
}

} // namespace erabu
