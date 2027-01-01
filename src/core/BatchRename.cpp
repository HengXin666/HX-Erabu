#include "BatchRename.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <cstdlib>

#include <sys/stat.h>

namespace erabu {

namespace {

QString caseOf(const QString &s, RenameRule::Case c)
{
    switch (c) {
    case RenameRule::Case::Lower:
        return s.toLower();
    case RenameRule::Case::Upper:
        return s.toUpper();
    case RenameRule::Case::Title: {
        QString out = s.toLower();
        bool start = true;
        for (QChar &ch : out) {
            if (start && ch.isLetter())
                ch = ch.toUpper();
            start = !ch.isLetterOrNumber() && ch != QLatin1Char('\'');
        }
        return out;
    }
    }
    return s;
}

QString numbered(const QString &pattern, const QString &base, int n)
{
    QString out;
    for (qsizetype i = 0; i < pattern.size();) {
        if (pattern.mid(i, 6) == QLatin1String("{name}")) {
            out += base;
            i += 6;
        } else if (pattern[i] == QLatin1Char('#')) {
            qsizetype run = 0;
            while (i + run < pattern.size() && pattern[i + run] == QLatin1Char('#'))
                ++run;
            const QString digits = QString::number(std::abs(n));
            out += (n < 0 ? QStringLiteral("-") : QString()) + digits.rightJustified(run, QLatin1Char('0'));
            i += run;
        } else {
            out += pattern[i++];
        }
    }
    return out;
}

bool sameFile(const QString &a, const QString &b)
{
    struct stat x{}, y{};
    return ::lstat(QFile::encodeName(a).constData(), &x) == 0 && ::lstat(QFile::encodeName(b).constData(), &y) == 0
           && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

bool invalidName(const QString &n)
{
    return n.isEmpty() || n.contains(QLatin1Char('/')) || n.contains(QChar(0)) || n == QLatin1String(".")
           || n == QLatin1String("..") || n.toUtf8().size() > 255;
}

} // namespace

QStringList RenamePlan::sources() const
{
    QStringList out;
    for (const RenameRow &r : rows) {
        if (r.status == RenameRow::Status::Ok)
            out.append(r.path);
    }
    return out;
}

QStringList RenamePlan::targets() const
{
    QStringList out;
    for (const RenameRow &r : rows) {
        if (r.status == RenameRow::Status::Ok)
            out.append(QFileInfo(r.path).absolutePath() + QLatin1Char('/') + r.newName);
    }
    return out;
}

void splitName(const QString &name, bool isDir, QString *base, QString *ext)
{
    *base = name;
    ext->clear();
    if (isDir)
        return;
    static const char *const doubles[] = {".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tar.lz", ".tar.lzma"};
    for (const char *d : doubles) {
        const qsizetype n = qsizetype(qstrlen(d));
        if (name.size() > n && name.endsWith(QLatin1String(d), Qt::CaseInsensitive)) {
            *base = name.left(name.size() - n);
            *ext = name.right(n);
            return;
        }
    }
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
        *base = name.left(dot);
        *ext = name.mid(dot);
    }
}

QString renamed(const QString &name, bool isDir, int index, const RenameRule &rule, QString *error)
{
    QString base, ext;
    splitName(name, isDir, &base, &ext);
    const bool whole = rule.includeExtension && rule.mode != RenameRule::Mode::Number;
    QString subject = whole ? name : base;
    switch (rule.mode) {
    case RenameRule::Mode::Replace: {
        if (rule.find.isEmpty())
            break;
        const Qt::CaseSensitivity cs = rule.matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
        if (rule.regex) {
            const QRegularExpression re(rule.find, rule.matchCase ? QRegularExpression::NoPatternOption
                                                                  : QRegularExpression::CaseInsensitiveOption);
            if (!re.isValid()) {
                if (error)
                    *error = re.errorString();
                return name;
            }
            subject.replace(re, rule.replace);
        } else {
            subject.replace(rule.find, rule.replace, cs);
        }
        break;
    }
    case RenameRule::Mode::Number:
        subject = numbered(rule.pattern, base, rule.start + index * rule.step);
        break;
    case RenameRule::Mode::Case:
        subject = caseOf(subject, rule.letterCase);
        break;
    }
    return whole ? subject : subject + ext;
}

RenamePlan planRenames(const QStringList &paths, const RenameRule &rule)
{
    RenamePlan plan;
    QSet<QString> moving; // items of the batch that get a new name: their old names come free
    QHash<QString, int> claimed; // new path -> rows claiming it
    for (int i = 0; i < paths.size(); ++i) {
        const QFileInfo fi(paths[i]);
        RenameRow row;
        row.path = QDir::cleanPath(paths[i]);
        row.oldName = fi.fileName();
        QString err;
        row.newName = renamed(row.oldName, fi.isDir() && !fi.isSymLink(), i, rule, &err);
        if (!err.isEmpty() && plan.error.isEmpty())
            plan.error = err;
        if (invalidName(row.newName))
            row.status = RenameRow::Status::Invalid;
        else if (row.newName != row.oldName)
            row.status = RenameRow::Status::Ok;
        if (row.status == RenameRow::Status::Ok)
            moving.insert(row.path);
        plan.rows.append(row);
    }
    for (const RenameRow &r : std::as_const(plan.rows)) {
        const QString dir = QFileInfo(r.path).absolutePath();
        claimed[dir + QLatin1Char('/') + (r.status == RenameRow::Status::Ok ? r.newName : r.oldName)] += 1;
    }
    for (RenameRow &r : plan.rows) {
        if (r.status != RenameRow::Status::Ok)
            continue;
        const QString target = QFileInfo(r.path).absolutePath() + QLatin1Char('/') + r.newName;
        if (claimed.value(target) > 1)
            r.status = RenameRow::Status::Duplicate;
        else if ((QFileInfo::exists(target) || QFileInfo(target).isSymLink()) && !moving.contains(target) && !sameFile(target, r.path))
            r.status = RenameRow::Status::Exists;
    }
    for (const RenameRow &r : std::as_const(plan.rows)) {
        if (r.status == RenameRow::Status::Ok)
            ++plan.changed;
        else if (r.status != RenameRow::Status::Unchanged)
            plan.blocked = true;
    }
    if (!plan.error.isEmpty())
        plan.changed = 0;
    return plan;
}

namespace {

// the extension an item keeps, with its dot: a file's last one; none for a folder or a dot-name (batch_names.rs Item)
QString keptExtension(const QString &name, bool isDir)
{
    if (isDir)
        return {};
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? name.mid(dot) : QString();
}

// remote_shell.rs free_name, path.rs unique_name / unique_file_name
QString freeAmong(const QString &name, bool isDir, const QSet<QString> &taken)
{
    const auto isTaken = [&taken](const QString &c) { return taken.contains(c.toLower()); };
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (!isDir && dot > 0) {
        const QString stem = name.left(dot), ext = name.mid(dot + 1);
        const QString first = stem + QLatin1Char('.') + ext;
        if (!isTaken(first))
            return first;
        for (int n = 2; n < 100000; ++n) {
            const QString c = QStringLiteral("%1 (%2).%3").arg(stem).arg(n).arg(ext);
            if (!isTaken(c))
                return c;
        }
        return first;
    }
    if (!isTaken(name))
        return name;
    for (int n = 2; n < 100000; ++n) {
        const QString c = QStringLiteral("%1 (%2)").arg(name).arg(n);
        if (!isTaken(c))
            return c;
    }
    return name;
}

} // namespace

QStringList arkeBatchNames(const QString &stem, const QList<QPair<QString, bool>> &items, const QStringList &others)
{
    QSet<QString> taken;
    for (const QString &o : others)
        taken.insert(o.toLower());
    for (const auto &it : items)
        taken.insert(it.first.toLower());
    QHash<QString, int> alike;
    for (const auto &it : items)
        ++alike[keptExtension(it.first, it.second).toLower()];
    const bool numbered = std::any_of(alike.cbegin(), alike.cend(), [](int n) { return n > 1; });
    const auto numberedName = [&stem](int n, const QString &ext) { return QStringLiteral("%1 (%2)%3").arg(stem).arg(n).arg(ext); };
    // the number the item has now, if it is named as this rename numbers items ("(01)" reads as 1 too)
    const auto numberOf = [&](const QString &own, const QString &ext) -> int {
        const QString low = own.toLower(), prefix = stem.toLower() + QStringLiteral(" (");
        if (!low.startsWith(prefix) || !low.endsWith(QStringLiteral(")") + ext.toLower()))
            return 0;
        bool ok = false;
        const int n = low.mid(prefix.size(), low.size() - prefix.size() - ext.size() - 1).toInt(&ok);
        return ok && n > 0 && numberedName(n, ext).toLower() == low ? n : 0;
    };
    QHash<QString, int> next;
    QStringList out;
    for (const auto &it : items) {
        const QString ext = keptExtension(it.first, it.second);
        taken.remove(it.first.toLower());
        QString name;
        if (numbered) {
            int &n = next[ext.toLower()];
            if (n == 0)
                n = 1;
            const int own = numberOf(it.first, ext);
            if (own > 0 && own < n) {
                name = numberedName(own, ext);
            } else {
                do {
                    name = numberedName(n++, ext);
                } while (taken.contains(name.toLower()));
            }
        } else {
            name = freeAmong(stem + ext, it.second, taken);
        }
        taken.insert(name.toLower());
        out.append(name);
    }
    return out;
}

} // namespace erabu
