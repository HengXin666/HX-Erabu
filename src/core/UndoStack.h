// Undo and redo of file operations (Arke crates/app/src/explorer/ops/undo.rs): the history of what was done, global
// across tabs and panes, kept until the program quits. Every entry has an id of its own that is never used again, so an
// 撤销 button on a toast or in the task panel undoes exactly that operation, even after newer ones. A new operation
// (anything but a redo) clears what can be redone. An operation that can't be undone stays as a blocked entry, so
// Ctrl+Z says so instead of undoing the one before it. No files are touched here: the entries hold the steps
// (UndoOp) a job runs
#pragma once

#include "FileJob.h"

#include <QList>
#include <QString>

#include <optional>

namespace erabu {

class UndoStack
{
public:
    struct Entry
    {
        quint64 id = 0;
        QString verb;          // the operation, in Arke's words (op.*): 复制, 移动, 移到回收站, 重命名, 新建文件夹 …
        QList<UndoOp> ops;     // what undoes it (undo) or does it again (redo)
        QString title;         // the job's title, for 撤销 “…” in the task panel
        quint64 job = 0;       // the task row it came from
        bool blocked = false;  // it can't be undone (undo.rs:47-49)
    };
    enum class Outcome { Done, Nothing, Blocked };

    // records an operation and returns its id; `fresh` (anything but a redo) clears the redo stack (undo.rs:74-100)
    quint64 push(const QString &verb, const QList<UndoOp> &ops, bool fresh = true, const QString &title = {}, quint64 job = 0);
    // an operation that can't be undone: until a newer one, Ctrl+Z says so and undoes nothing older (undo.rs:134-139)
    quint64 pushBlocked(const QString &verb);
    // the entry `id`, taken to be undone, turned out not to be: back in its place, blocked (undo.rs:141-147)
    void block(quint64 id, const QString &verb);
    bool has(quint64 id) const;        // can still be undone
    bool isBlocked(quint64 id) const;
    const Entry *last() const;         // what the next Ctrl+Z undoes
    const Entry *byJob(quint64 job) const;
    // takes entry `id` to undo it: Blocked for a blocked one (it stays), Nothing when it is gone
    Outcome take(quint64 id, Entry *out);
    Outcome takeLast(Entry *out);

    // the redo stack (undo.rs:184-260): what an undone operation does again, newest last
    quint64 pushRedo(const QString &verb, const QList<UndoOp> &ops, const QString &title = {}, quint64 job = 0);
    bool hasRedo(quint64 id) const;
    const Entry *lastRedo() const;
    const Entry *redoByJob(quint64 job) const;
    bool takeRedo(quint64 id, Entry *out);
    bool takeLastRedo(Entry *out);
    void clearRedo();

    int size() const { return int(m_undo.size()); }
    int redoSize() const { return int(m_redo.size()); }
    // 撤销“移动” / 重做“移动” (menus.yml menu.undo_op, menu.redo_op); empty when there is none
    QString undoText() const;
    QString redoText() const;
    // the messages of undo.nothing, undo.blocked, redo.nothing (operations.yml)
    static QString nothingToUndo();
    static QString blockedText();
    static QString nothingToRedo();

private:
    QList<Entry> m_undo;
    QList<Entry> m_redo;
    quint64 m_nextId = 0;
    quint64 m_nextRedo = 0;
};

} // namespace erabu
