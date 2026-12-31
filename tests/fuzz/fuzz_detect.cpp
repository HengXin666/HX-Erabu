// detect(): head magic, Apate tail, zip EOCD at the tail, mp4 boxes / Matroska elements / image ends, the deep
// signature scan, volume sets; plus guessFromName on the chosen name and probeEncryption on what was found
#include "ArchiveEngine.h"
#include "FuzzCommon.h"

using namespace erabu::archive;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzz::hermetic();
    const QString path = fuzz::writeInput(fuzz::scratch() + QStringLiteral("/detect"), data, size);
    guessFromName(QFileInfo(path).fileName());
    const Detection quick = detect(path, DetectDepth::Quick);
    const Detection deep = detect(path, DetectDepth::Deep);
    for (const Detection &d : {quick, deep})
        if (d.isArchive())
            probeEncryption(d);
    return 0;
}
