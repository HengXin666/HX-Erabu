// Name decoding: the encoding guess over a set of raw names (UTF-8 / CP932 / GB18030 / Big5 statistics) and
// decodeName with every encoding; the input is newline-separated raw names
#include "ArchiveEngine.h"
#include "Internal.h"
#include "FuzzCommon.h"

using namespace erabu::archive;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const QByteArray in(reinterpret_cast<const char *>(data), qsizetype(size));
    QList<QByteArray> names = in.split('\n');
    if (names.size() > 4096)
        names.resize(4096);
    const QByteArray guessed = detail::guessEncoding(names);
    for (const QByteArray &n : names) {
        for (const char *enc : {encodings::Auto, encodings::Utf8, encodings::ShiftJis, encodings::Gbk, encodings::Big5})
            decodeName(n, QByteArray(enc));
        decodeName(n, guessed);
        detail::safeRelative(decodeName(n, guessed));
    }
    return 0;
}
