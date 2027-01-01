#include "UndoStack.h"

#include <QCoreApplication>

#include <algorithm>

namespace erabu {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("UndoStack", text);
}

} // namespace

quint64 UndoStack::push(const QString &verb, const QList<UndoOp> &ops, bool fresh, const QString &title, quint64 job)
{
    if (fresh)
        clearRedo();
    m_undo.append({++m_nextId, verb, ops, title, job, false});
    return m_nextId;
}

quint64 UndoStack::pushBlocked(const QString &verb)
{
    clearRedo();
    m_undo.append({++m_nextId, verb, {}, {}, 0, true});
    return m_nextId;
}

void UndoStack::block(quint64 id, const QString &verb)
{
    const auto at = std::partition_point(m_undo.begin(), m_undo.end(), [id](const Entry &e) { return e.id < id; });
    m_undo.insert(at, {id, verb, {}, {}, 0, true});
}

bool UndoStack::has(quint64 id) const
{
    return std::any_of(m_undo.begin(), m_undo.end(), [id](const Entry &e) { return e.id == id && !e.blocked; });
}

bool UndoStack::isBlocked(quint64 id) const
{
    return std::any_of(m_undo.begin(), m_undo.end(), [id](const Entry &e) { return e.id == id && e.blocked; });
}

const UndoStack::Entry *UndoStack::last() const
{
    return m_undo.isEmpty() ? nullptr : &m_undo.constLast();
}

const UndoStack::Entry *UndoStack::byJob(quint64 job) const
{
    for (const Entry &e : m_undo) {
        if (job && e.job == job && !e.blocked)
            return &e;
    }
    return nullptr;
}

UndoStack::Outcome UndoStack::take(quint64 id, Entry *out)
{
    const auto it = std::find_if(m_undo.begin(), m_undo.end(), [id](const Entry &e) { return e.id == id; });
    if (it == m_undo.end())
        return Outcome::Nothing;
    if (it->blocked)
        return Outcome::Blocked;
    if (out)
        *out = *it;
    m_undo.erase(it);
    return Outcome::Done;
}

UndoStack::Outcome UndoStack::takeLast(Entry *out)
{
    return m_undo.isEmpty() ? Outcome::Nothing : take(m_undo.constLast().id, out);
}

quint64 UndoStack::pushRedo(const QString &verb, const QList<UndoOp> &ops, const QString &title, quint64 job)
{
    m_redo.append({++m_nextRedo, verb, ops, title, job, false});
    return m_nextRedo;
}

bool UndoStack::hasRedo(quint64 id) const
{
    return std::any_of(m_redo.begin(), m_redo.end(), [id](const Entry &e) { return e.id == id; });
}

const UndoStack::Entry *UndoStack::lastRedo() const
{
    return m_redo.isEmpty() ? nullptr : &m_redo.constLast();
}

const UndoStack::Entry *UndoStack::redoByJob(quint64 job) const
{
    for (const Entry &e : m_redo) {
        if (job && e.job == job)
            return &e;
    }
    return nullptr;
}

bool UndoStack::takeRedo(quint64 id, Entry *out)
{
    const auto it = std::find_if(m_redo.begin(), m_redo.end(), [id](const Entry &e) { return e.id == id; });
    if (it == m_redo.end())
        return false;
    if (out)
        *out = *it;
    m_redo.erase(it);
    return true;
}

bool UndoStack::takeLastRedo(Entry *out)
{
    return !m_redo.isEmpty() && takeRedo(m_redo.constLast().id, out);
}

void UndoStack::clearRedo()
{
    m_redo.clear();
}

QString UndoStack::undoText() const
{
    const Entry *e = last();
    return e ? tr("撤销“%1”").arg(e->verb) : QString();
}

QString UndoStack::redoText() const
{
    const Entry *e = lastRedo();
    return e ? tr("重做“%1”").arg(e->verb) : QString();
}

QString UndoStack::nothingToUndo()
{
    return tr("没有可撤销的操作");
}

QString UndoStack::blockedText()
{
    return tr("上一个操作无法撤销，因此没有撤销任何操作");
}

QString UndoStack::nothingToRedo()
{
    return tr("没有可重做的操作");
}

} // namespace erabu
