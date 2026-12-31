// erabu-detectbench FILE [quick|deep|marker] [--cold]: one detection, its time and what it found (PR timings, #29).
// --cold drops the file from the page cache first (posix_fadvise DONTNEED), so Deep reads it from the disk.
#include "ArchiveEngine.h"
#include "Internal.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>

#include <cstdio>

#include <fcntl.h>
#include <unistd.h>

using namespace erabu::archive;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() < 2) {
        std::fprintf(stderr, "usage: erabu-detectbench FILE [quick|deep|marker] [--cold]\n");
        return 2;
    }
    const QString file = args[1];
    const QString mode = args.value(2, QStringLiteral("quick"));
    if (args.contains(QStringLiteral("--cold"))) {
        const int fd = ::open(QFile::encodeName(file).constData(), O_RDONLY);
        if (fd >= 0) {
            ::fdatasync(fd);
            ::posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
            ::close(fd);
        }
    }
    DetectOptions o;
    o.depth = mode == QLatin1String("deep") ? DetectDepth::Deep : DetectDepth::Quick;
    QElapsedTimer t;
    t.start();
    const Detection d = mode == QLatin1String("marker") ? [&] {
        o.volumes = false;
        return detail::detectImpl(file, o, 1024 * 1024);
    }() : detect(file, o);
    const qint64 ns = t.nsecsElapsed();
    std::printf("%s\t%s\t%.2f ms\tformat=%s disguise=%d offset=%lld scanEnd=%lld\t%s\n", qPrintable(mode), qPrintable(file), ns / 1e6,
                qPrintable(detail::formatName(d.format)), int(d.disguise), d.payload.offset, d.scanEnd, qPrintable(d.description));
    return 0;
}
