// sniff(): try the user's own candidate passwords in parallel on idle-priority threads. A cheap check from the
// archive's headers (ZipCrypto check byte, zip AES verifier, RAR5 password check) drops most wrong passwords
// without decoding anything; the survivors get a full check (CRC of the smallest encrypted entry, or a 7zz listing
// for encrypted headers). 7z is checked in process (SevenZipCheck: no 7zz, keys from the KDF cache); what still
// needs 7zz (RAR4, a 7z coder chain liblzma cannot decode) runs at most kSevenZipProcesses children at a time:
// 7zz reads one password per process, so it cannot try a batch. The first verified password cancels the rest.
#include "Internal.h"

#include <QDir>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QThread>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace erabu::archive {
using namespace detail;

namespace detail {

// 7zz children at once: each is one KDF on one core plus process start-up; more than this buys little wall time on
// a big machine and costs memory and scheduler churn (measured in the PR for #24)
constexpr int kSevenZipProcesses = 8;
// Above this many decoded bytes a 7z candidate that passed the first-block check is tested by 7zz: its LZMA decoder
// is faster than liblzma's, which matters for a big first file in a solid block (48 MiB: 362 ms in process)
constexpr quint64 kInProcessDecodeLimit = 16ull << 20;

SniffResult sniffWithProgress(const Detection &d, const QList<Candidate> &cands, Control *control, int threads,
                              const std::function<void(int, int)> &onProgress)
{
    QElapsedTimer timer;
    timer.start();
    SniffResult res;
    res.total = int(cands.size());
    const Probe p = probe(d);
    if (p.known && !p.enc.any()) {
        res.status = Status::Ok;
        res.reason = QStringLiteral("无需密码");
        return res;
    }
    if (cands.isEmpty()) {
        res.status = Status::NeedPassword;
        return res;
    }

    // how a survivor of the cheap check is verified
    enum class Full { Libarchive, SevenZip, InProcess7z } full = Full::Libarchive;
    const bool inProcess = p.sevenZip.canVerify();
    const bool laOk = la::canRead(d) && !p.enc.headers && p.smallestIndex >= 0
                      && (d.format == Format::Zip || d.format == Format::Tar || d.format == Format::Iso);
    QString file;
    QString carved;
    auto useSevenZip = [&]() -> Status { // the file 7zz reads (a carved copy for a disguised payload)
        if (sz::binary().isEmpty())
            return Status::Unsupported;
        if (needsMaterialize(d)) {
            const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/hx-erabu/carve");
            carved = materialize(d, dir, control);
            if (carved.isEmpty())
                return Status::IoError;
            file = carved;
        } else {
            file = d.volumes.scheme == VolumeScheme::ZipSplit ? d.volumes.volumes.constLast() : d.volumes.volumes.value(0, d.path);
        }
        return Status::Ok;
    };
    if (inProcess) {
        full = Full::InProcess7z;
    } else if (!laOk) {
        full = Full::SevenZip;
        if (const Status s = useSevenZip(); s != Status::Ok) {
            res.status = s;
            return res;
        }
    }
    // headers encrypted: a listing proves the password; else test the smallest encrypted file (all when unknown)
    const QString entry = p.enc.headers ? QString() : p.smallestEncrypted.isEmpty() ? QStringLiteral("*") : p.smallestEncrypted;
    // a big in-process target: survivors of the first-block check go to 7zz for the file the CRC check would decode
    const bool bigTarget = inProcess && p.sevenZip.decodeBytes() > kInProcessDecodeLimit && !sz::binary().isEmpty()
                           && (p.sevenZip.targetIsHeader() || !p.sevenZip.targetName().isEmpty());
    const QString bigEntry = p.sevenZip.targetIsHeader() ? QString() : p.sevenZip.targetName();

    const int cores = std::max(1, QThread::idealThreadCount() - 1);
    int n = threads > 0 ? threads : cores;
    if (full == Full::SevenZip)
        n = std::min(n, kSevenZipProcesses);
    n = std::max(1, std::min<int>(n, int(cands.size())));
    Control inner;
    std::atomic<int> next{0}, tried{0}, cheapRejected{0};
    std::atomic<int> winner{-1};
    std::mutex progressMutex;
    std::mutex fallbackMutex;
    bool fallbackTried = false;
    Status fallbackStatus = Status::Ok;
    auto sevenZipFile = [&] { // once for every worker; Ok means `file` is set
        std::lock_guard lock(fallbackMutex);
        if (!fallbackTried) {
            fallbackTried = true;
            fallbackStatus = useSevenZip();
        }
        return fallbackStatus;
    };
    auto work = [&] {
        lowerThreadPriority();
        std::optional<View> view;
        while (!inner.isCancelled()) {
            const int i = next.fetch_add(1);
            if (i >= cands.size())
                break;
            const QString &pw = cands[i].password;
            bool ok = true;
            if (p.cheap.kind != CheapCheck::None && !p.cheap.pass(pw)) {
                ok = false;
                cheapRejected.fetch_add(1);
            } else if (full == Full::InProcess7z) {
                if (!view) {
                    view.emplace(d);
                    view->open();
                }
                int r = p.sevenZip.verify(*view, pw, &inner, bigTarget ? kInProcessDecodeLimit : ~0ull);
                if (r == 3) {
                    // looks right, and the CRC is far into a solid block: 7zz decodes it faster; in process if it
                    // cannot tell (no carve space, an odd name)
                    r = sevenZipFile() == Status::Ok ? sz::verify(file, pw, bigEntry, &inner) : 2;
                    if (r == 2 && !inner.isCancelled())
                        r = p.sevenZip.verify(*view, pw, &inner);
                }
                ok = r == 0;
                if (r == 2 && !inner.isCancelled()) // cannot tell in process (read error): 7zz decides
                    ok = sevenZipFile() == Status::Ok && sz::verify(file, pw, entry, &inner) == 0;
            } else if (full == Full::Libarchive) {
                ok = la::verify(d, pw, p.smallestIndex);
            } else {
                ok = sz::verify(file, pw, entry, &inner) == 0;
            }
            const int t = tried.fetch_add(1) + 1;
            if (ok) {
                int expected = -1;
                if (winner.compare_exchange_strong(expected, i))
                    inner.cancel();
            }
            if (onProgress) {
                std::lock_guard lock(progressMutex);
                onProgress(t, int(cands.size()));
            }
        }
    };
    std::vector<std::thread> pool;
    for (int i = 0; i < n; ++i)
        pool.emplace_back(work);
    // the caller's cancel reaches the workers (and their 7zz children) through `inner`. Control has no wake-up, so
    // this polls; the condition variable ends the wait the moment the workers finish instead of up to 20 ms later
    std::mutex doneMutex;
    std::condition_variable doneCv;
    bool done = false;
    std::thread watcher;
    if (control)
        watcher = std::thread([&] {
            std::unique_lock lock(doneMutex);
            while (!doneCv.wait_for(lock, std::chrono::milliseconds(20), [&] { return done; }))
                if (control->isCancelled())
                    inner.cancel();
        });
    for (std::thread &t : pool)
        t.join();
    {
        std::lock_guard lock(doneMutex);
        done = true;
    }
    doneCv.notify_one();
    if (watcher.joinable())
        watcher.join();
    if (!carved.isEmpty())
        QFile::remove(carved);

    res.tried = tried.load();
    res.cheapRejected = cheapRejected.load();
    res.elapsedMs = timer.elapsed();
    if (winner.load() >= 0) {
        res.status = Status::Ok;
        res.password = cands[winner.load()].password;
        res.reason = cands[winner.load()].reason;
    } else {
        res.status = control && control->isCancelled() ? Status::Cancelled : Status::NeedPassword;
    }
    return res;
}

} // namespace detail

SniffResult sniff(const Detection &d, const QList<Candidate> &candidates, Control *control, int threads)
{
    return detail::sniffWithProgress(d, candidates, control, threads, {});
}

} // namespace erabu::archive
