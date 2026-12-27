#include "Mounts.h"

#include <QFile>

#include <algorithm>

namespace erabu {

namespace {

// mountinfo escapes space, tab, newline and backslash as \ooo
QString unescape(const QByteArray &field)
{
    QByteArray out;
    out.reserve(field.size());
    for (qsizetype i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 3 < field.size()) {
            bool ok = false;
            const int v = field.mid(i + 1, 3).toInt(&ok, 8);
            if (ok) {
                out += static_cast<char>(v);
                i += 3;
                continue;
            }
        }
        out += field[i];
    }
    return QString::fromUtf8(out);
}

bool userMountPoint(const QString &p)
{
    return p.startsWith(QLatin1String("/run/media/")) || p.startsWith(QLatin1String("/media/"))
           || p.startsWith(QLatin1String("/mnt/"));
}

} // namespace

QList<Mount> parseMountInfo(const QByteArray &mountinfo)
{
    QList<Mount> out;
    for (const QByteArray &line : mountinfo.split('\n')) {
        // id parent major:minor root mountpoint options [optional...] - fstype source superoptions
        const QList<QByteArray> f = line.split(' ');
        const qsizetype dash = f.indexOf("-");
        if (f.size() < 7 || dash < 6 || dash + 2 >= f.size())
            continue;
        Mount m;
        m.path = unescape(f.at(4));
        m.fsType = QString::fromUtf8(f.at(dash + 1));
        m.device = unescape(f.at(dash + 2));
        if (!userMountPoint(m.path) || !m.device.startsWith(QLatin1Char('/')))
            continue;
        if (f.at(3) != "/")
            continue; // bind mounts of a subdirectory
        m.label = m.path.section(QLatin1Char('/'), -1);
        if (std::none_of(out.cbegin(), out.cend(), [&](const Mount &o) { return o.path == m.path; }))
            out.append(m);
    }
    return out;
}

QList<Mount> currentMounts()
{
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return parseMountInfo(f.readAll());
}

} // namespace erabu
