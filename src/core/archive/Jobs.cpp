// QObject jobs for the UI: the blocking API on QThreadPool, callbacks turned into signals and answer*() calls
#include "Internal.h"

#include <QElapsedTimer>
#include <QMetaMethod>
#include <QMetaObject>
#include <QMutex>
#include <QPointer>
#include <QSemaphore>
#include <QThreadPool>
#include <QWaitCondition>

namespace erabu::archive {

namespace detail {
SniffResult sniffWithProgress(const Detection &d, const QList<Candidate> &cands, Control *control, int threads,
                              const std::function<void(int, int)> &onProgress);
}

namespace {

void registerTypes()
{
    static const bool done = [] {
        qRegisterMetaType<Entry>();
        qRegisterMetaType<QList<Entry>>();
        qRegisterMetaType<PasswordPrompt>();
        qRegisterMetaType<Result>();
        qRegisterMetaType<Progress>();
        qRegisterMetaType<SniffResult>();
        qRegisterMetaType<Conflict>();
        qRegisterMetaType<Detection>();
        qRegisterMetaType<ArchiveMark>();
        qRegisterMetaType<QList<ArchiveMark>>();
        return true;
    }();
    Q_UNUSED(done);
}

// A worker-side wait for one answer from the owner's thread
template<typename T>
struct Answer {
    QMutex mutex;
    QWaitCondition cond;
    std::optional<T> value;
    bool ready = false;

    std::optional<T> wait(Control &control)
    {
        QMutexLocker lock(&mutex);
        while (!ready && !control.isCancelled())
            cond.wait(&mutex, 100);
        ready = false;
        auto v = value;
        value.reset();
        return control.isCancelled() ? std::nullopt : v;
    }
    void give(std::optional<T> v)
    {
        QMutexLocker lock(&mutex);
        value = std::move(v);
        ready = true;
        cond.wakeAll();
    }
};

// emit on the job's thread; a deleted job swallows it
template<typename Fn>
void post(QObject *job, Fn &&fn)
{
    QMetaObject::invokeMethod(job, std::forward<Fn>(fn), Qt::QueuedConnection);
}

} // namespace

// ---- ListJob -----------------------------------------------------------------------------------------------------

struct ListJob::Private {
    Detection det;
    OpenOptions opt;
    Control control;
    Answer<QString> password;
    QSemaphore finished{0};
    bool started = false;
};

ListJob::ListJob(Detection det, OpenOptions opt, QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    registerTypes();
    d->det = std::move(det);
    d->opt = std::move(opt);
}

ListJob::~ListJob()
{
    d->control.cancel();
    if (d->started)
        d->finished.acquire();
}

void ListJob::start()
{
    if (d->started)
        return;
    d->started = true;
    Private *p = d.get();
    QPointer<ListJob> self(this);
    OpenOptions opt = p->opt;
    opt.askPassword = [p, self](const PasswordPrompt &prompt) -> std::optional<QString> {
        post(self.data(), [self, prompt] { if (self) Q_EMIT self->passwordRequested(prompt); });
        return p->password.wait(p->control);
    };
    QThreadPool::globalInstance()->start([p, self, opt] {
        const Result r = list(p->det, opt, [&](const QList<Entry> &batch) {
            post(self.data(), [self, batch] { if (self) Q_EMIT self->entries(batch); });
            return !p->control.isCancelled();
        }, &p->control);
        post(self.data(), [self, r] { if (self) Q_EMIT self->finished(r); });
        p->finished.release();
    });
}

void ListJob::cancel() { d->control.cancel(); }
void ListJob::answerPassword(std::optional<QString> password) { d->password.give(std::move(password)); }

// ---- ExtractJob --------------------------------------------------------------------------------------------------

struct ExtractJob::Private {
    Detection det;
    ExtractOptions opt;
    Control control;
    Answer<QString> password;
    Answer<int> conflict;
    Answer<bool> limit;
    QSemaphore finished{0};
    bool started = false;
};

ExtractJob::ExtractJob(Detection det, ExtractOptions opt, QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    registerTypes();
    d->det = std::move(det);
    d->opt = std::move(opt);
}

ExtractJob::~ExtractJob()
{
    d->control.cancel();
    if (d->started)
        d->finished.acquire();
}

void ExtractJob::start()
{
    if (d->started)
        return;
    d->started = true;
    Private *p = d.get();
    QPointer<ExtractJob> self(this);
    ExtractOptions opt = p->opt;
    opt.open.askPassword = [p, self](const PasswordPrompt &prompt) -> std::optional<QString> {
        post(self.data(), [self, prompt] { if (self) Q_EMIT self->passwordRequested(prompt); });
        return p->password.wait(p->control);
    };
    if (opt.conflicts == ConflictPolicy::Ask)
        opt.resolve = [p, self](const Conflict &c) {
            post(self.data(), [self, c] { if (self) Q_EMIT self->conflict(c); });
            const std::optional<int> a = p->conflict.wait(p->control);
            return a ? ConflictAnswer(*a) : ConflictAnswer::Cancel;
        };
    if (!opt.confirmLimit && isSignalConnected(QMetaMethod::fromSignal(&ExtractJob::limitReached)))
        opt.confirmLimit = [p, self](const QString &why) {
            post(self.data(), [self, why] { if (self) Q_EMIT self->limitReached(why); });
            return p->limit.wait(p->control).value_or(false);
        };
    QThreadPool::globalInstance()->start([p, self, opt] {
        QElapsedTimer throttle;
        throttle.start();
        const Result r = extract(p->det, opt, [&](const Progress &pr) {
            if (throttle.elapsed() < 100)
                return;
            throttle.restart();
            post(self.data(), [self, pr] { if (self) Q_EMIT self->progress(pr); });
        }, &p->control);
        post(self.data(), [self, r] { if (self) Q_EMIT self->finished(r); });
        p->finished.release();
    });
}

void ExtractJob::pause() { d->control.pause(); }
void ExtractJob::resume() { d->control.resume(); }
void ExtractJob::cancel() { d->control.cancel(); }
void ExtractJob::answerPassword(std::optional<QString> password) { d->password.give(std::move(password)); }
void ExtractJob::answerConflict(ConflictAnswer answer) { d->conflict.give(int(answer)); }
void ExtractJob::answerLimit(bool goOn) { d->limit.give(goOn); }

// ---- SniffJob ----------------------------------------------------------------------------------------------------

struct SniffJob::Private {
    Detection det;
    QString comment;
    Control control;
    QSemaphore finished{0};
    bool started = false;
};

SniffJob::SniffJob(Detection det, QString comment, QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    registerTypes();
    d->det = std::move(det);
    d->comment = std::move(comment);
}

SniffJob::~SniffJob()
{
    d->control.cancel();
    if (d->started)
        d->finished.acquire();
}

void SniffJob::start()
{
    if (d->started)
        return;
    d->started = true;
    Private *p = d.get();
    QPointer<SniffJob> self(this);
    QThreadPool::globalInstance()->start([p, self] {
        PasswordVault &vault = PasswordVault::instance();
        SniffResult r;
        if (!vault.enabled()) {
            r.status = Status::NeedPassword;
        } else {
            const QList<Candidate> cands = vault.candidates(p->det, p->comment);
            r = detail::sniffWithProgress(p->det, cands, &p->control, 0, [&](int tried, int total) {
                post(self.data(), [self, tried, total] { if (self) Q_EMIT self->progress(tried, total); });
            });
            if (r.status == Status::Ok && !r.password.isEmpty()) {
                vault.recordSuccess(r.password, p->det);
                const QString pw = r.password, why = r.reason;
                post(self.data(), [self, pw, why] { if (self) Q_EMIT self->found(pw, why); });
            }
        }
        post(self.data(), [self, r] { if (self) Q_EMIT self->finished(r); });
        p->finished.release();
    });
}

void SniffJob::cancel() { d->control.cancel(); }

// ---- DetectJob ---------------------------------------------------------------------------------------------------

struct DetectJob::Private {
    QString path;
    DetectOptions opt;
    Control control;
    QSemaphore finished{0};
    bool started = false;
};

DetectJob::DetectJob(QString path, QObject *parent) : DetectJob(std::move(path), DetectOptions{}, parent) {}

DetectJob::DetectJob(QString path, DetectOptions options, QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    registerTypes();
    d->path = std::move(path);
    d->opt = std::move(options);
    d->opt.depth = DetectDepth::Deep;
}

DetectJob::~DetectJob()
{
    d->control.cancel();
    if (d->started)
        d->finished.acquire();
}

void DetectJob::start()
{
    if (d->started)
        return;
    d->started = true;
    Private *p = d.get();
    QPointer<DetectJob> self(this);
    QThreadPool::globalInstance()->start([p, self] {
        // Quick first: most disguises are found from the head, the tail and the carrier's structure
        DetectOptions quick = p->opt;
        quick.depth = DetectDepth::Quick;
        Detection r = detect(p->path, quick);
        if (!r.isArchive() && !p->control.isCancelled()) {
            DetectOptions deep = p->opt;
            Control *outer = p->opt.control;
            deep.control = &p->control;
            auto user = p->opt.progress;
            deep.progress = [self, user, outer, p](qint64 done, qint64 total) {
                if (outer && outer->isCancelled())
                    p->control.cancel();
                if (user)
                    user(done, total);
                post(self.data(), [self, done, total] { if (self) Q_EMIT self->progress(done, total); });
            };
            r = detect(p->path, deep);
        }
        post(self.data(), [self, r] { if (self) Q_EMIT self->finished(r); });
        p->finished.release();
    });
}

void DetectJob::cancel() { d->control.cancel(); }

} // namespace erabu::archive
