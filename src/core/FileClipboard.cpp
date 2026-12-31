#include "FileClipboard.h"

#include <QUrl>

namespace erabu {

namespace {
constexpr char kKdeCut[] = "application/x-kde-cutselection";
constexpr char kGnome[] = "x-special/gnome-copied-files";
} // namespace

QMimeData *encodeClipboardFiles(const QStringList &paths, bool cut)
{
    auto *m = new QMimeData;
    QList<QUrl> urls;
    QByteArray gnome = cut ? "cut" : "copy";
    for (const QString &p : paths) {
        const QUrl u = QUrl::fromLocalFile(p);
        urls.append(u);
        gnome += '\n' + u.toEncoded();
    }
    m->setUrls(urls);
    m->setData(QString::fromLatin1(kKdeCut), cut ? "1" : "0");
    m->setData(QString::fromLatin1(kGnome), gnome);
    m->setText(paths.join(QLatin1Char('\n')));
    return m;
}

ClipboardFiles decodeClipboardFiles(const QMimeData *data)
{
    ClipboardFiles out;
    if (!data)
        return out;
    QList<QUrl> urls = data->urls();
    const QByteArray gnome = data->data(QString::fromLatin1(kGnome));
    if (urls.isEmpty() && !gnome.isEmpty()) {
        const QList<QByteArray> lines = gnome.split('\n');
        for (qsizetype i = 1; i < lines.size(); ++i) {
            if (!lines.at(i).trimmed().isEmpty())
                urls.append(QUrl::fromEncoded(lines.at(i).trimmed()));
        }
    }
    for (const QUrl &u : std::as_const(urls)) {
        if (u.isLocalFile())
            out.paths.append(u.toLocalFile());
    }
    const QByteArray kde = data->data(QString::fromLatin1(kKdeCut));
    out.cut = !kde.isEmpty() ? kde.startsWith('1') : gnome.startsWith("cut");
    return out;
}

} // namespace erabu
