#include "ImageProviders.h"

#include "ThumbnailCache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QRunnable>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>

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

ThemeIconProvider::ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

QPixmap ThemeIconProvider::requestPixmap(const QString &id, QSize *size, const QSize &requestedSize)
{
    const int edge = requestedSize.isValid() ? std::max(requestedSize.width(), requestedSize.height()) : 32;
    QIcon icon = QIcon::fromTheme(id);
    if (icon.isNull()) {
        const QString generic = id.section(QLatin1Char('-'), 0, 0) + QStringLiteral("-x-generic");
        icon = QIcon::fromTheme(generic, QIcon::fromTheme(QStringLiteral("text-x-generic")));
    }
    const QPixmap pm = icon.pixmap(edge, edge);
    if (size)
        *size = pm.size();
    return pm;
}

} // namespace erabu

#include "ImageProviders.moc"
