#include "ArchiveTasks.h"

#include <QDir>
#include <QList>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QRegularExpression>

#include <algorithm>

namespace erabu {

struct ArchiveTasks::Task
{
    QString archive;
    QString destination;
    std::unique_ptr<ExtractTask> job;
    State state = State::Running;
    State beforeAsking = State::Running;
    archive::Progress progress;
    archive::Result result;
    QString detail;
    QElapsedTimer clock;  // since the task last started running (a pause or a question restarts it)
    qint64 clockBytes = 0; // bytes done when the clock started: the rate counts running time only
    qsizetype selected = 0; // entries picked (0 = the whole archive)
    quint64 id = 0;         // stays with the task while rows come and go (taskEnded)
};

namespace {

QPointer<ArchiveTasks> g_instance;

QString sizeText(qint64 bytes)
{
    return QLocale::system().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

archive::ConflictAnswer conflictAnswer(const QString &choice, bool forAll)
{
    using A = archive::ConflictAnswer;
    if (choice == QLatin1String("overwrite"))
        return forAll ? A::OverwriteAll : A::Overwrite;
    if (choice == QLatin1String("skip"))
        return forAll ? A::SkipAll : A::Skip;
    if (choice == QLatin1String("cancel"))
        return A::Cancel;
    return forAll ? A::KeepBothAll : A::KeepBoth;
}

} // namespace

QString archiveFolderName(const QString &fileName)
{
    // volume suffixes first (.part01.rar, .7z.001, .z01, .r00), then one archive extension, then a .tar left over
    static const QRegularExpression volume(QStringLiteral("(\\.part\\d+\\.rar|\\.\\d{3}|\\.[zr]\\d{2})$"),
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression ext(QStringLiteral("\\.(zip|7z|rar|tar|tgz|tbz2?|txz|tzst|gz|bz2|xz|zst|lz|lz4|lzma|"
                                                       "iso|cpio|cab|arj|lzh|lha|wim|ar|xar|exe)$"),
                                        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tar(QStringLiteral("\\.tar$"), QRegularExpression::CaseInsensitiveOption);
    QString name = fileName;
    name.remove(volume);
    name.remove(ext);
    name.remove(tar);
    name = name.trimmed();
    if (name == fileName) {
        // no archive extension (a disguised one): drop the carrier's, the folder must not take the file's name
        static const QRegularExpression last(QStringLiteral("\\.[^./]{1,8}$"));
        name.remove(last);
        name = name.trimmed();
        if (name == fileName)
            name.clear();
    }
    return name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") ? fileName + QStringLiteral(".d") : name;
}

QString extractDestination(const QString &archivePath, ExtractTarget target)
{
    const QFileInfo fi(archivePath);
    const QString dir = fi.absolutePath();
    if (target == ExtractTarget::Here)
        return dir;
    // a new folder: "name (2)" when the name is taken, as Arke's free_folder / unique_name
    const QString base = archiveFolderName(fi.fileName());
    QString name = base;
    for (int n = 2; QFileInfo::exists(QDir(dir).filePath(name)) && n < 100000; ++n)
        name = QStringLiteral("%1 (%2)").arg(base).arg(n);
    return QDir(dir).filePath(name);
}

ArchiveTasks::ArchiveTasks(Factory factory, QObject *parent)
    : QAbstractListModel(parent), m_factory(std::move(factory))
{
}

ArchiveTasks::~ArchiveTasks()
{
    // jobs cancel and wait in their destructors; no signal may reach a half-destroyed model
    for (auto &t : m_tasks)
        if (t->job)
            t->job->disconnect(this);
}

ArchiveTasks *ArchiveTasks::instance()
{
    return g_instance;
}

void ArchiveTasks::setInstance(ArchiveTasks *t)
{
    g_instance = t;
}

ArchiveTasks *ArchiveTasks::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(g_instance, QJSEngine::CppOwnership);
    return g_instance;
}

int ArchiveTasks::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_tasks.size());
}

QHash<int, QByteArray> ArchiveTasks::roleNames() const
{
    return {{TitleRole, "title"}, {ProgressRole, "progress"}, {DetailRole, "detail"}, {StateRole, "state"},
            {IconRole, "iconName"}, {ArchiveRole, "archive"}, {DestinationRole, "destination"}};
}

QVariant ArchiveTasks::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const Task &t = *m_tasks[index.row()];
    switch (role) {
    case TitleRole:
        return t.selected > 0 ? tr("解压 %1 中选中的 %2 项").arg(QFileInfo(t.archive).fileName()).arg(t.selected)
                              : tr("解压 %1").arg(QFileInfo(t.archive).fileName());
    case ProgressRole:
        if (t.state == State::Done)
            return 1.0;
        return t.progress.totalBytes > 0 ? double(t.progress.doneBytes) / double(t.progress.totalBytes) : -1.0;
    case DetailRole:
        return t.detail;
    case StateRole:
        switch (t.state) {
        case State::Running: return QStringLiteral("running");
        case State::Paused: return QStringLiteral("paused");
        case State::Asking: return QStringLiteral("paused"); // TaskPanel has no "asking"; the prompt explains it
        case State::Done: return QStringLiteral("done");
        case State::Failed:
        case State::Cancelled: return QStringLiteral("failed");
        }
        return {};
    case IconRole:
        return t.state == State::Asking ? QStringLiteral("lock") : t.state == State::Running ? QStringLiteral("package") : QString();
    case ArchiveRole:
        return t.archive;
    case DestinationRole:
        return t.destination;
    }
    return {};
}

quint64 ArchiveTasks::idAt(int row) const
{
    return row >= 0 && row < int(m_tasks.size()) ? m_tasks.at(size_t(row))->id : 0;
}

int ArchiveTasks::rowOf(const Task *t) const
{
    for (size_t i = 0; i < m_tasks.size(); ++i)
        if (m_tasks[i].get() == t)
            return int(i);
    return -1;
}

void ArchiveTasks::touch(Task *t)
{
    const int row = rowOf(t);
    if (row >= 0)
        emit dataChanged(index(row), index(row));
    emit changed();
}

void ArchiveTasks::setState(Task *t, State s)
{
    if (s == State::Running && t->state != State::Running)
        restartClock(t);
    t->state = s;
    if (s == State::Paused)
        t->detail = tr("已暂停");
    touch(t);
}

int ArchiveTasks::extractTo(const QString &archive, const QString &target)
{
    return extract(archive, extractDestination(archive, target == QLatin1String("here") ? ExtractTarget::Here : ExtractTarget::Subdir));
}

int ArchiveTasks::extract(const QString &archive, const QString &destination)
{
    return extract(ExtractRequest{archive, destination, {}, {}, {}});
}

int ArchiveTasks::extract(const ExtractRequest &request)
{
    auto task = std::make_unique<Task>();
    ExtractRequest req = request;
    req.archive = QFileInfo(request.archive).absoluteFilePath();
    task->archive = req.archive;
    task->destination = req.destination;
    task->selected = req.selection.size();
    static quint64 nextId = 0;
    task->id = ++nextId;
    task->job = m_factory(req);
    task->detail = tr("准备中…");
    task->clock.start();
    Task *t = task.get();
    ExtractTask *job = t->job.get();

    connect(job, &ExtractTask::progress, this, [this, t](const archive::Progress &p) {
        t->progress = p;
        if (t->state != State::Running)
            return touch(t);
        QString d;
        if (p.totalBytes > 0) {
            d = sizeText(p.doneBytes) + QStringLiteral(" / ") + sizeText(p.totalBytes);
            const double secs = t->clock.elapsed() / 1000.0;
            if (secs > 0.5 && p.doneBytes > t->clockBytes) {
                const double rate = (p.doneBytes - t->clockBytes) / secs;
                d += QStringLiteral(" · ") + sizeText(qint64(rate)) + QStringLiteral("/s");
                const int left = int((p.totalBytes - p.doneBytes) / rate);
                d += QStringLiteral(" · ") + tr("剩余 %1 秒").arg(left);
            }
        } else if (p.doneFiles > 0) {
            d = tr("%1 个文件").arg(p.doneFiles);
        }
        if (!p.current.isEmpty())
            d += (d.isEmpty() ? QString() : QStringLiteral(" · ")) + p.current.section(u'/', -1);
        t->detail = d;
        touch(t);
    });
    connect(job, &ExtractTask::passwordRequested, this, [this, t](const archive::PasswordPrompt &p) {
        ask({Question::Password, t, p, {}});
    });
    connect(job, &ExtractTask::conflict, this, [this, t](const archive::Conflict &c) {
        ask({Question::Conflict, t, {}, c});
    });
    connect(job, &ExtractTask::limitReached, this, [this, t](const QString &why) {
        ask({Question::Limit, t, {}, {}, why});
    });
    connect(job, &ExtractTask::finished, this, [this, t](const archive::Result &r) { onFinished(t, r); });

    const int row = rowCount();
    beginInsertRows({}, row, row);
    m_tasks.push_back(std::move(task));
    endInsertRows();
    emit changed();
    job->start();
    return row;
}

void ArchiveTasks::ask(Question q)
{
    if (q.task->state == State::Asking)
        return; // a job asks one thing at a time; ignore a duplicate
    q.task->beforeAsking = q.task->state;
    q.task->state = State::Asking;
    q.task->detail = q.kind == Question::Password ? tr("需要密码")
                     : q.kind == Question::Limit  ? tr("超出安全上限, 等你确认")
                                                  : tr("文件已存在: %1").arg(QFileInfo(q.conflict.target).fileName());
    touch(q.task);
    m_questions.push_back(std::move(q));
    if (m_questions.size() == 1)
        emit promptChanged();
}

QVariantMap ArchiveTasks::prompt() const
{
    if (m_questions.empty())
        return {};
    const Question &q = m_questions.front();
    QVariantMap m{{QStringLiteral("row"), rowOf(q.task)},
                  {QStringLiteral("archive"), QFileInfo(q.task->archive).fileName()}};
    if (q.kind == Question::Password) {
        m.insert(QStringLiteral("kind"), QStringLiteral("password"));
        m.insert(QStringLiteral("attempt"), q.password.attempt);
        m.insert(QStringLiteral("headersEncrypted"), q.password.headersEncrypted);
        m.insert(QStringLiteral("tried"), q.password.triedSources.join(QStringLiteral(", ")));
        if (!q.password.archive.isEmpty())
            m.insert(QStringLiteral("archive"), q.password.archive);
    } else if (q.kind == Question::Limit) {
        m.insert(QStringLiteral("kind"), QStringLiteral("limit"));
        m.insert(QStringLiteral("why"), q.why);
    } else {
        const archive::Conflict &c = q.conflict;
        const auto size = [](qint64 bytes, bool dir) { return dir ? tr("文件夹") : bytes >= 0 ? sizeText(bytes) : QString(); };
        const auto time = [](const QDateTime &t) { return t.isValid() ? QLocale::system().toString(t, QLocale::ShortFormat) : QString(); };
        m.insert(QStringLiteral("kind"), QStringLiteral("conflict"));
        m.insert(QStringLiteral("target"), c.target);
        m.insert(QStringLiteral("name"), QFileInfo(c.target).fileName());
        m.insert(QStringLiteral("entry"), c.entryPath);
        m.insert(QStringLiteral("existingSize"), size(c.existingSize, c.existingIsDir));
        m.insert(QStringLiteral("existingModified"), time(c.existingModified));
        m.insert(QStringLiteral("incomingSize"), size(c.incomingSize, c.incomingIsDir));
        m.insert(QStringLiteral("incomingModified"), time(c.incomingModified));
    }
    return m;
}

void ArchiveTasks::restartClock(Task *t)
{
    t->clock.restart();
    t->clockBytes = t->progress.doneBytes;
}

void ArchiveTasks::answered()
{
    Task *t = m_questions.front().task;
    m_questions.pop_front();
    if (t->state == State::Asking) {
        restartClock(t);
        t->state = t->beforeAsking == State::Paused ? State::Paused : State::Running;
        t->detail = t->state == State::Paused ? tr("已暂停") : tr("继续…");
        touch(t);
    }
    emit promptChanged();
}

void ArchiveTasks::answerPassword(const QString &password)
{
    if (m_questions.empty() || m_questions.front().kind != Question::Password)
        return;
    Task *t = m_questions.front().task;
    answered();
    t->job->answerPassword(password.isEmpty() ? std::nullopt : std::optional<QString>(password));
}

void ArchiveTasks::answerConflict(const QString &choice, bool forAll)
{
    if (m_questions.empty() || m_questions.front().kind != Question::Conflict)
        return;
    Task *t = m_questions.front().task;
    answered();
    t->job->answerConflict(conflictAnswer(choice, forAll));
}

void ArchiveTasks::answerLimit(bool goOn)
{
    if (m_questions.empty() || m_questions.front().kind != Question::Limit)
        return;
    Task *t = m_questions.front().task;
    answered();
    t->job->answerLimit(goOn);
}

void ArchiveTasks::pause(int row)
{
    if (row < 0 || row >= rowCount() || m_tasks[row]->state != State::Running)
        return;
    m_tasks[row]->job->pause();
    setState(m_tasks[row].get(), State::Paused);
}

void ArchiveTasks::resume(int row)
{
    if (row < 0 || row >= rowCount())
        return;
    Task *t = m_tasks[row].get();
    if (t->state == State::Asking) {
        // ▶ on a row that waits for an answer: its question comes to the front (the job itself is not paused)
        const auto it = std::find_if(m_questions.begin(), m_questions.end(), [t](const Question &q) { return q.task == t; });
        if (it != m_questions.end() && it != m_questions.begin()) {
            Question q = std::move(*it);
            m_questions.erase(it);
            m_questions.push_front(std::move(q));
            emit promptChanged();
        }
        return;
    }
    if (t->state != State::Paused)
        return;
    t->job->resume();
    t->detail = tr("继续…");
    setState(t, State::Running);
}

void ArchiveTasks::cancel(int row)
{
    if (row < 0 || row >= rowCount())
        return;
    Task *t = m_tasks[row].get();
    switch (t->state) {
    case State::Running:
    case State::Paused:
    case State::Asking: {
        // its pending question goes away with it; the job answers finished(Cancelled)
        for (auto it = m_questions.begin(); it != m_questions.end();) {
            if (it->task != t) {
                ++it;
                continue;
            }
            const bool front = it == m_questions.begin();
            it = m_questions.erase(it);
            if (front)
                emit promptChanged();
        }
        t->state = State::Running;
        t->detail = tr("正在取消…");
        t->job->cancel();
        touch(t);
        return;
    }
    case State::Done:
    case State::Failed:
    case State::Cancelled:
        beginRemoveRows({}, row, row);
        m_tasks.erase(m_tasks.begin() + row);
        endRemoveRows();
        emit changed();
        return;
    }
}

QStringList ArchiveTasks::written(int row) const
{
    return row >= 0 && row < rowCount() ? m_tasks[row]->result.written : QStringList();
}

QString ArchiveTasks::describe(const archive::Result &r, const QString &destination, int files)
{
    using S = archive::Status;
    switch (r.status) {
    case S::Ok: {
        // Arke operations.yml extract.done / extract.skipped_unsafe, then where it went
        QString d = tr("已解压 %1 个文件").arg(files);
        if (!r.skippedUnsafe.isEmpty())
            d += tr("，跳过 %1 个不安全或不支持的项目").arg(r.skippedUnsafe.size());
        d += QStringLiteral(" · ") + QDir::toNativeSeparators(destination);
        if (!r.passwordSource.isEmpty() && r.passwordSource != QStringLiteral("用户输入"))
            d += tr(" · 已用记住的密码解锁 (%1)").arg(r.passwordSource);
        return d;
    }
    case S::Cancelled: return tr("已取消解压（已解压 %1 个文件）").arg(files);
    case S::NeedPassword: return tr("没有密码, 未解压");
    case S::WrongPassword: return tr("密码不对");
    case S::MissingVolumes: return r.message.isEmpty() ? tr("缺少分卷") : r.message;
    case S::NoSpace: return tr("磁盘空间不足");
    case S::Unsupported: return r.message.isEmpty() ? tr("不支持这种压缩包") : r.message;
    default: return r.message.isEmpty() ? tr("解压失败") : r.message;
    }
}

void ArchiveTasks::onFinished(Task *t, const archive::Result &r)
{
    const bool wasLive = t->state != State::Done && t->state != State::Failed && t->state != State::Cancelled;
    for (auto it = m_questions.begin(); it != m_questions.end();) {
        const bool front = it == m_questions.begin();
        if (it->task == t) {
            it = m_questions.erase(it);
            if (front)
                emit promptChanged();
        } else {
            ++it;
        }
    }
    t->result = r;
    t->state = r.ok() ? State::Done : r.status == archive::Status::Cancelled ? State::Cancelled : State::Failed;
    t->detail = describe(r, t->destination, t->progress.doneFiles);
    touch(t);
    if (wasLive)
        emit taskEnded(t->id, t->state == State::Done, r.written);
    if (wasLive && running() == 0)
        emit allFinished();
}

QString ArchiveTasks::summary() const
{
    const int live = running();
    if (live > 0)
        return tr("%1 个解压进行中").arg(live);
    if (failed() > 0)
        return tr("%1 个解压没有完成").arg(failed());
    return tr("解压完成");
}

double ArchiveTasks::overallProgress() const
{
    qint64 done = 0, total = 0;
    for (const auto &t : m_tasks) {
        if (t->state == State::Done || t->state == State::Failed || t->state == State::Cancelled)
            continue;
        if (t->progress.totalBytes <= 0)
            return -1;
        done += t->progress.doneBytes;
        total += t->progress.totalBytes;
    }
    return total > 0 ? double(done) / double(total) : -1;
}

int ArchiveTasks::running() const
{
    return int(std::count_if(m_tasks.begin(), m_tasks.end(), [](const auto &t) {
        return t->state == State::Running || t->state == State::Paused || t->state == State::Asking;
    }));
}

int ArchiveTasks::failed() const
{
    return int(std::count_if(m_tasks.begin(), m_tasks.end(), [](const auto &t) { return t->state == State::Failed; }));
}

} // namespace erabu
