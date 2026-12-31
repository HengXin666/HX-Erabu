// PasswordVault: the user's own archive passwords and where each one worked; candidate ordering for sniffing;
// password hints from the archive's name, comment and the text files beside it.
// The vault is one JSON object with "version" (kSchema). A vault of a newer HX-Erabu, or a keyring secret that does
// not parse, is read-only: it is never written back. Keys this build does not know (top level and per record) are
// written back as they were, so a downgrade and an upgrade again lose nothing. The file store is a StateFile (a
// broken file is moved to password-vault.json.corrupt-<time>, a newer one is never overwritten).
#include "Internal.h"
#include "update/state_file.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace erabu::archive {

namespace {

constexpr int kSchema = 1;
const QStringList kRootKeys = {QStringLiteral("version"), QStringLiteral("enabled"), QStringLiteral("records")};
const QStringList kRecordKeys = {QStringLiteral("password"), QStringLiteral("note"), QStringLiteral("folders"),
                                 QStringLiteral("archives"), QStringLiteral("names"), QStringLiteral("successes"),
                                 QStringLiteral("lastUsed"), QStringLiteral("added")};

QJsonObject without(QJsonObject o, const QStringList &keys)
{
    for (const QString &k : keys)
        o.remove(k);
    return o;
}

class FileStore final : public SecretStore {
public:
    static QString path()
    {
        return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/hx-erabu/password-vault.json");
    }
    static hxui::update::StateFile file() { return hxui::update::StateFile(path(), kSchema, {}, QStringLiteral("version")); }
    std::optional<QByteArray> load() override
    {
        // a broken file is moved aside by StateFile and the vault starts empty; the version is judged in load()
        const auto loaded = file().load();
        if (loaded.status == hxui::update::StateFile::Status::Missing || loaded.status == hxui::update::StateFile::Status::Corrupt)
            return QByteArray();
        return QJsonDocument(loaded.data).toJson(QJsonDocument::Compact);
    }
    bool save(const QByteArray &blob) override
    {
        // the directory is the user's only, so the file is never readable by others, not even before the chmod
        const QString dir = QFileInfo(path()).path();
        QDir().mkpath(dir);
        QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        auto f = file();
        if (!f.save(QJsonDocument::fromJson(blob).object())) {
            qWarning("hx-erabu: password vault not saved: %s", qPrintable(f.error()));
            return false;
        }
        return QFile::setPermissions(path(), QFile::ReadOwner | QFile::WriteOwner);
    }
    QString name() const override { return QStringLiteral("file"); }
};

QString stem(QString name)
{
    name = name.toLower();
    static const QRegularExpression tail(QStringLiteral("(\\.part\\d+)?(\\.(rar|zip|7z|tar|gz|xz|bz2|zst|\\d{3}|r\\d\\d|z\\d\\d|mp4|mkv|jpg|png))+$"));
    name.remove(tail);
    return name;
}

// tags like [site] 【作者】 (サークル) and words of a name
QStringList tokens(const QString &name)
{
    QStringList out;
    static const QRegularExpression tag(QStringLiteral("[\\[【(（「『]([^\\]】)）」』]{1,40})[\\]】)）」』]"));
    for (auto it = tag.globalMatch(name); it.hasNext();)
        out.append(QStringLiteral("#") + it.next().captured(1).trimmed().toLower());
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}]{2,}"));
    for (auto it = word.globalMatch(stem(name)); it.hasNext();) {
        const QString w = it.next().captured(0);
        if (!w.at(0).isDigit())
            out.append(w);
    }
    return out;
}

bool similarNames(const QString &a, const QString &b)
{
    const QStringList ta = tokens(a), tb = tokens(b);
    if (ta.isEmpty() || tb.isEmpty())
        return false;
    int common = 0;
    for (const QString &t : ta) {
        if (!tb.contains(t))
            continue;
        if (t.startsWith(QLatin1Char('#')))
            return true; // same [site] / 【author】 tag
        ++common;
    }
    return common * 2 >= std::min(ta.size(), tb.size()) && common > 0;
}

} // namespace

struct PasswordVault::Private {
    mutable QMutex mutex;
    std::unique_ptr<SecretStore> store;
    QList<VaultRecord> records;
    bool enabled = true;
    bool loaded = false;
    QString readOnly;                     // why the vault is not written; empty = writable
    QJsonObject carried;                  // top-level keys of a newer build
    QHash<QString, QJsonObject> extras;   // per password: record keys of a newer build

    // the store is read on first use, so a keyring unlock never happens before an archive needs it
    void ensure()
    {
        if (!loaded) {
            loaded = true;
            load();
        }
    }

    void load()
    {
        records.clear();
        enabled = true;
        readOnly.clear();
        carried = {};
        extras.clear();
        std::optional<QByteArray> blob = store->load();
        if (!blob) { // keyring unavailable: the file
            store = std::make_unique<FileStore>();
            blob = store->load();
        } else if (blob->isEmpty() && store->name() != QLatin1String("file")) {
            // first use of the keyring: move a file vault into it and remove the plain file
            FileStore file;
            const QByteArray old = file.load().value_or(QByteArray());
            if (!old.isEmpty() && store->save(old)) {
                blob = old;
                QFile::remove(FileStore::path());
            }
        }
        const QByteArray bytes = blob.value_or(QByteArray());
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
        if (!bytes.trimmed().isEmpty() && (pe.error != QJsonParseError::NoError || !doc.isObject())) {
            // only a keyring secret gets here (a broken file was moved aside): keep it, write nothing over it
            readOnly = QStringLiteral("unreadable");
            qWarning("hx-erabu: the password vault in %s does not parse; it is left as it is", qPrintable(store->name()));
            return;
        }
        const QJsonObject root = doc.object();
        const QJsonValue v = root.value(QStringLiteral("version"));
        const int version = v.isUndefined() ? 0 : v.toInt(-1);
        if (version > kSchema || version < 0) {
            readOnly = QStringLiteral("newer");
            qWarning("hx-erabu: the password vault is from a newer HX-Erabu (version %s); it is not written",
                     qPrintable(v.toVariant().toString()));
        }
        carried = without(root, kRootKeys);
        enabled = root.value(QStringLiteral("enabled")).toBool(true);
        for (const QJsonValue &v : root.value(QStringLiteral("records")).toArray()) {
            const QJsonObject o = v.toObject();
            VaultRecord r;
            r.password = o.value(QStringLiteral("password")).toString();
            if (r.password.isEmpty())
                continue;
            r.note = o.value(QStringLiteral("note")).toString();
            for (const QJsonValue &x : o.value(QStringLiteral("folders")).toArray())
                r.folders.append(x.toString());
            for (const QJsonValue &x : o.value(QStringLiteral("archives")).toArray())
                r.archives.append(QByteArray::fromHex(x.toString().toLatin1()));
            for (const QJsonValue &x : o.value(QStringLiteral("names")).toArray())
                r.names.append(x.toString());
            r.successes = o.value(QStringLiteral("successes")).toInt();
            r.lastUsed = QDateTime::fromString(o.value(QStringLiteral("lastUsed")).toString(), Qt::ISODate);
            r.added = QDateTime::fromString(o.value(QStringLiteral("added")).toString(), Qt::ISODate);
            if (const QJsonObject x = without(o, kRecordKeys); !x.isEmpty())
                extras.insert(r.password, x);
            records.append(r);
        }
    }

    QByteArray serialize() const
    {
        QJsonArray arr;
        for (const VaultRecord &r : records) {
            QJsonObject o = extras.value(r.password);
            o.insert(QStringLiteral("password"), r.password);
            if (!r.note.isEmpty())
                o.insert(QStringLiteral("note"), r.note);
            o.insert(QStringLiteral("folders"), QJsonArray::fromStringList(r.folders));
            QJsonArray keys;
            for (const QByteArray &k : r.archives)
                keys.append(QString::fromLatin1(k.toHex()));
            o.insert(QStringLiteral("archives"), keys);
            o.insert(QStringLiteral("names"), QJsonArray::fromStringList(r.names));
            o.insert(QStringLiteral("successes"), r.successes);
            if (r.lastUsed.isValid())
                o.insert(QStringLiteral("lastUsed"), r.lastUsed.toString(Qt::ISODate));
            if (r.added.isValid())
                o.insert(QStringLiteral("added"), r.added.toString(Qt::ISODate));
            arr.append(o);
        }
        QJsonObject root = carried;
        root.insert(QStringLiteral("version"), kSchema);
        root.insert(QStringLiteral("enabled"), enabled);
        root.insert(QStringLiteral("records"), arr);
        return QJsonDocument(root).toJson(QJsonDocument::Compact);
    }

    // false when the vault is read-only: the caller changes nothing
    bool writable()
    {
        ensure();
        return readOnly.isEmpty();
    }
    void save()
    {
        if (writable())
            store->save(serialize());
    }

    VaultRecord *find(const QString &pw)
    {
        for (VaultRecord &r : records)
            if (r.password == pw)
                return &r;
        return nullptr;
    }
    VaultRecord &ensure(const QString &pw)
    {
        if (VaultRecord *r = find(pw))
            return *r;
        VaultRecord r;
        r.password = pw;
        r.added = QDateTime::currentDateTimeUtc();
        records.append(r);
        return records.last();
    }
};

PasswordVault &PasswordVault::instance()
{
    static PasswordVault vault;
    return vault;
}

PasswordVault::PasswordVault(std::unique_ptr<SecretStore> store) : d(std::make_unique<Private>())
{
    d->store = store ? std::move(store) : std::make_unique<FileStore>();
}

PasswordVault::~PasswordVault() = default;

void PasswordVault::setStore(std::unique_ptr<SecretStore> store)
{
    QMutexLocker lock(&d->mutex);
    d->ensure();
    d->store = store ? std::move(store) : std::make_unique<FileStore>();
    d->loaded = false;
}

bool PasswordVault::enabled() const
{
    QMutexLocker lock(&d->mutex);
    d->ensure();
    return d->enabled;
}

void PasswordVault::setEnabled(bool on)
{
    QMutexLocker lock(&d->mutex);
    if (!d->writable())
        return;
    d->enabled = on;
    d->save();
}

QList<VaultRecord> PasswordVault::records() const
{
    QMutexLocker lock(&d->mutex);
    d->ensure();
    return d->records;
}

void PasswordVault::add(const QString &password, const QString &note)
{
    if (password.isEmpty())
        return;
    QMutexLocker lock(&d->mutex);
    if (!d->writable())
        return;
    VaultRecord &r = d->ensure(password);
    if (!note.isEmpty())
        r.note = note;
    d->save();
}

void PasswordVault::remove(const QString &password)
{
    QMutexLocker lock(&d->mutex);
    if (!d->writable())
        return;
    d->records.erase(std::remove_if(d->records.begin(), d->records.end(), [&](const VaultRecord &r) { return r.password == password; }),
                     d->records.end());
    d->save();
}

void PasswordVault::recordSuccess(const QString &password, const Detection &det)
{
    if (password.isEmpty())
        return;
    const QByteArray key = archiveKey(det);
    QMutexLocker lock(&d->mutex);
    if (!d->writable() || !d->enabled)
        return;
    VaultRecord &r = d->ensure(password);
    if (!key.isEmpty() && !r.archives.contains(key))
        r.archives.append(key);
    const QString folder = QFileInfo(det.path).absolutePath();
    if (!r.folders.contains(folder))
        r.folders.append(folder);
    const QString name = QFileInfo(det.path).fileName();
    if (!r.names.contains(name))
        r.names.append(name);
    // keep the per-record lists bounded
    while (r.archives.size() > 256) r.archives.removeFirst();
    while (r.folders.size() > 64) r.folders.removeFirst();
    while (r.names.size() > 64) r.names.removeFirst();
    ++r.successes;
    r.lastUsed = QDateTime::currentDateTimeUtc();
    d->save();
}

bool PasswordVault::exportTo(const QString &file) const
{
    QByteArray blob;
    {
        QMutexLocker lock(&d->mutex);
    d->ensure();
        if (file.endsWith(QLatin1String(".txt"), Qt::CaseInsensitive)) {
            for (const VaultRecord &r : d->records)
                blob += (r.password + (r.note.isEmpty() ? QString() : QLatin1Char('\t') + r.note)).toUtf8() + '\n';
        } else {
            blob = d->serialize();
        }
    }
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.write(blob);
    return f.commit();
}

int PasswordVault::importFrom(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    const QByteArray blob = f.readAll();
    int added = 0;
    QMutexLocker lock(&d->mutex);
    if (!d->writable())
        return -1;
    const QJsonDocument doc = QJsonDocument::fromJson(blob);
    if (doc.isObject()) {
        for (const QJsonValue &v : doc.object().value(QStringLiteral("records")).toArray()) {
            const QJsonObject o = v.toObject();
            const QString pw = o.value(QStringLiteral("password")).toString();
            if (pw.isEmpty())
                continue;
            if (!d->find(pw))
                ++added;
            VaultRecord &r = d->ensure(pw);
            if (r.note.isEmpty())
                r.note = o.value(QStringLiteral("note")).toString();
            r.successes = std::max(r.successes, o.value(QStringLiteral("successes")).toInt());
            for (const QJsonValue &x : o.value(QStringLiteral("folders")).toArray())
                if (!r.folders.contains(x.toString()))
                    r.folders.append(x.toString());
            for (const QJsonValue &x : o.value(QStringLiteral("archives")).toArray()) {
                const QByteArray k = QByteArray::fromHex(x.toString().toLatin1());
                if (!r.archives.contains(k))
                    r.archives.append(k);
            }
            for (const QJsonValue &x : o.value(QStringLiteral("names")).toArray())
                if (!r.names.contains(x.toString()))
                    r.names.append(x.toString());
        }
    } else {
        for (const QByteArray &raw : blob.split('\n')) {
            QString line = QString::fromUtf8(raw).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                continue;
            const qsizetype tab = line.indexOf(QLatin1Char('\t'));
            const QString pw = tab >= 0 ? line.left(tab) : line;
            if (pw.isEmpty())
                continue;
            if (!d->find(pw))
                ++added;
            VaultRecord &r = d->ensure(pw);
            if (tab >= 0 && r.note.isEmpty())
                r.note = line.mid(tab + 1).trimmed();
        }
    }
    d->save();
    return added;
}

QString PasswordVault::readOnlyReason() const
{
    QMutexLocker lock(&d->mutex);
    d->ensure();
    return d->readOnly;
}

QString PasswordVault::storeName() const
{
    QMutexLocker lock(&d->mutex);
    d->ensure();
    return d->store->name();
}

QByteArray PasswordVault::archiveKey(const Detection &det)
{
    const QString first = det.volumes.volumes.value(0, det.path);
    QFile f(first);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    const qint64 size = f.size();
    h.addData(QByteArray::number(size));
    h.addData(f.read(64 * 1024));
    if (size > 128 * 1024) {
        f.seek(size - 64 * 1024);
        h.addData(f.read(64 * 1024));
    }
    return h.result().left(16);
}

QList<Candidate> PasswordVault::candidates(const Detection &det, const QString &comment, const QStringList &typed) const
{
    QList<Candidate> out;
    QSet<QString> seen;
    auto push = [&](const QString &pw, const QString &why) {
        if (pw.isEmpty() || seen.contains(pw))
            return;
        seen.insert(pw);
        out.append({pw, why});
    };
    for (const QString &t : typed)
        push(t, QStringLiteral("用户输入"));
    QList<VaultRecord> recs;
    {
        QMutexLocker lock(&d->mutex);
    d->ensure();
        if (!d->enabled)
            return out;
        recs = d->records;
    }
    std::stable_sort(recs.begin(), recs.end(), [](const VaultRecord &a, const VaultRecord &b) {
        if (a.successes != b.successes)
            return a.successes > b.successes;
        return a.lastUsed > b.lastUsed;
    });
    const QByteArray key = archiveKey(det);
    for (const VaultRecord &r : recs)
        if (!key.isEmpty() && r.archives.contains(key))
            push(r.password, QStringLiteral("本包记录"));
    const QString folder = QFileInfo(det.path).absolutePath();
    for (const VaultRecord &r : recs)
        if (r.folders.contains(folder))
            push(r.password, QStringLiteral("同目录"));
    const QString name = QFileInfo(det.path).fileName();
    for (const VaultRecord &r : recs)
        if (std::any_of(r.names.cbegin(), r.names.cend(), [&](const QString &n) { return similarNames(n, name); }))
            push(r.password, QStringLiteral("相近文件名"));
    for (const QString &h : hintCandidates(det, comment))
        push(h, QStringLiteral("包内提示"));
    for (const VaultRecord &r : recs)
        push(r.password, QStringLiteral("密码库"));
    return out;
}

QStringList hintCandidates(const Detection &det, const QString &comment)
{
    QStringList out;
    auto add = [&](const QString &s) {
        const QString t = s.trimmed();
        if (!t.isEmpty() && t.size() <= 128 && !out.contains(t))
            out.append(t);
    };
    static const QRegularExpression labelled(
        QStringLiteral("(?:解压密码|解压码|解壓密碼|密码|密碼|提取码|パスワード|password|passwd|pass|pwd|pw)\\s*(?:是|为|為)?\\s*[:：=＝]?\\s*([^\\s\\]\\)】」』>]{1,64})"),
        QRegularExpression::CaseInsensitiveOption);
    auto scanText = [&](const QString &text, bool wholeLines) {
        for (auto it = labelled.globalMatch(text); it.hasNext();)
            add(it.next().captured(1));
        if (wholeLines) {
            int n = 0;
            for (const QString &line : text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts)) {
                const QString t = line.trimmed();
                if (!t.isEmpty() && t.size() <= 40 && !t.contains(QLatin1Char(' ')) && ++n <= 10)
                    add(t);
            }
        }
    };
    scanText(QFileInfo(det.path).fileName(), false);
    if (!comment.isEmpty()) {
        scanText(comment, false);
        const QString c = comment.trimmed();
        if (!c.contains(QLatin1Char('\n')) && c.size() <= 64 && !c.contains(QLatin1Char(' ')))
            add(c);
    }
    const QDir dir = QFileInfo(det.path).dir();
    static const QRegularExpression hintFile(QStringLiteral("(密码|密碼|解压|解壓|password|pass|pwd|パスワード|readme|说明|說明|必读|必讀)"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression pwFile(QStringLiteral("(密码|密碼|password|pass|pwd|パスワード)"), QRegularExpression::CaseInsensitiveOption);
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.txt"), QStringLiteral("*.TXT")}, QDir::Files)) {
        if (!hintFile.match(fi.fileName()).hasMatch() || fi.size() > 64 * 1024)
            continue;
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QByteArray raw = f.readAll();
        const QString text = detail::decode(raw, detail::guessEncoding(raw.split('\n')));
        scanText(text, pwFile.match(fi.fileName()).hasMatch());
    }
    return out;
}

} // namespace erabu::archive
