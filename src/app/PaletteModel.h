// The Ctrl+T "go to" box and, with ">" typed (Ctrl+Shift+P), the command palette (Arke crates/app/src/palette.rs and
// workspace/palette_overlay.rs). Folder mode lists, for the query: with nothing typed the current folder first
// ("在当前文件夹打开新标签页"); a typed web address or path first ("前往此路径"); then the open tabs, the recent folders
// and the places, fuzzy-ranked as paths (rankPaths), at most MAX_ROWS 8 rows. Command mode lists the commands
// (Commands.paletteCommands: the recently run first) matching the text after ">", at most COMMAND_ROWS 10. The file
// system is never touched; navigation deals with missing paths.
//
// Recent folders are kept as Arke keeps them (session_state.rs: `recent`, RECENT_MAX 50, settings.rs:49-50), in
// $XDG_STATE_HOME/hx-erabu/session.json, and only while "Remember folders you visit" is on (remember_folders).
#pragma once

#include "update/state_file.h"

#include <QAbstractListModel>
#include <QVariantList>
#include <qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

namespace erabu {

class Prefs;
class Commands;

class PaletteModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool commandMode READ commandMode NOTIFY queryChanged)
    Q_PROPERTY(int highlighted READ highlighted WRITE setHighlighted NOTIFY highlightedChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY rowsChanged)
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY currentChanged)
    // [{path, label, icon}] the places the sidebar lists (Picker's favorites, this PC, network)
    Q_PROPERTY(QVariantList places READ places WRITE setPlaces NOTIFY placesChanged)
    // [{index, path}] the other open tabs, when the window has tabs
    Q_PROPERTY(QVariantList tabs READ tabs WRITE setTabs NOTIFY tabsChanged)
    Q_PROPERTY(QStringList recent READ recent NOTIFY recentChanged)
public:
    enum Role { LabelRole = Qt::UserRole + 1, NameRole, ParentRole, NameMarksRole, ParentMarksRole, SourceRole, TagRole,
                IconRole, TargetRole, CommandIdRole };
    PaletteModel(Prefs *prefs, Commands *commands, const QString &sessionFile, QObject *parent = nullptr);
    static PaletteModel *create(QQmlEngine *, QJSEngine *);
    static void setInstance(PaletteModel *m);
    static QString defaultSessionFile();
    static bool looksLikePath(const QString &query);
    static bool webAddress(const QString &query);
    // the byte... QChar offset where the name starts and where the parent ends (split_label, palette.rs:480-487)
    static QPair<int, int> splitLabel(const QString &label);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString query() const { return m_query; }
    void setQuery(const QString &q);
    bool commandMode() const { return m_query.trimmed().startsWith(u'>'); }
    int highlighted() const { return m_highlighted; }
    void setHighlighted(int i);
    QString current() const { return m_current; }
    void setCurrent(const QString &c);
    QVariantList places() const { return m_places; }
    void setPlaces(const QVariantList &p);
    QVariantList tabs() const { return m_tabs; }
    void setTabs(const QVariantList &t);
    QStringList recent() const { return m_recent; }

    // the folder shown now: put first on the recent list (remember_folders)
    Q_INVOKABLE void visited(const QString &folder);
    Q_INVOKABLE void forgetRecent();
    Q_INVOKABLE void up();
    Q_INVOKABLE void down();
    // the highlighted row as {source, target, command}; chosen() is emitted with it (PaletteEvent::Chosen)
    Q_INVOKABLE QVariantMap choose(bool split = false);
    // Ctrl+Shift+P: ">" in the box, as if typed (enter_commands)
    Q_INVOKABLE void enterCommands() { setQuery(QStringLiteral(">")); }
    Q_INVOKABLE void refresh() { rebuild(); }

signals:
    void queryChanged();
    void highlightedChanged();
    void rowsChanged();
    void currentChanged();
    void placesChanged();
    void tabsChanged();
    void recentChanged();
    void chosen(const QString &source, const QString &target, bool split);

private:
    struct Row
    {
        QString label, source, icon, target, command, key;
        QList<QPair<int, int>> marks;
    };
    void rebuild();
    void saveRecent();
    Prefs *m_prefs;
    Commands *m_commands;
    hxui::update::StateFile m_session;
    QString m_query, m_current;
    QVariantList m_places, m_tabs;
    QStringList m_recent;
    QList<Row> m_rows;
    int m_highlighted = 0;
};

} // namespace erabu
