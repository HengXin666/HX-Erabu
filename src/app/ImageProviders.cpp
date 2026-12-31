#include "ImageProviders.h"

#include "ThumbnailCache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImageReader>
#include <QRunnable>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>
#include <QUrl>

#include <algorithm>

namespace erabu {

namespace {

QImage loadThumb(const QString &path, int edge)
{
    const QString cached = cachedThumbnail(path, edge);
    if (cached.isEmpty() && QImageReader::imageFormat(path).isEmpty())
        return {}; // videos and others without a cached thumbnail keep their icon
    QImageReader reader(cached.isEmpty() ? path : cached);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid() && (full.width() > edge || full.height() > edge))
        reader.setScaledSize(full.scaled(edge, edge, Qt::KeepAspectRatio));
    return reader.read();
}

class ThumbJob : public QObject, public QRunnable
{
    Q_OBJECT
public:
    ThumbJob(QString path, int edge) : m_path(std::move(path)), m_edge(edge) {}
    void run() override { emit done(loadThumb(m_path, m_edge)); }
signals:
    void done(const QImage &image);

private:
    QString m_path;
    int m_edge;
};

class ThumbResponse : public QQuickImageResponse
{
public:
    ThumbResponse(const QString &path, QSize size)
    {
        auto *job = new ThumbJob(path, std::max({size.width(), size.height(), 64}));
        connect(job, &ThumbJob::done, this, [this](const QImage &img) {
            m_image = img;
            emit finished();
        });
        QThreadPool::globalInstance()->start(job);
    }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }

private:
    QImage m_image;
};

// carries the rendered icon back: it lives on the requesting thread, so `done` reaches the response there, and a
// response Qt Quick already deleted (cancelled) simply has no connection left
class IconJob : public QObject
{
    Q_OBJECT
signals:
    void done(const QImage &image);
};

class IconResponse : public QQuickImageResponse
{
public:
    IconResponse(const QString &name, int edge) : m_name(name)
    {
        auto *job = new IconJob;
        connect(job, &IconJob::done, this, [this](const QImage &img) {
            m_image = img;
            emit finished();
        });
        QMetaObject::invokeMethod(
            qApp,
            [job, name, edge] {
                emit job->done(renderThemeIcon(name, edge));
                job->deleteLater();
            },
            Qt::QueuedConnection);
    }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    // a null icon is an Image.Error, not a silently blank Ready
    QString errorString() const override
    {
        return m_image.isNull() ? QStringLiteral("no icon for %1 in theme %2").arg(m_name, QIcon::themeName()) : QString();
    }

private:
    QString m_name;
    QImage m_image;
};

} // namespace

QString cachedThumbnail(const QString &path, int size)
{
    const QString p = thumbnailFile(path, size);
    if (p.isEmpty())
        return {};
    QImageReader r(p);
    const QString mt = r.text(QStringLiteral("Thumb::MTime"));
    // a stale thumbnail (file changed since) is not used
    return mt.isEmpty() || mt.toLongLong() == QFileInfo(path).lastModified().toSecsSinceEpoch() ? p : QString();
}

QQuickImageResponse *ThumbProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    return new ThumbResponse(QUrl::fromPercentEncoding(id.toUtf8()), requestedSize);
}

void ensureIconSearchPaths()
{
    QStringList paths = QIcon::themeSearchPaths();
    if (std::any_of(paths.cbegin(), paths.cend(), [](const QString &p) { return !p.isEmpty() && !p.startsWith(QLatin1Char(':')); }))
        return;
    paths += QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("icons"), QStandardPaths::LocateDirectory);
    QIcon::setThemeSearchPaths(paths);
}

QImage renderThemeIcon(const QString &name, int edge)
{
    Q_ASSERT(QThread::currentThread() == qApp->thread());
    QIcon icon = QIcon::fromTheme(name);
    if (icon.isNull()) {
        const QString generic = name.section(QLatin1Char('-'), 0, 0) + QStringLiteral("-x-generic");
        icon = QIcon::fromTheme(generic, QIcon::fromTheme(QStringLiteral("text-x-generic")));
    }
    return icon.pixmap(edge, edge).toImage();
}

QQuickImageResponse *ThemeIconProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    const int edge = requestedSize.isValid() ? std::max(requestedSize.width(), requestedSize.height()) : 32;
    return new IconResponse(id, edge);
}

} // namespace erabu

#include "ImageProviders.moc"
