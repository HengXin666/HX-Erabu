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

namespace {
// platform linux/clipboard.rs PNG and TEXT_TYPES, in the order read_data tries them
const QString kPng = QStringLiteral("image/png");
const QStringList &textTypes()
{
    static const QStringList t{QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("UTF8_STRING"), QStringLiteral("text/plain")};
    return t;
}
} // namespace

bool offersPasteData(const QStringList &formats)
{
    for (const QString &f : formats) {
        if (f == kPng || textTypes().contains(f))
            return true;
    }
    return false;
}

std::optional<PastedData> readPasteData(const QStringList &formats, const std::function<QByteArray(const QString &)> &read)
{
    if (formats.contains(kPng)) {
        const QByteArray png = read(kPng);
        if (!png.isEmpty())
            return PastedData{QStringLiteral("png"), trimPng(png)};
    }
    for (const QString &t : textTypes()) {
        if (!formats.contains(t))
            continue;
        const QByteArray text = read(t);
        // find_map: the first type that reads at all, even empty; empty text pastes nothing
        return text.isEmpty() ? std::nullopt : std::optional<PastedData>(PastedData{QStringLiteral("txt"), QString::fromUtf8(text).toUtf8()});
    }
    return std::nullopt;
}

QByteArray trimPng(QByteArray png)
{
    const qsizetype at = png.lastIndexOf("IEND");
    if (at >= 0)
        png.truncate(qMin(at + 8, png.size())); // the chunk's name, then its 4-byte checksum
    return png;
}

QString pastedFileName(const QString &word, const QDateTime &when, const QString &ext, const QSet<QString> &existingLower)
{
    const QString stem = word + QLatin1Char(' ') + when.toString(QStringLiteral("yyyy-MM-dd HHmmss"));
    const QString first = stem + QLatin1Char('.') + ext;
    if (!existingLower.contains(first.toLower()))
        return first;
    for (int n = 2; n < 100000; ++n) {
        const QString c = QStringLiteral("%1 (%2).%3").arg(stem).arg(n).arg(ext);
        if (!existingLower.contains(c.toLower()))
            return c;
    }
    return first;
}

} // namespace erabu
