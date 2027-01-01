// Archive extractions the user started, as the model TaskPanel shows (roles title, progress, detail, state,
// iconName), plus the one question the engine is waiting on: a password, what to do with a file that already
// exists, or whether to go past a safety limit (bomb ratio / total size). The extract window (`hx-erabu extract
// --gui`) and the file manager share it.
//
// Each task walks Running <-> Paused, Running -> Asking (password / conflict / limit) -> Running, and ends in Done, Failed
// or Cancelled. Questions queue: the panel shows the oldest one (`prompt`), and its answer goes back to that task.
// The engine's job sits behind ExtractTask so tests can script one. Passwords: the engine sniffs the vault before
// it asks, so a question here means every remembered password failed.
#pragma once

#include "archive/ArchiveEngine.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QQmlEngine>
#include <QVariantMap>

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace erabu {

// one extraction: archive::ExtractJob in the app (EngineTask.cpp), a scripted fake in tests
class ExtractTask : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void start() = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void cancel() = 0;
    virtual void answerPassword(std::optional<QString> password) = 0;
    virtual void answerConflict(archive::ConflictAnswer answer) = 0;
    virtual void answerLimit(bool goOn) = 0;

signals:
    void progress(const erabu::archive::Progress &p);
    void passwordRequested(const erabu::archive::PasswordPrompt &prompt);
    void conflict(const erabu::archive::Conflict &conflict);
    void limitReached(const QString &why); // ExtractJob::limitReached: the extract waits for answerLimit()
    void finished(const erabu::archive::Result &result);
};

// what one extraction is asked to do
struct ExtractRequest
{
    QString archive;
    QString destination;
    QList<int> selection; // Entry::index values from a listing; empty = the whole archive
    QString password;     // known already (the browser unlocked it); empty = sniff, then ask
    QByteArray encoding;  // the name encoding the browser shows; empty = auto
    QString stripPrefix = {}; // the archive folder the selection is in: its items land in destination by their names
};

// where "解压到这里" and "解压到 包名/" put an archive's contents
enum class ExtractTarget { Here, Subdir };
// "Game.part1.rar" -> "Game", "a.tar.gz" -> "a", "pic.7z.001" -> "pic", "x.zip" -> "x"; a disguised one loses
// its last extension ("movie.mp4" -> "movie") and one with none gets ".d" ("noext" -> "noext.d"), so the folder
// never has the archive's own name
QString archiveFolderName(const QString &fileName);
QString extractDestination(const QString &archivePath, ExtractTarget target);

class ArchiveTasks : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap prompt READ prompt NOTIFY promptChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(double overallProgress READ overallProgress NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int running READ running NOTIFY changed)
    Q_PROPERTY(int failed READ failed NOTIFY changed)

public:
    enum class State { Running, Paused, Asking, Done, Failed, Cancelled };
    enum Roles { TitleRole = Qt::UserRole + 1, ProgressRole, DetailRole, StateRole, IconRole, ArchiveRole, DestinationRole };
    using Factory = std::function<std::unique_ptr<ExtractTask>(const ExtractRequest &request)>;

    explicit ArchiveTasks(Factory factory, QObject *parent = nullptr);
    ~ArchiveTasks() override;
    static void setInstance(ArchiveTasks *t);
    static ArchiveTasks *instance(); // main()'s, nullptr in tests that make none
    static ArchiveTasks *create(QQmlEngine *, QJSEngine *);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QVariantMap prompt() const;
    QString summary() const;
    double overallProgress() const;
    int count() const { return rowCount(); }
    int running() const; // not finished yet (running, paused or asking)
    int failed() const;

    // start one extraction; returns its row
    Q_INVOKABLE int extract(const QString &archive, const QString &destination);
    Q_INVOKABLE int extractTo(const QString &archive, const QString &target); // "here" | "subdir"
    // some entries of an archive (or all of it with a password already known); returns its row
    int extract(const ExtractRequest &request);
    Q_INVOKABLE void pause(int row);
    // a paused task runs again; a task waiting on a question (its row shows ▶) brings that question forward
    Q_INVOKABLE void resume(int row);
    // a live task is cancelled; a finished one is removed from the list
    Q_INVOKABLE void cancel(int row);
    // answers to `prompt`: a password (empty = give up; the engine records a typed one that works in the vault
    // while "解压密码嗅探加记忆" is on); conflict choice "keepBoth" | "overwrite" | "skip" | "cancel", forAll for the rest
    Q_INVOKABLE void answerPassword(const QString &password);
    Q_INVOKABLE void answerConflict(const QString &choice, bool forAll);
    // a safety limit would be passed (prompt kind "limit", why = the engine's reason): true extracts past it,
    // false stops that task (it ends as failed with the reason)
    Q_INVOKABLE void answerLimit(bool goOn);
    // the top-level paths a done task created (to select them in the file manager)
    Q_INVOKABLE QStringList written(int row) const;
    // the task at a row, by an id that stays while rows come and go; 0 for none
    quint64 idAt(int row) const;

signals:
    void changed();
    void promptChanged();
    void allFinished(); // the last live task ended
    // one task ended: done (ok), failed or cancelled; written: the top-level paths it created
    void taskEnded(quint64 id, bool ok, const QStringList &written);

private:
    struct Task;
    struct Question
    {
        enum Kind { Password, Conflict, Limit } kind;
        Task *task;
        archive::PasswordPrompt password;
        archive::Conflict conflict; // both files' sizes and times come with it (engine v5): no stat here
        QString why;                // Limit: which limit, in the engine's words
    };

    int rowOf(const Task *t) const;
    void setState(Task *t, State s);
    void restartClock(Task *t);
    void touch(Task *t);
    void ask(Question q);
    void answered();
    void onFinished(Task *t, const archive::Result &r);
    static QString describe(const archive::Result &r, const QString &destination, int files);

    Factory m_factory;
    std::vector<std::unique_ptr<Task>> m_tasks;
    std::deque<Question> m_questions;
};

} // namespace erabu
