#include "PickRequest.h"

#include <QFileInfo>

#include <algorithm>

namespace erabu {

// a path holds no NUL, so NULs at either end are padding: the trailing one portals send, and the leading zero
// bytes glib 2.90's gdbus sent before a lone b'...' value (seen on the owner's machine)
QString pathFromBytes(const QByteArray &bytes)
{
    qsizetype from = 0, to = bytes.size();
    while (from < to && bytes.at(from) == '\0')
        ++from;
    while (to > from && bytes.at(to - 1) == '\0')
        --to;
    return QFile::decodeName(bytes.sliced(from, to - from));
}

QString withFilterExtension(const QString &name, const FileFilter &filter)
{
    const QString ext = filter.firstExtension();
    if (name.isEmpty() || ext.isEmpty() || !QFileInfo(name).suffix().isEmpty())
        return name;
    return name + QLatin1Char('.') + ext;
}

PickRequest PickRequest::fromOptions(PickMode mode, const QString &appId, const QString &parentWindow,
                                     const QString &title, const QVariantMap &o)
{
    PickRequest r;
    r.mode = mode;
    r.appId = appId;
    r.parentWindow = parentWindow;
    r.title = title;
    r.acceptLabel = o.value(QStringLiteral("accept_label")).toString();
    r.multiple = mode == PickMode::Open && o.value(QStringLiteral("multiple")).toBool();
    r.directory = (mode == PickMode::Open || mode == PickMode::SaveFiles) && o.value(QStringLiteral("directory")).toBool();
    r.modal = o.value(QStringLiteral("modal"), true).toBool();
    if (mode == PickMode::SaveFiles)
        r.directory = true;

    for (const QVariant &fv : o.value(QStringLiteral("filters")).toList()) {
        FileFilter f = FileFilter::fromPlain(fv);
        if (!f.name.isEmpty() || !f.patterns.isEmpty())
            r.filters.append(f);
    }
    if (o.contains(QStringLiteral("current_filter"))) {
        const FileFilter cur = FileFilter::fromPlain(o.value(QStringLiteral("current_filter")));
        r.currentFilter = r.filters.indexOf(cur);
        if (r.currentFilter < 0 && !cur.patterns.isEmpty()) {
            r.filters.prepend(cur); // the spec allows a current filter that is not in the list
            r.currentFilter = 0;
        }
    }
    if (r.currentFilter < 0 && !r.filters.isEmpty())
        r.currentFilter = 0;

    for (const QVariant &cv : o.value(QStringLiteral("choices")).toList()) {
        const QVariantList parts = cv.toList();
        if (parts.size() < 4)
            continue;
        Choice c;
        c.id = parts.at(0).toString();
        c.label = parts.at(1).toString();
        for (const QVariant &ov : parts.at(2).toList()) {
            const QVariantList pair = ov.toList();
            if (pair.size() >= 2)
                c.options.append({pair.at(0).toString(), pair.at(1).toString()});
        }
        c.selected = parts.at(3).toString();
        if (c.isCheckbox() && c.selected != QLatin1String("true"))
            c.selected = QStringLiteral("false");
        if (!c.isCheckbox() && (c.selected.isEmpty() || std::none_of(c.options.cbegin(), c.options.cend(),
                                                                       [&](const auto &p) { return p.first == c.selected; })))
            c.selected = c.options.constFirst().first;
        if (!c.id.isEmpty())
            r.choices.append(c);
    }

    r.currentFolder = pathFromBytes(o.value(QStringLiteral("current_folder")).toByteArray());
    r.currentName = o.value(QStringLiteral("current_name")).toString();
    r.currentFile = pathFromBytes(o.value(QStringLiteral("current_file")).toByteArray());
    if (!r.currentFile.isEmpty() && mode == PickMode::Save) {
        const QFileInfo fi(r.currentFile);
        if (r.currentFolder.isEmpty())
            r.currentFolder = fi.absolutePath();
        if (r.currentName.isEmpty())
            r.currentName = fi.fileName();
    }
    for (const QVariant &fv : o.value(QStringLiteral("files")).toList())
        r.files.append(pathFromBytes(fv.toByteArray()));
    return r;
}

} // namespace erabu
