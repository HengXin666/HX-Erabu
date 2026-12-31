// bench_sniff: wall time and CPU (this process + its 7zz children) of sniff() over 100 candidate passwords, for each
// encrypted format the vault sniffs. Not a ctest: `bench_sniff [rounds]` prints one JSON line per case.
// Fixtures are made with 7zz in a temp dir; the RAR samples come from tests/fixtures/rar.
#include "ArchiveEngine.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>

#include <sys/resource.h>

using namespace erabu::archive;

// the KDF cache of the engine under test (weak: absent before #24, then every round is cold anyway)
namespace erabu::archive::detail {
void clearKdfCache() __attribute__((weak));
QByteArray sevenZipKey(const QString &password, const QByteArray &salt, int cycles) __attribute__((weak));
}

namespace {

void coldCache()
{
    if (&erabu::archive::detail::clearKdfCache)
        erabu::archive::detail::clearKdfCache();
}

double cpuSeconds()
{
    rusage self{}, kids{};
    getrusage(RUSAGE_SELF, &self);
    getrusage(RUSAGE_CHILDREN, &kids);
    auto s = [](const timeval &t) { return double(t.tv_sec) + double(t.tv_usec) / 1e6; };
    return s(self.ru_utime) + s(self.ru_stime) + s(kids.ru_utime) + s(kids.ru_stime);
}

bool run7z(const QStringList &args, const QString &dir)
{
    QProcess p;
    p.setWorkingDirectory(dir);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(sevenZipPath(), args);
    return p.waitForFinished(600000) && p.exitCode() == 0;
}

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
}

// compressible but not trivial text, like game scripts
QByteArray text(qint64 n, quint32 seed)
{
    static const char *words[] = {"「", "」", "セリフ", "背景", "bgm", "voice", "立ち絵", "選択肢", "\n", "の", "は", "を"};
    QRandomGenerator g(seed);
    QByteArray b;
    b.reserve(n);
    while (b.size() < n)
        b += words[g.bounded(12)];
    b.truncate(n);
    return b;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const int rounds = argc > 1 ? atoi(argv[1]) : 2;
    if (sevenZipPath().isEmpty()) {
        fprintf(stderr, "no 7zz\n");
        return 2;
    }
    QTemporaryDir tmp;
    qputenv("XDG_DATA_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("xdg"))));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(tmp.filePath(QStringLiteral("cache"))));
    const QString payload = tmp.filePath(QStringLiteral("payload"));
    write(payload + QStringLiteral("/a.txt"), "hello archive\n");
    write(payload + QStringLiteral("/sub/b.bin"), text(5000, 7));
    // a galgame-like solid block: 48 MiB of scripts first, the smallest file last
    const QString big = tmp.filePath(QStringLiteral("big"));
    write(big + QStringLiteral("/data/script.txt"), text(48 << 20, 3));
    write(big + QStringLiteral("/zz.txt"), "tiny\n");

    struct Case {
        QString name;
        QString file;
    };
    QList<Case> cases;
    auto make = [&](const QString &name, const QString &dir, const QStringList &extra, const QStringList &what) {
        const QString f = tmp.filePath(name);
        QStringList args{QStringLiteral("a"), QStringLiteral("-bso0"), QStringLiteral("-bsp0")};
        args += extra;
        args << f;
        args += what;
        if (!run7z(args, dir))
            fprintf(stderr, "cannot make %s\n", qPrintable(name));
        cases.append({name, f});
    };
    const QStringList small{QStringLiteral("a.txt"), QStringLiteral("sub")};
    make(QStringLiteral("7z.7z"), payload, {QStringLiteral("-t7z"), QStringLiteral("-pright")}, small);
    make(QStringLiteral("7zhe.7z"), payload, {QStringLiteral("-t7z"), QStringLiteral("-mhe=on"), QStringLiteral("-pright")}, small);
    make(QStringLiteral("7z-solid48M.7z"), big, {QStringLiteral("-t7z"), QStringLiteral("-mx1"), QStringLiteral("-pright")},
         {QStringLiteral("data"), QStringLiteral("zz.txt")});
    make(QStringLiteral("zipaes.zip"), payload, {QStringLiteral("-tzip"), QStringLiteral("-mem=AES256"), QStringLiteral("-pright")}, small);
    const QString rar = QStringLiteral(ERABU_FIXTURES "/rar/");
    cases.append({QStringLiteral("rar4-hp"), rar + QStringLiteral("rar3-comment-hpsw.rar")});
    cases.append({QStringLiteral("rar4"), rar + QStringLiteral("rar3-comment-psw.rar")});
    cases.append({QStringLiteral("rar5"), rar + QStringLiteral("rar5-psw.rar")});

    // one 7z key derivation (2^19 SHA-256 rounds), single thread, cold: the in-process cost per candidate
    if (&erabu::archive::detail::sevenZipKey) {
        coldCache();
        const double cpu0 = cpuSeconds();
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 20; ++i)
            erabu::archive::detail::sevenZipKey(QStringLiteral("wrong-%1").arg(i), {}, 19);
        printf("{\"case\":\"7z-kdf-1thread\",\"per_key_ms\":%.2f,\"cpu_s\":%.3f}\n", double(t.nsecsElapsed()) / 20e6, cpuSeconds() - cpu0);
    }
    for (const Case &c : cases) {
        const Detection d = detect(c.file);
        const QString right = c.name.startsWith(QLatin1String("rar")) ? QStringLiteral("password") : QStringLiteral("right");
        // cold: nothing derived before (the first time these passwords meet a 7z/zip AES/RAR5 salt); warm: the same
        // candidates again (the list → background sniff → extract sequence on one archive)
        for (int r = 0; r < rounds; ++r) {
            for (const bool found : {false, true}) {
                if (r == 0)
                    coldCache();
                QList<Candidate> cands;
                for (int i = 0; i < 100; ++i)
                    cands.append({found && i == 99 ? right : QStringLiteral("wrong-%1").arg(i), QStringLiteral("bench")});
                const double cpu0 = cpuSeconds();
                QElapsedTimer t;
                t.start();
                const SniffResult s = sniff(d, cands);
                const qint64 wall = t.elapsed();
                const double cpu = cpuSeconds() - cpu0;
                printf("{\"case\":\"%s\",\"cache\":\"%s\",\"round\":%d,\"right_at_100\":%s,\"status\":%d,\"tried\":%d,\"cheap_rejected\":%d,"
                       "\"wall_ms\":%lld,\"cpu_s\":%.3f}\n",
                       qPrintable(c.name), r == 0 ? "cold" : "warm", r, found ? "true" : "false", int(s.status), s.tried, s.cheapRejected, wall, cpu);
                fflush(stdout);
            }
        }
    }
    return 0;
}
