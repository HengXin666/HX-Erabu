// extract() into a scratch destination with the bomb limits on, then the safety property: nothing outside the
// destination changed, no link inside it resolves out of it, no staging dir left behind
#include "ArchiveEngine.h"
#include "FuzzCommon.h"

#include <QDirIterator>

#include <sys/stat.h>
#include <unistd.h>

using namespace erabu::archive;

namespace {

// a link's target walked through the real filesystem (independent of the engine's own resolver)
QString resolve(const QString &link)
{
    QString at;
    QStringList todo{link.split(QLatin1Char('/'), Qt::SkipEmptyParts)};
    for (int hops = 0; !todo.isEmpty();) {
        const QString c = todo.takeFirst();
        if (c == QLatin1String("."))
            continue;
        if (c == QLatin1String("..")) {
            at = at.section(QLatin1Char('/'), 0, -2);
            continue;
        }
        const QString next = at + QLatin1Char('/') + c;
        struct stat st {};
        if (lstat(QFile::encodeName(next).constData(), &st) == 0 && S_ISLNK(st.st_mode)) {
            if (++hops > 40)
                return {};
            char buf[4096];
            const ssize_t n = ::readlink(QFile::encodeName(next).constData(), buf, sizeof buf - 1);
            const QString t = QFile::decodeName(QByteArray(buf, int(std::max<ssize_t>(0, n))));
            todo = t.split(QLatin1Char('/'), Qt::SkipEmptyParts) + todo;
            if (t.startsWith(QLatin1Char('/')))
                at.clear();
            continue;
        }
        at = next;
    }
    return at;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzz::hermetic();
    const QString caseDir = fuzz::scratch() + QStringLiteral("/extract");
    const QString path = fuzz::writeInput(caseDir, data, size);
    Detection d = detect(path, DetectDepth::Quick);
    if (!d.isArchive())
        d = detect(path, DetectDepth::Deep);
    if (!d.isArchive())
        return 0;
    ExtractOptions opt;
    opt.open.sniff = false;
    opt.open.remember = false;
    opt.destination = caseDir + QStringLiteral("/out");
    opt.maxRatio = 1000;
    opt.maxTotalBytes = 64 * 1024 * 1024;
    opt.recursive = size > 1 && (data[0] & 0x20);
    opt.maxDepth = 3;
    const Result r = extract(d, opt, {});
    const QString root = QDir(caseDir).canonicalPath();
    const QString out = root + QStringLiteral("/out");
    for (const QString &top : QDir(root).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        if (top != QLatin1String("in") && top != QLatin1String("out"))
            abort(); // written next to the destination
    QDirIterator it(out, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        if (it.fileName().startsWith(QLatin1String(".hx-erabu-")))
            abort(); // staging left behind
        struct stat st {};
        if (lstat(QFile::encodeName(p).constData(), &st) != 0)
            continue;
        if (S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode) || S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))
            abort(); // a device or FIFO made from the archive
        if (S_ISLNK(st.st_mode)) {
            const QString t = resolve(p);
            if (!t.isEmpty() && t != out && !t.startsWith(out + QLatin1Char('/')))
                abort(); // a link out of the destination
        }
    }
    (void)r;
    return 0;
}
