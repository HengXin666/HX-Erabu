// Shared by the fuzz targets: a private scratch dir, the input written to a file whose name the input picks (so the
// volume-set logic and the extension checks are exercised), and a hermetic environment (no 7zz, a throwaway vault).
#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <cstdint>
#include <cstdlib>

// libarchive allocates what a header declares; libFuzzer reports any single malloc over -malloc_limit_mb (= rss limit)
// as out-of-memory before the library can fail cleanly. ASan returns null for an allocation above this cap instead
// (allocator_may_return_null=1 in scripts/fuzz.sh), the way a real allocator would, so libarchive's ENOMEM path runs.
// Options from ASAN_OPTIONS are applied on top.
extern "C" __attribute__((used)) const char *__asan_default_options()
{
    return "allocator_may_return_null=1:max_allocation_size_mb=1536";
}

namespace fuzz {

inline QString scratch()
{
    static QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/hx-erabu-fuzz-XXXXXX"));
    return dir.path();
}

// once per process: no 7zz (the fuzzers test this process, not a child), XDG dirs and the vault in the scratch dir
inline void hermetic()
{
    static const bool once = [] {
        const QByteArray s = QFile::encodeName(scratch());
        setenv("PATH", "/nonexistent", 1);
        setenv("HX_ERABU_7ZZ", "/nonexistent", 1);
        setenv("HX_ERABU_VAULT_FILE", "1", 1);
        setenv("XDG_DATA_HOME", (s + "/xdg-data").constData(), 1);
        setenv("XDG_CACHE_HOME", (s + "/xdg-cache").constData(), 1);
        setenv("XDG_CONFIG_HOME", (s + "/xdg-config").constData(), 1);
        return true;
    }();
    (void)once;
}

// The first byte picks the name (and whether a sibling volume exists); the rest is the file. Returns the path.
inline QString writeInput(const QString &caseDir, const uint8_t *data, size_t size)
{
    static const char *const names[] = {"a.bin", "a.zip", "a.7z", "a.rar", "a.mp4", "a.7z.001", "a.part1.rar", "a.tar.gz",
                                        "a.zip.001", "a", "a.jpg", "a.mkv", "a.r00", "a.z01", "a.part01.rar", "a.001"};
    QDir(caseDir).removeRecursively();
    QDir().mkpath(caseDir + QStringLiteral("/in"));
    const uint8_t pick = size ? data[0] : 0;
    const QString name = QString::fromLatin1(names[pick & 15]);
    const QByteArray body = size ? QByteArray(reinterpret_cast<const char *>(data) + 1, qsizetype(size - 1)) : QByteArray();
    const QString path = caseDir + QStringLiteral("/in/") + name;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(body);
    f.close();
    if (pick & 0x10) { // a second volume: the same bytes under the next name of the set
        static const char *const next[] = {"a.002", "a.z01", "a.7z.002", "a.r00", "a.mp4.002", "a.7z.002", "a.part2.rar", "a.tar.gz.002",
                                           "a.zip.002", "a.002", "a.002", "a.002", "a.rar", "a.zip", "a.part02.rar", "a.002"};
        QFile::copy(path, caseDir + QStringLiteral("/in/") + QString::fromLatin1(next[pick & 15]));
    }
    return path;
}

} // namespace fuzz
