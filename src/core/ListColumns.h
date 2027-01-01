// The Details view's columns as Arke has them (crates/app/src/prefs.rs:66-94 Col, 143-287 COLUMNS, 503-600
// FolderColumns; crates/app/src/explorer/details.rs): Name first, then the columns shown in the order the user put
// them, each with the width the user gave it or its own. Which are shown, their order and widths are the folder's
// own once changed there (folder_views.rs, #732 #1020: a folder that never had them follows the app-wide ones).
// State only: the header (qml/components/list/DetailsHeader.qml) draws it and calls back. One per list, so each
// pane of a window has its own.
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVariantList>

namespace erabu {

class ListColumns : public QObject
{
    Q_OBJECT
    // the columns after Name, left to right: { key, title, width, right, sortKey, role, subtleRole, mono, movable }
    Q_PROPERTY(QVariantList columns READ columns NOTIFY changed)
    // every column that can be switched on or off, in Arke's order: { key, title, shown } (the header's menu)
    Q_PROPERTY(QVariantList switchable READ switchable NOTIFY changed)
    // the Name column's width the user gave it; 0: it follows the pane (layout.rs:103-117)
    Q_PROPERTY(int nameWidth READ nameWidth NOTIFY changed)
    Q_PROPERTY(bool orderIsDefault READ orderIsDefault NOTIFY changed)
    // a zip's own columns after the others (prefs.rs:89-93 Packed, Ratio; Col::OF_ZIP)
    Q_PROPERTY(bool archive READ archive WRITE setArchive NOTIFY changed)
    // the two sides' folders compared (Picker.comparing): the mark column after the others
    Q_PROPERTY(bool comparing READ comparing WRITE setComparing NOTIFY changed)

public:
    struct Def
    {
        const char *key;
        const char *title;   // Arke's zh-CN header label
        int width;           // default width (crates/ui/src/theme.rs:629-644)
        bool right;          // cells at the right edge (numbers)
        const char *sortKey; // what a click on it sorts by ("" none)
        const char *role;    // the FolderModel role its cells show
        bool switchable;     // shown or hidden from the header's menu; false: Name and a zip's own
        bool shownByDefault;
    };
    static const QList<Def> &defs();
    static const Def *def(const QString &key);
    // prefs.rs:354-369 Col::MOVABLE: the switchable columns in Arke's order with Size last
    static QStringList defaultOrder();
    // prefs.rs:503-510 Col::clamp
    static int clampWidth(const QString &key, int width);

    explicit ListColumns(QObject *parent = nullptr);

    QVariantList columns() const;
    QVariantList switchable() const;
    int nameWidth() const { return m_widths.value(QStringLiteral("name")); }
    bool orderIsDefault() const { return m_order == defaultOrder(); }
    bool archive() const { return m_archive; }
    void setArchive(bool on);
    bool comparing() const { return m_comparing; }
    void setComparing(bool on);

    QStringList order() const { return m_order; }
    bool isShown(const QString &key) const;
    // the width drawn (the user's or the default); Name: 0 while it follows the pane
    Q_INVOKABLE int width(const QString &key) const;

    // the header's menu (crates/app/src/explorer/menu/build.rs:1184-1225; menu/commands.rs:364-396)
    Q_INVOKABLE void toggle(const QString &key);
    Q_INVOKABLE void resetOrder();
    // a header dropped on `target` (details.rs:504-522 move_column, prefs.rs:860-890 reordered / placed): `moved`
    // takes target's place, the others keep theirs; Name stays first
    Q_INVOKABLE void move(const QString &moved, const QString &target);
    // where the drop line goes for `moved` over `target` (details.rs:852-862 drop_side): 1 its right edge, -1 its left
    // edge, 0 none (on itself, or a column outside the order)
    Q_INVOKABLE int dropSide(const QString &moved, const QString &target) const;
    // a divider dragged (header.rs:188-255) or fitted; width < 0: back to its own width. Clamped as Arke clamps
    Q_INVOKABLE void setWidth(const QString &key, int width);
    // several widths at once ("Size all columns to fit", header.rs:139-160), one save
    Q_INVOKABLE void setWidths(const QVariantMap &widths);

    QJsonObject toJson() const;   // { shown: [...], order: [...], widths: { key: px } } as folder_views.rs stores them
    void fromJson(const QJsonObject &o); // unknown keys dropped; an empty object is the defaults

signals:
    void changed();
    void edited(); // the user changed them: remember them for the folder shown

private:
    QStringList m_order;              // switchable keys, left to right
    QStringList m_shown;              // the switched-on ones
    QHash<QString, int> m_widths;     // the user's widths
    bool m_archive = false;
    bool m_comparing = false;
};

} // namespace erabu
