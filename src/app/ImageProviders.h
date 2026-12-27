// image://erabu-thumb/<path> (freedesktop thumbnail cache shared with Dolphin, else a scaled decode for
// images) and image://erabu-icon/<name> (the KDE icon theme)
#pragma once

#include <QQuickAsyncImageProvider>
#include <QQuickImageProvider>

namespace erabu {

class ThumbProvider : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};

class ThemeIconProvider : public QQuickImageProvider
{
public:
    ThemeIconProvider();
    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override;
};

// path of the cached thumbnail of a file for the given pixel size, or "" when none is fresh
QString cachedThumbnail(const QString &path, int size);

} // namespace erabu
