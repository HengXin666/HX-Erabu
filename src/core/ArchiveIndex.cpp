#include "ArchiveIndex.h"

#include <algorithm>

#include <QFileInfo>

namespace erabu {

namespace {

QString parentOf(const QString &path)
{
    const qsizetype slash = path.lastIndexOf(u'/');
    return slash < 0 ? QString() : path.left(slash);
}

QString clean(QString path)
{
    while (path.endsWith(u'/'))
        path.chop(1);
    while (path.startsWith(u'/'))
        path.remove(0, 1);
    return path;
}

} // namespace

std::optional<ArchivePath> splitArchivePath(const QString &path, const std::function<bool(const QString &)> &isArchiveFile)
{
    QString onDisk = path;
    while (!onDisk.isEmpty() && onDisk != QLatin1String("/") && !QFileInfo::exists(onDisk))
        onDisk = parentOf(onDisk);
    const QFileInfo fi(onDisk);
    if (onDisk.isEmpty() || !fi.isFile() || !isArchiveFile(fi.absoluteFilePath()))
        return std::nullopt;
    return ArchivePath{fi.absoluteFilePath(), clean(path.mid(onDisk.size()))};
}

void ArchiveIndex::clear()
{
    m_entries.clear();
    m_byPath.clear();
    m_children.clear();
    m_encrypted = m_raw = m_garbled = false;
}

void ArchiveIndex::ensureDir(const QString &dir)
{
    if (dir.isEmpty() || m_byPath.contains(dir))
        return;
    ensureDir(parentOf(dir));
    archive::Entry d;
    d.path = dir;
    d.isDir = true;
    m_byPath.insert(dir, m_entries.size());
    m_children[parentOf(dir)].append(m_entries.size());
    m_entries.append(d);
}

void ArchiveIndex::insert(archive::Entry e)
{
    e.path = clean(e.path);
    if (e.path.isEmpty() || e.path == QLatin1String(".") || e.path.startsWith(QLatin1String("../")))
        return; // nothing to show; the extract refuses these anyway
    m_encrypted = m_encrypted || e.encrypted;
    m_raw = m_raw || !e.rawPath.isEmpty();
    m_garbled = m_garbled || e.path.contains(QChar::ReplacementCharacter);
    ensureDir(parentOf(e.path));
    if (const auto it = m_byPath.constFind(e.path); it != m_byPath.cend()) {
        // a folder made up earlier, now listed for real (or a duplicate name: the later one wins)
        m_entries[*it] = std::move(e);
        return;
    }
    const QString parent = parentOf(e.path);
    m_byPath.insert(e.path, m_entries.size());
    m_children[parent].append(m_entries.size());
    m_entries.append(std::move(e));
}

void ArchiveIndex::add(const QList<archive::Entry> &batch)
{
    for (const archive::Entry &e : batch)
        insert(e);
}

void ArchiveIndex::redecode(const std::function<QString(const QByteArray &)> &decode)
{
    QList<archive::Entry> listed;
    for (archive::Entry &e : m_entries) {
        if (e.index < 0)
            continue; // made-up folders come back from their children
        if (!e.rawPath.isEmpty())
            e.path = decode(e.rawPath);
        listed.append(std::move(e));
    }
    clear();
    add(listed);
}

QList<archive::Entry> ArchiveIndex::children(const QString &dir) const
{
    QList<archive::Entry> out;
    const QList<qsizetype> rows = m_children.value(clean(dir));
    out.reserve(rows.size());
    for (qsizetype r : rows)
        out.append(m_entries.at(r));
    return out;
}

bool ArchiveIndex::isDir(const QString &inner) const
{
    const QString p = clean(inner);
    if (p.isEmpty())
        return true;
    const auto it = m_byPath.constFind(p);
    return it != m_byPath.cend() && m_entries.at(*it).isDir;
}

const archive::Entry *ArchiveIndex::file(const QString &inner) const
{
    const auto it = m_byPath.constFind(clean(inner));
    return it == m_byPath.cend() ? nullptr : &m_entries.at(*it);
}

ArchiveIndex::Facts ArchiveIndex::facts(const QStringList &inner) const
{
    Facts f;
    const auto add = [&f](const archive::Entry &e) {
        f.size += std::max<qint64>(0, e.size);
        f.packed = f.packed < 0 || e.packedSize < 0 ? -1 : f.packed + e.packedSize;
        f.encrypted |= e.encrypted;
        if (e.modified.isValid() && (!f.modified.isValid() || e.modified > f.modified))
            f.modified = e.modified;
    };
    for (const QString &p : inner) {
        const QString top = clean(p);
        const archive::Entry *e = top.isEmpty() ? nullptr : file(top);
        if (e && !e->isDir) {
            add(*e);
            continue;
        }
        if (!e && !top.isEmpty())
            continue;
        if (e && e->modified.isValid() && (!f.modified.isValid() || e->modified > f.modified))
            f.modified = e->modified;
        QList<QString> stack{top};
        while (!stack.isEmpty()) {
            const QString dir = stack.takeLast();
            for (qsizetype r : m_children.value(dir)) {
                const archive::Entry &c = m_entries.at(r);
                if (c.isDir) {
                    ++f.dirs;
                    stack.append(c.path);
                } else {
                    ++f.files;
                    add(c);
                }
            }
        }
    }
    return f;
}

QList<int> ArchiveIndex::selection(const QStringList &inner) const
{
    QList<int> out;
    QList<QString> stack;
    for (const QString &p : inner) {
        const archive::Entry *e = file(p);
        if (!e)
            continue;
        if (e->index >= 0)
            out.append(e->index);
        if (e->isDir)
            stack.append(clean(p));
    }
    while (!stack.isEmpty()) {
        const QString dir = stack.takeLast();
        for (qsizetype r : m_children.value(dir)) {
            const archive::Entry &c = m_entries.at(r);
            if (c.index >= 0)
                out.append(c.index);
            if (c.isDir)
                stack.append(clean(c.path));
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace erabu
