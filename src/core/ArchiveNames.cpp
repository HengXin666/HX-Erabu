#include "ArchiveNames.h"

#include <QDir>
#include <QFileInfo>

namespace erabu {

namespace {

// an item's name without its extension; a folder's name is whole (Arke stem_of)
QString stemOf(const NamedItem &item)
{
    const QFileInfo fi(QDir::cleanPath(item.path));
    const QString name = fi.fileName();
    if (item.isDir)
        return name;
    // Rust's file_stem: the part before the last dot, a leading dot belongs to the name
    const qsizetype dot = name.lastIndexOf(u'.');
    return dot > 0 ? name.left(dot) : name;
}

bool shareAStem(const QList<NamedItem> &items)
{
    const QString first = stemOf(items.constFirst());
    if (first.isEmpty())
        return false;
    for (const NamedItem &i : items)
        if (stemOf(i).compare(first, Qt::CaseInsensitive) != 0)
            return false;
    return true;
}

} // namespace

QString zipStemForTargets(const QString &dir, const QList<NamedItem> &items)
{
    if (items.isEmpty())
        return QStringLiteral("archive");
    const QString folder = QDir::cleanPath(dir);
    bool direct = !dir.isEmpty();
    for (const NamedItem &i : items)
        direct = direct && QFileInfo(QDir::cleanPath(i.path)).absolutePath() == folder;
    if (items.size() > 1 && direct && !shareAStem(items)) {
        const QString name = QFileInfo(folder).fileName();
        if (!name.trimmed().isEmpty())
            return name;
    }
    const QString stem = stemOf(items.constFirst());
    return stem.isEmpty() ? QStringLiteral("archive") : stem;
}

} // namespace erabu
