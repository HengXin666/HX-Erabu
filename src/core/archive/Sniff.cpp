// sniff(): try the user's own candidate passwords in parallel on idle-priority threads. A cheap check from the
// archive's headers (ZipCrypto check byte, zip AES verifier, RAR5 password check) drops most wrong passwords
// without decoding anything; the survivors get a full check (CRC of the smallest encrypted entry, or a 7zz listing
// for encrypted headers). The first verified password cancels the rest.
#include "Internal.h"

#include <QDir>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QThread>

#include <atomic>
#include <mutex>
#include <thread>

namespace erabu::archive {
using namespace detail;

namespace detail {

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
    enum class Full { Libarchive, SevenZip } full = Full::Libarchive;
    const bool laOk = la::canRead(d) && !p.enc.headers && p.smallestIndex >= 0
                      && (d.format == Format::Zip || d.format == Format::Tar || d.format == Format::Iso);
    QString file;
    QString carved;
    if (!laOk) {
        full = Full::SevenZip;
        if (sz::binary().isEmpty()) {
            res.status = Status::Unsupported;
            return res;
        }
        if (needsMaterialize(d)) {
            const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/hx-erabu/carve");
            carved = materialize(d, dir, control);
            if (carved.isEmpty()) {
                res.status = Status::IoError;
                return res;
            }
            file = carved;
        } else {
            file = d.volumes.scheme == VolumeScheme::ZipSplit ? d.volumes.volumes.constLast() : d.volumes.volumes.value(0, d.path);
        }
    }
    // headers encrypted: a listing proves the password; else test the smallest encrypted file (all when unknown)
    const QString entry = p.enc.headers ? QString() : p.smallestEncrypted.isEmpty() ? QStringLiteral("*") : p.smallestEncrypted;

    const int cores = std::max(1, QThread::idealThreadCount() - 1);
    int n = threads > 0 ? threads : cores;
    n = std::max(1, std::min<int>(n, int(cands.size())));
    Control inner;
    std::atomic<int> next{0}, tried{0}, cheapRejected{0};
    std::atomic<int> winner{-1};
    std::mutex progressMutex;

    auto work = [&] {
        lowerThreadPriority();
        while (!inner.isCancelled()) {
            const int i = next.fetch_add(1);
            if (i >= cands.size())
                break;
            const QString &pw = cands[i].password;
            bool ok = true;
            if (p.cheap.kind != CheapCheck::None && !p.cheap.pass(pw)) {
                ok = false;
                cheapRejected.fetch_add(1);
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
    // the caller's cancel reaches the workers (and their 7zz children) through `inner`
    std::atomic<bool> done{false};
    std::thread watcher([&] {
        while (!done.load()) {
            if (control && control->isCancelled())
                inner.cancel();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    });
    for (std::thread &t : pool)
        t.join();
    done = true;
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
