// image://erabu-thumb/<path> (freedesktop thumbnail cache shared with Dolphin, else a scaled decode for
// images) and image://erabu-icon/<name> (the KDE icon theme). Qt Quick calls both on its QQuickPixmapReader thread
// when an Image is asynchronous, so neither touches QIcon or QPixmap there
#pragma once

#include <QQuickAsyncImageProvider>

namespace erabu {

class ThumbProvider : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};

// QIcon and its theme loader are GUI-thread only: the response renders on the GUI thread and hands back a QImage
class ThemeIconProvider : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};

// platforms with no desktop theme (offscreen: tests, benches, headless shots) leave Qt only :/icons to search, so every
// theme icon would be null; this adds the XDG icon dirs the desktop themes give. A no-op when a theme gave real paths
void ensureIconSearchPaths();

// the theme icon `name` (else its mime group's generic icon, else text-x-generic) at edge x edge; GUI thread only
QImage renderThemeIcon(const QString &name, int edge);

// path of the cached thumbnail of a file for the given pixel size, or "" when none is fresh
QString cachedThumbnail(const QString &path, int size);

} // namespace erabu
