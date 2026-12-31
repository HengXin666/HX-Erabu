#include "ArchiveTasks.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QRegularExpression>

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
    QElapsedTimer clock;
    std::optional<QString> rememberPending; // typed password to add to the book once it worked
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
    return name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") ? fileName + QStringLiteral(".d") : name;
}

QString extractDestination(const QString &archivePath, ExtractTarget target)
{
    const QFileInfo fi(archivePath);
    const QString dir = fi.absolutePath();
    return target == ExtractTarget::Here ? dir : QDir(dir).filePath(archiveFolderName(fi.fileName()));
}

ArchiveTasks::ArchiveTasks(Factory factory, BookSink addToBook, QObject *parent)
    : QAbstractListModel(parent), m_factory(std::move(factory)), m_addToBook(std::move(addToBook))
{
}

ArchiveTasks::~ArchiveTasks()
{
    // jobs cancel and wait in their destructors; no signal may reach a half-destroyed model
    for (auto &t : m_tasks)
        if (t->job)
            t->job->disconnect(this);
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
        return tr("解压 %1").arg(QFileInfo(t.archive).fileName());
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
        return t.state == State::Asking ? QStringLiteral("lock") : t.state == State::Running ? QStringLiteral("archive") : QString();
    case ArchiveRole:
        return t.archive;
    case DestinationRole:
        return t.destination;
    }
    return {};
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
    auto task = std::make_unique<Task>();
    task->archive = QFileInfo(archive).absoluteFilePath();
    task->destination = destination;
    task->job = m_factory(task->archive, destination);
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
            if (secs > 0.5 && p.doneBytes > 0) {
                const double rate = p.doneBytes / secs;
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
        ask({Question::Password, t, p, {}, {}});
    });
    connect(job, &ExtractTask::conflict, this, [this, t](const QString &target, const QString &entry) {
        ask({Question::Conflict, t, {}, target, entry});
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
    q.task->detail = q.kind == Question::Password ? tr("需要密码") : tr("文件已存在: %1").arg(QFileInfo(q.target).fileName());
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
    } else {
        const QFileInfo existing(q.target);
        m.insert(QStringLiteral("kind"), QStringLiteral("conflict"));
        m.insert(QStringLiteral("target"), q.target);
        m.insert(QStringLiteral("name"), existing.fileName());
        m.insert(QStringLiteral("entry"), q.entry);
        m.insert(QStringLiteral("existingSize"), existing.exists() ? sizeText(existing.size()) : QString());
        m.insert(QStringLiteral("existingModified"), existing.exists() ? QLocale::system().toString(existing.lastModified(), QLocale::ShortFormat) : QString());
    }
    return m;
}

void ArchiveTasks::answered()
{
    Task *t = m_questions.front().task;
    m_questions.pop_front();
    if (t->state == State::Asking) {
        t->state = t->beforeAsking == State::Paused ? State::Paused : State::Running;
        t->detail = t->state == State::Paused ? tr("已暂停") : tr("继续…");
        touch(t);
    }
    emit promptChanged();
}

void ArchiveTasks::answerPassword(const QString &password, bool remember, bool giveUp)
{
    if (m_questions.empty() || m_questions.front().kind != Question::Password)
        return;
    Task *t = m_questions.front().task;
    answered();
    if (giveUp || password.isEmpty()) {
        t->rememberPending.reset();
        t->job->answerPassword(std::nullopt);
        return;
    }
    t->rememberPending = remember ? std::optional<QString>(password) : std::nullopt;
    t->job->answerPassword(password);
}

void ArchiveTasks::answerConflict(const QString &choice, bool forAll)
{
    if (m_questions.empty() || m_questions.front().kind != Question::Conflict)
        return;
    Task *t = m_questions.front().task;
    answered();
    t->job->answerConflict(conflictAnswer(choice, forAll));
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
    if (row < 0 || row >= rowCount() || m_tasks[row]->state != State::Paused)
        return;
    Task *t = m_tasks[row].get();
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

QString ArchiveTasks::describe(const archive::Result &r, const QString &destination)
{
    using S = archive::Status;
    switch (r.status) {
    case S::Ok: {
        QString d = tr("已解压到 %1").arg(QDir::toNativeSeparators(destination));
        if (!r.skippedUnsafe.isEmpty())
            d += tr(" · 跳过 %1 个越界条目").arg(r.skippedUnsafe.size());
        if (!r.passwordSource.isEmpty() && r.passwordSource != QLatin1String("用户输入"))
            d += tr(" · 密码来自%1").arg(r.passwordSource);
        return d;
    }
    case S::Cancelled: return tr("已取消");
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
    if (r.ok() && t->rememberPending && m_addToBook)
        m_addToBook(*t->rememberPending, QFileInfo(t->archive).fileName());
    t->rememberPending.reset();
    t->state = r.ok() ? State::Done : r.status == archive::Status::Cancelled ? State::Cancelled : State::Failed;
    t->detail = describe(r, t->destination);
    touch(t);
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
