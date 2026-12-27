#include "ThumbnailCache.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>

namespace erabu {

QString thumbnailFile(const QString &path, int edge)
{
    static const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/thumbnails/");
    const QByteArray uri = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toEncoded();
    const QString name = QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex()) + QStringLiteral(".png");
    static const struct { const char *dir; int edge; } sizes[] = {{"normal/", 128}, {"large/", 256}, {"x-large/", 512}, {"xx-large/", 1024}};
    QString best;
    for (const auto &s : sizes) {
        const QString p = base + QLatin1String(s.dir) + name;
        if (!QFileInfo::exists(p))
            continue;
        best = p;
        if (s.edge >= edge)
            break;
    }
    return best;
}

} // namespace erabu
