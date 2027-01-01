// Name conflicts of a copy or move, settled before anything runs, as Arke settles them (crates/app/src/explorer/
// conflicts.rs, conflict_dialog.rs): the job first reads what its destination holds (scanConflicts: a folder meeting a
// folder of its name merges without a question, and the names inside are checked the same way at any depth); every
// other item whose name is taken is a Conflict, listed in one dialog for the whole operation with both sides' size and
// modified date and the newer marked, and a choice per item (保留两者, 替换, 跳过) plus 全部… buttons. A file against a
// file may be replaced; anything against a folder (or with a link) only kept as both or skipped. A copy into the
// item's own folder keeps both without asking; a move into it has nothing to do.
//
// ConflictResolver is the dialog's state (the list model, the keys' row, the choices) and gives the job its answers
// (decisions): what it doesn't say is 保留两者 (conflicts.rs choice()). The view only draws it
#pragma once

#include "Conflicts.h"
#include "FileJob.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>

#include <atomic>

namespace erabu {

class ConflictResolver : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(bool merges READ merges NOTIFY changed)
    Q_PROPERTY(int cursor READ cursor WRITE setCursor NOTIFY cursorChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY changed)
    Q_PROPERTY(QString spoken READ spoken NOTIFY spokenChanged)
public:
    enum Role { NameRole = Qt::UserRole + 1, RelRole, IncomingRole, ExistingRole, NewerRole, ChoiceRole, AllowsReplaceRole, DirRole };
    // the choices, in the order the dialog shows them (conflicts.rs:52-55)
    enum Choice { KeepBoth = 0, Replace = 1, Skip = 2 };
    Q_ENUM(Choice)

    explicit ConflictResolver(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // puts the question of job `job` (the conflicts of a copy or move into dest); the one open waits first
    void ask(quint64 job, const QString &dest, const QList<Conflict> &conflicts);
    bool isOpen() const { return m_open; }
    quint64 job() const { return m_job; }
    QString title() const;
    QString text() const; // conflict.one / conflict.many
    bool merges() const;  // some conflicts sit in merged folders (conflict.merged)
    int cursor() const { return m_cursor; }
    void setCursor(int row);
    QString spoken() const { return m_spoken; }

    // the item's choice; one it doesn't allow (替换 for a file against a folder) is not taken (conflict_dialog.rs:439-457)
    Q_INVOKABLE void choose(int row, int choice);
    Q_INVOKABLE void chooseAtCursor(int choice) { choose(m_cursor, choice); }
    // Left / Right: the choice before or after the row's own, past one it doesn't allow (conflict_dialog.rs:472-499)
    Q_INVOKABLE void step(int row, int by);
    // every row takes `choice`; a row that doesn't allow it keeps its own (conflict_dialog.rs:501-520)
    Q_INVOKABLE void chooseAll(int choice);
    // Up / Down / Home / End (conflict_dialog.rs:394-437)
    Q_INVOKABLE void moveCursor(int by);
    // 继续 (Enter): the job goes on with the choices shown; 取消 (Esc): nothing runs
    Q_INVOKABLE void proceed();
    Q_INVOKABLE void cancel();
    // the job `job` was cancelled (in the task panel) meanwhile: its question goes
    void drop(quint64 job);

    // the answers: target -> choice, one per conflict (what a conflict doesn't allow is kept as both)
    QHash<QString, ConflictChoice> decisions() const;
    static QString choiceName(int choice);

signals:
    void changed();
    void cursorChanged();
    void spokenChanged();
    // the job's answer: ok false is 取消
    void answered(quint64 job, bool ok, const QHash<QString, erabu::ConflictChoice> &decisions);

private:
    struct Row
    {
        Conflict c;
        int choice = KeepBoth;
    };
    struct Waiting
    {
        quint64 job;
        QString dest;
        QList<Conflict> conflicts;
    };
    void openNext();
    void say(const QString &text);
    QList<Row> m_rows;
    QList<Waiting> m_waiting;
    QString m_dest;
    quint64 m_job = 0;
    bool m_open = false;
    int m_cursor = 0;
    QString m_spoken;
};

} // namespace erabu
