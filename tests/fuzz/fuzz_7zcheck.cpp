// The in-process 7z header parser and password check (SevenZipCheck, archive/SevenZipCheck.cpp): prepare() on the
// header, then verify() with the seeds' password and a wrong one, with and without a decode limit. In a fuzz build
// (FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION) the 7z key derivation is cut to 2^8 rounds so a run is not all SHA-256
#include "ArchiveEngine.h"
#include "FuzzCommon.h"
#include "Internal.h"

using namespace erabu::archive;
using namespace erabu::archive::detail;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzz::hermetic();
    const QString path = fuzz::writeInput(fuzz::scratch() + QStringLiteral("/7zcheck"), data, size);
    const Detection d = detect(path, DetectDepth::Quick);
    if (d.format != Format::SevenZip)
        return 0;
    View v(d);
    if (!v.open())
        return 0;
    const SevenZipCheck c = SevenZipCheck::prepare(v);
    (void)c.decodeBytes();
    (void)c.targetName();
    (void)c.targetIsHeader();
    if (c.state == SevenZipCheck::Unknown || c.state == SevenZipCheck::Plain || !c.canVerify())
        return 0;
    for (const QString &pw : {QStringLiteral("PW"), QStringLiteral("wrong")}) {
        Control control;
        const int got = c.verify(v, pw, &control, 1 << 20); // a big first file stops at 1 MiB (answer 3)
        if (got < 0 || got > 3)
            __builtin_trap();
    }
    Control control;
    (void)c.verify(v, QStringLiteral("PW"), &control, 64ull << 20);
    return 0;
}
