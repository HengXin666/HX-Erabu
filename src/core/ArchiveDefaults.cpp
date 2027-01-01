#include "ArchiveDefaults.h"

#include "update/state_file.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>

namespace erabu::integration {

namespace {

const QString kGroup = QStringLiteral("[Default Applications]");
constexpr int kSchema = 1;

struct Replaced
{
    QString file;
    QString mime;
    std::optional<QString> previous; // none: the type had no default in that file
    bool operator==(const Replaced &o) const { return file == o.file && mime == o.mime && previous == o.previous; }
};

// the value of the trimmed line when it sets key
std::optional<QString> valueOf(const QString &line, const QString &key)
{
    if (line.startsWith(u'#'))
        return std::nullopt;
    const qsizetype eq = line.indexOf(u'=');
    if (eq < 0 || line.left(eq).trimmed() != key)
        return std::nullopt;
    return line.mid(eq + 1).trimmed();
}

QString firstId(const QString &value)
{
    for (const QString &id : value.split(u';')) {
        if (!id.trimmed().isEmpty())
            return id.trimmed();
    }
    return {};
}

// id first, then the ids named before but id
QString oursFirst(const std::optional<QString> &current, const QString &id)
{
    QString out = id + u';';
    if (current) {
        for (const QString &other : current->split(u';')) {
            const QString o = other.trimmed();
            if (!o.isEmpty() && o != id)
                out += o + u';';
        }
    }
    return out;
}

std::optional<QString> readOptional(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.exists())
        return std::nullopt;
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = path + QStringLiteral(": ") + f.errorString();
        return QString(); // unreadable: callers check error
    }
    return QString::fromUtf8(f.readAll());
}

// atomically, through the link to where a linked list (a dotfiles folder) really is, keeping its permissions
bool writeAtomically(const QString &path, const QString &text, QString *error)
{
    const QFileInfo fi(path);
    const QString target = fi.isSymLink() ? fi.canonicalFilePath() : path;
    QDir().mkpath(QFileInfo(target).absolutePath());
    const QFile::Permissions perm = QFileInfo::exists(target) ? QFile::permissions(target) : QFile::Permissions();
    QSaveFile out(target);
    out.setDirectWriteFallback(false);
    const QByteArray data = text.toUtf8();
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        if (error)
            *error = target + QStringLiteral(": ") + out.errorString();
        return false;
    }
    if (perm)
        QFile::setPermissions(target, perm);
    return true;
}

// the lists being changed, each read once and written once
class Edits
{
public:
    explicit Edits(QString *error) : m_error(error) {}
    // nullptr on a failed read
    QString *text(const QString &file)
    {
        for (Entry &e : m_entries)
            if (e.file == file)
                return &e.text;
        QString err;
        const auto read = readOptional(file, &err);
        if (!err.isEmpty()) {
            if (m_error)
                *m_error = err;
            return nullptr;
        }
        m_entries.append({file, read.value_or(QString()), false});
        return &m_entries.last().text;
    }
    bool set(const QString &file, const QString &mime, const std::optional<QString> &value)
    {
        QString *t = text(file);
        if (!t)
            return false;
        *t = withDefault(*t, mime, value);
        for (Entry &e : m_entries)
            if (e.file == file)
                e.changed = true;
        return true;
    }
    std::optional<int> write()
    {
        int written = 0;
        for (const Entry &e : std::as_const(m_entries)) {
            if (!e.changed)
                continue;
            if (!writeAtomically(e.file, e.text, m_error))
                return std::nullopt;
            ++written;
        }
        return written;
    }

private:
    struct Entry
    {
        QString file, text;
        bool changed;
    };
    QList<Entry> m_entries;
    QString *m_error;
};

// the file whose default for mime counts: the first of the desktops' own lists that names one, else mimeapps.list
std::optional<QString> countingList(const DefaultsPlaces &places, const QString &mime, Edits &edits)
{
    for (const QString &desktop : places.desktops) {
        const QString list = QDir(places.configHome).filePath(desktop + QStringLiteral("-mimeapps.list"));
        if (!QFileInfo::exists(list))
            continue;
        const QString *text = edits.text(list);
        if (!text)
            return std::nullopt;
        const auto v = defaultValue(*text, mime);
        if (v && !firstId(*v).isEmpty())
            return list;
    }
    return QDir(places.configHome).filePath(QStringLiteral("mimeapps.list"));
}

QList<Replaced> loadRecord(const DefaultsPlaces &places, bool *ok)
{
    hxui::update::StateFile f(places.record, kSchema, {QStringLiteral("defaults")}, QStringLiteral("version"));
    const auto loaded = f.load();
    *ok = loaded.status != hxui::update::StateFile::Status::Newer;
    QList<Replaced> out;
    for (const QJsonValue &v : loaded.data.value(QStringLiteral("defaults")).toArray()) {
        const QJsonObject o = v.toObject();
        Replaced r{o.value(QStringLiteral("file")).toString(), o.value(QStringLiteral("mime")).toString(), std::nullopt};
        if (o.value(QStringLiteral("previous")).isString())
            r.previous = o.value(QStringLiteral("previous")).toString();
        if (!r.file.isEmpty() && !r.mime.isEmpty())
            out.append(r);
    }
    return out;
}

bool saveRecord(const DefaultsPlaces &places, const QList<Replaced> &record, QString *error)
{
    QJsonArray arr;
    for (const Replaced &r : record)
        arr.append(QJsonObject{{QStringLiteral("file"), r.file},
                               {QStringLiteral("mime"), r.mime},
                               {QStringLiteral("previous"), r.previous ? QJsonValue(*r.previous) : QJsonValue()}});
    QDir().mkpath(QFileInfo(places.record).absolutePath());
    hxui::update::StateFile f(places.record, kSchema, {QStringLiteral("defaults")}, QStringLiteral("version"));
    f.load();
    if (!f.save(QJsonObject{{QStringLiteral("defaults"), arr}})) {
        if (error)
            *error = f.error();
        return false;
    }
    return true;
}

} // namespace

DefaultsPlaces DefaultsPlaces::user(const QString &dataHome)
{
    DefaultsPlaces p;
    const QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    p.configHome = config.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : config;
    for (const QString &d : qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':', Qt::SkipEmptyParts))
        p.desktops.append(d.toLower());
    p.record = QDir(dataHome).filePath(QStringLiteral("hx-erabu/archive-defaults.json"));
    return p;
}

QStringList mimeTypesOf(const QByteArray &desktopEntry)
{
    for (const QByteArray &line : desktopEntry.split('\n')) {
        if (line.startsWith("MimeType="))
            return QString::fromUtf8(line.mid(9)).split(u';', Qt::SkipEmptyParts);
    }
    return {};
}

std::optional<QString> defaultValue(const QString &text, const QString &mime)
{
    bool inside = false;
    std::optional<QString> found;
    for (const QString &raw : text.split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith(u'['))
            inside = line == kGroup;
        else if (inside) {
            if (auto v = valueOf(line, mime))
                found = v;
        }
    }
    return found;
}

QString withDefault(const QString &text, const QString &mime, const std::optional<QString> &value)
{
    QStringList lines = text.split(u'\n');
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast(); // the newline that ends the file
    const std::optional<QString> entry = value ? std::optional<QString>(mime + u'=' + *value) : std::nullopt;
    qsizetype start = -1;
    for (qsizetype i = 0; i < lines.size(); ++i)
        if (lines.at(i).trimmed() == kGroup) {
            start = i;
            break;
        }
    if (start < 0) {
        if (entry) {
            if (!lines.isEmpty() && !lines.last().trimmed().isEmpty())
                lines.append(QString());
            lines.append(kGroup);
            lines.append(*entry);
        }
    } else {
        qsizetype end = lines.size();
        for (qsizetype i = start + 1; i < lines.size(); ++i)
            if (lines.at(i).trimmed().startsWith(u'[')) {
                end = i;
                break;
            }
        QList<qsizetype> set;
        for (qsizetype i = start + 1; i < end; ++i)
            if (valueOf(lines.at(i).trimmed(), mime))
                set.append(i);
        if (!set.isEmpty()) {
            for (qsizetype k = set.size() - 1; k >= 1; --k)
                lines.removeAt(set.at(k)); // a key given twice is left once
            if (entry)
                lines[set.first()] = *entry;
            else
                lines.removeAt(set.first());
        } else if (entry) {
            // after the group's last line, not after the blank lines that part it from the next group
            qsizetype at = start + 1;
            for (qsizetype i = end - 1; i > start; --i)
                if (!lines.at(i).trimmed().isEmpty()) {
                    at = i + 1;
                    break;
                }
            lines.insert(at, *entry);
        }
    }
    QString out = lines.join(u'\n');
    if (!out.isEmpty())
        out += u'\n';
    return out;
}

std::optional<DefaultsChanged> registerDefaults(const DefaultsPlaces &places, const QString &desktopId,
                                                const QStringList &types, QString *error)
{
    bool ok = true;
    QList<Replaced> record = loadRecord(places, &ok);
    if (!ok) {
        if (error)
            *error = places.record + QStringLiteral(": written by a newer HX-Erabu");
        return std::nullopt;
    }
    const QList<Replaced> before = record;
    Edits edits(error);
    DefaultsChanged changed;
    for (const QString &mime : types) {
        const auto file = countingList(places, mime, edits);
        if (!file)
            return std::nullopt;
        const QString *text = edits.text(*file);
        if (!text)
            return std::nullopt;
        const auto current = defaultValue(*text, mime);
        if (current && firstId(*current) == desktopId)
            continue;
        // the first value replaced is the one to put back, however often it registers (Arke folder_handler.rs:129-140)
        const bool known = std::any_of(record.cbegin(), record.cend(),
                                       [&](const Replaced &r) { return r.file == *file && r.mime == mime; });
        if (!known)
            record.append({*file, mime, current});
        if (!edits.set(*file, mime, oursFirst(current, desktopId)))
            return std::nullopt;
    }
    // the record first: a list written without it could not be put back
    if ((record != before || !defaultsRecorded(places)) && !saveRecord(places, record, error))
        return std::nullopt;
    const auto written = edits.write();
    if (!written)
        return std::nullopt;
    changed.files = *written;
    return changed;
}

std::optional<DefaultsChanged> unregisterDefaults(const DefaultsPlaces &places, const QString &desktopId, QString *error)
{
    if (!QFileInfo::exists(places.record))
        return DefaultsChanged{};
    bool ok = true;
    const QList<Replaced> record = loadRecord(places, &ok);
    if (!ok) {
        if (error)
            *error = places.record + QStringLiteral(": written by a newer HX-Erabu");
        return std::nullopt;
    }
    Edits edits(error);
    DefaultsChanged changed;
    for (const Replaced &r : record) {
        const QString *text = edits.text(r.file);
        if (!text)
            return std::nullopt;
        const auto current = defaultValue(*text, r.mime);
        if (current && firstId(*current) == desktopId) {
            if (!edits.set(r.file, r.mime, r.previous))
                return std::nullopt;
        } else {
            ++changed.leftAlone;
        }
    }
    const auto written = edits.write();
    if (!written)
        return std::nullopt;
    changed.files = *written;
    QFile::remove(places.record);
    return changed;
}

bool defaultsRecorded(const DefaultsPlaces &places)
{
    return QFileInfo::exists(places.record);
}

} // namespace erabu::integration
