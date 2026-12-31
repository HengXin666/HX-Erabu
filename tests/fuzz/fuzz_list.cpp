// list() through libarchive (7zz is off), probeEncryption, and openEntry of the first entries read to the end
#include "ArchiveEngine.h"
#include "FuzzCommon.h"

using namespace erabu::archive;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzz::hermetic();
    const QString path = fuzz::writeInput(fuzz::scratch() + QStringLiteral("/list"), data, size);
    Detection d = detect(path, DetectDepth::Quick);
    if (!d.isArchive())
        d = detect(path, DetectDepth::Deep);
    if (!d.isArchive())
        return 0;
    probeEncryption(d);
    OpenOptions opt;
    opt.sniff = false;
    opt.remember = false;
    int n = 0;
    list(d, opt, [&](const QList<Entry> &batch) {
        n += int(batch.size());
        return n < 100000;
    });
    for (int i = 0; i < std::min(n, 3); ++i) {
        Result r;
        auto dev = openEntry(d, i, opt, &r);
        if (!dev)
            continue;
        char buf[65536];
        qint64 total = 0;
        for (qint64 got; (got = dev->read(buf, sizeof buf)) > 0 && total < 64 * 1024 * 1024;)
            total += got;
    }
    return 0;
}
