#include "EngineTask.h"

#include <QFutureWatcher>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>

namespace erabu {

namespace {

class EngineTask : public ExtractTask
{
public:
    explicit EngineTask(ExtractRequest request) : m_request(std::move(request)) {}

    void start() override
    {
        // detect reads the file (Deep scans all of it for a hidden archive): off the UI thread
        auto *watch = new QFutureWatcher<archive::Detection>(this);
        connect(watch, &QFutureWatcher<archive::Detection>::finished, this, [this, watch] {
            watch->deleteLater();
            run(watch->result());
        });
        watch->setFuture(QtConcurrent::run([path = m_request.archive] {
            archive::Detection d = archive::detect(path);
            return d.isArchive() ? d : archive::detect(path, archive::DetectDepth::Deep);
        }));
    }
    void pause() override { m_paused = true; if (m_job) m_job->pause(); }
    void resume() override { m_paused = false; if (m_job) m_job->resume(); }
    void cancel() override
    {
        m_cancelled = true;
        if (m_job)
            m_job->cancel();
    }
    void answerPassword(std::optional<QString> password) override { if (m_job) m_job->answerPassword(std::move(password)); }
    void answerConflict(archive::ConflictAnswer answer) override { if (m_job) m_job->answerConflict(answer); }
    void answerLimit(bool goOn) override { if (m_job) m_job->answerLimit(goOn); }

private:
    void run(const archive::Detection &d)
    {
        if (m_cancelled || !d.isArchive()) {
            archive::Result r;
            r.status = m_cancelled ? archive::Status::Cancelled : archive::Status::NotAnArchive;
            r.message = m_cancelled ? QString() : tr("不是压缩包, 也没有在文件里找到藏着的压缩包");
            emit finished(r);
            return;
        }
        if (!d.volumes.complete()) {
            archive::Result r;
            r.status = archive::Status::MissingVolumes;
            r.message = tr("缺少分卷: %1").arg(d.volumes.missing.join(QStringLiteral(", ")));
            emit finished(r);
            return;
        }
        archive::ExtractOptions opt;
        opt.destination = m_request.destination;
        opt.selection = m_request.selection;
        opt.stripPrefix = m_request.stripPrefix;
        opt.open.encoding = m_request.encoding;
        if (!m_request.password.isEmpty())
            opt.open.password = m_request.password;
        opt.conflicts = archive::ConflictPolicy::Ask;
        const bool vault = archive::PasswordVault::instance().enabled();
        opt.open.sniff = vault;
        opt.open.remember = vault;
        m_job = new archive::ExtractJob(d, opt, this);
        connect(m_job, &archive::ExtractJob::progress, this, &ExtractTask::progress);
        connect(m_job, &archive::ExtractJob::passwordRequested, this, &ExtractTask::passwordRequested);
        connect(m_job, &archive::ExtractJob::conflict, this, &ExtractTask::conflict);
        // connected before start(): only then does the job ask (else a limit hit just fails with LimitExceeded)
        connect(m_job, &archive::ExtractJob::limitReached, this, &ExtractTask::limitReached);
        connect(m_job, &archive::ExtractJob::finished, this, &ExtractTask::finished);
        m_job->start();
        if (m_paused)
            m_job->pause();
    }

    ExtractRequest m_request;
    QPointer<archive::ExtractJob> m_job;
    bool m_paused = false;
    bool m_cancelled = false;
};

} // namespace

std::unique_ptr<ExtractTask> makeEngineTask(const ExtractRequest &request)
{
    return std::make_unique<EngineTask>(request);
}

} // namespace erabu
