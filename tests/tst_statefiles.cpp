// The versioned state files (StateFile, "version" 1): views.json, commands.json and the password vault. Each keeps its
// data across an upgrade, a downgrade to a build before the version key and an upgrade again; a file of a newer build
// or a broken one is never written over
#include "CustomCommands.h"
#include "ViewStore.h"
#include "archive/ArchiveEngine.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void write(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(bytes);
}

QJsonObject json(const QString &path)
{
    return QJsonDocument::fromJson(read(path)).object();
}

// what HX-Erabu 0.2 does on save: only the keys it knows, no version
void downgradeRewrite(const QString &path, const QStringList &keys)
{
    const QJsonObject o = json(path);
    QJsonObject old;
    for (const QString &k : keys)
        if (o.contains(k))
            old.insert(k, o.value(k));
    write(path, QJsonDocument(old).toJson(QJsonDocument::Compact));
}

QStringList corruptCopies(const QString &path)
{
    const QFileInfo fi(path);
    QStringList out;
    for (const QString &n : fi.absoluteDir().entryList({fi.fileName() + QStringLiteral(".corrupt-*")}, QDir::Files))
        out.append(fi.absoluteDir().filePath(n));
    return out;
}

// a keyring in memory: counts writes
class MemoryStore final : public archive::SecretStore {
public:
    explicit MemoryStore(QByteArray blob, int *saves) : m_blob(std::move(blob)), m_saves(saves) {}
    std::optional<QByteArray> load() override { return m_blob; }
    bool save(const QByteArray &blob) override
    {
        ++*m_saves;
        m_blob = blob;
        return true;
    }
    QString name() const override { return QStringLiteral("memory"); }
    QByteArray m_blob;
    int *m_saves;
};

const FolderView kGrid{QStringLiteral("size"), false, QStringLiteral("grid")};

} // namespace

class TstStateFiles : public QObject
{
    Q_OBJECT

private slots:
    void views_legacyFileIsVersion0()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("views.json"));
        const QByteArray legacy = R"({"dirs":{"/a":{"sort":"size","asc":false,"view":"grid","t":3}},"apps":{"firefox":"/a"}})";
        write(file, legacy);
        ViewStore s(file);
        QVERIFY(!s.readOnly());
        QVERIFY(s.folderView(QStringLiteral("/a")) == kGrid);
        QCOMPARE(s.lastFolder(QStringLiteral("firefox")), QStringLiteral("/a"));
        QVERIFY(s.save());
        QCOMPARE(json(file).value(QStringLiteral("version")).toInt(), 1);
        QCOMPARE(read(file + QStringLiteral(".pre-v1")), legacy);
    }

    void views_upgradeDowngradeUpgrade()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("views.json"));
        {
            ViewStore s(file);
            s.setFolderView(QStringLiteral("/a"), kGrid);
            s.setLastFolder(QStringLiteral("firefox"), QStringLiteral("/a"));
            QVERIFY(s.save());
        }
        // a later build of the same schema added a key: it survives this build's save
        QJsonObject o = json(file);
        o.insert(QStringLiteral("pins"), QJsonArray{QStringLiteral("/p")});
        write(file, QJsonDocument(o).toJson());
        {
            ViewStore s(file);
            s.setLastFolder(QStringLiteral("kate"), QStringLiteral("/b"));
            QVERIFY(s.save());
        }
        QCOMPARE(json(file).value(QStringLiteral("pins")).toArray().size(), 1);
        downgradeRewrite(file, {QStringLiteral("dirs"), QStringLiteral("apps")});
        ViewStore s(file);
        QVERIFY(s.folderView(QStringLiteral("/a")) == kGrid);
        QCOMPARE(s.lastFolder(QStringLiteral("firefox")), QStringLiteral("/a"));
        QCOMPARE(s.lastFolder(QStringLiteral("kate")), QStringLiteral("/b"));
        QVERIFY(s.save());
        QCOMPARE(json(file).value(QStringLiteral("version")).toInt(), 1);
    }

    void views_newerNeverWritten()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("views.json"));
        const QByteArray newer = R"({"version":2,"dirs":{"/a":{"sort":"size","asc":false,"view":"grid","t":1}},"apps":{},"x":1})";
        write(file, newer);
        ViewStore s(file);
        QVERIFY(s.readOnly());
        QVERIFY(s.folderView(QStringLiteral("/a")) == kGrid); // still shown
        s.setLastFolder(QStringLiteral("firefox"), QStringLiteral("/b"));
        QVERIFY(!s.save());
        QCOMPARE(read(file), newer);
    }

    // folder_view.rs:322-331: Downloads with nothing remembered opens newest first; a remembered view wins
    void views_downloadsNewestFirst()
    {
        QTemporaryDir d;
        ViewStore s(d.filePath(QStringLiteral("views.json")));
        s.setDownloads(QStringLiteral("/home/u/Downloads"));
        const FolderView dl = s.folderView(QStringLiteral("/home/u/Downloads"));
        QCOMPARE(dl.sort, QStringLiteral("modified"));
        QVERIFY(!dl.ascending);
        QCOMPARE(dl.view, FolderView{}.view);
        QVERIFY(s.folderView(QStringLiteral("/home/u/Music")) == FolderView{});
        s.setFolderView(QStringLiteral("/home/u/Downloads"), kGrid);
        QVERIFY(s.folderView(QStringLiteral("/home/u/Downloads")) == kGrid);
        s.setDownloads(QString());
        QVERIFY(s.folderView(QStringLiteral("/home/u/Other")) == FolderView{});
    }

    void views_corruptMovedAside()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("views.json"));
        write(file, "{\"dirs\": {");
        ViewStore s(file);
        QVERIFY(s.folderView(QStringLiteral("/a")) == FolderView{});
        const QStringList aside = corruptCopies(file);
        QCOMPARE(aside.size(), 1);
        QCOMPARE(read(aside.first()), QByteArray("{\"dirs\": {"));
        s.setFolderView(QStringLiteral("/a"), kGrid);
        QVERIFY(s.save());
        QVERIFY(ViewStore(file).folderView(QStringLiteral("/a")) == kGrid);
        QCOMPARE(read(aside.first()), QByteArray("{\"dirs\": {"));
    }

    void commands_upgradeDowngradeUpgrade()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("commands.json"));
        const QByteArray legacy = R"({"commands":[{"name":"du","command":"du -sh {files}","targets":["file"],"icon":"x"}]})";
        write(file, legacy);
        CustomCommands cc(file);
        QVERIFY(cc.load());
        QCOMPARE(cc.commands().size(), 1);
        QVERIFY(cc.save());
        QCOMPARE(json(file).value(QStringLiteral("version")).toInt(), 1);
        QCOMPARE(read(file + QStringLiteral(".pre-v1")), legacy);

        // keys of a later build, at the top and in a command, survive a load and save
        QJsonObject o = json(file);
        QJsonArray list = o.value(QStringLiteral("commands")).toArray();
        QJsonObject c = list.first().toObject();
        c.insert(QStringLiteral("shortcut"), QStringLiteral("Ctrl+D"));
        list[0] = c;
        o.insert(QStringLiteral("commands"), list);
        o.insert(QStringLiteral("groups"), QJsonArray{QStringLiteral("disk")});
        write(file, QJsonDocument(o).toJson());
        QVERIFY(cc.load());
        QCOMPARE(cc.commands().first().unknown.value(QStringLiteral("shortcut")).toString(), QStringLiteral("Ctrl+D"));
        QVERIFY(cc.save());
        QCOMPARE(json(file).value(QStringLiteral("groups")).toArray().size(), 1);
        QCOMPARE(json(file).value(QStringLiteral("commands")).toArray().first().toObject().value(QStringLiteral("shortcut")).toString(),
                 QStringLiteral("Ctrl+D"));

        downgradeRewrite(file, {QStringLiteral("commands")});
        CustomCommands again(file);
        QVERIFY(again.load());
        QCOMPARE(again.commands().size(), 1);
        QCOMPARE(again.commands().first().command, QStringLiteral("du -sh {files}"));
        QVERIFY(again.save());
        QCOMPARE(json(file).value(QStringLiteral("version")).toInt(), 1);
    }

    void commands_newerAndCorruptNeverWritten()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("commands.json"));
        const QByteArray newer = R"({"version":3,"commands":[{"name":"a","command":"x"}]})";
        write(file, newer);
        CustomCommands cc(file);
        QVERIFY(cc.load());
        QVERIFY(cc.readOnly());
        QCOMPARE(cc.commands().size(), 1);
        cc.setCommands({});
        QVERIFY(!cc.save());
        QCOMPARE(read(file), newer);

        write(file, "not json");
        QVERIFY(!cc.load());
        QVERIFY(cc.commands().isEmpty());
        QCOMPARE(corruptCopies(file).size(), 1);
        QCOMPARE(read(corruptCopies(file).first()), QByteArray("not json"));
    }

    void vault_fileUpgradeDowngradeUpgrade()
    {
        QTemporaryDir d;
        qputenv("XDG_DATA_HOME", QFile::encodeName(d.path()));
        const QString file = d.filePath(QStringLiteral("hx-erabu/password-vault.json"));
        {
            archive::PasswordVault v;
            v.add(QStringLiteral("pw1"), QStringLiteral("site"));
        }
        QCOMPARE(json(file).value(QStringLiteral("version")).toInt(), 1);
        QCOMPARE(QFile::permissions(file) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        // a later build added keys at the top and in a record
        QJsonObject o = json(file);
        QJsonArray recs = o.value(QStringLiteral("records")).toArray();
        QJsonObject r = recs.first().toObject();
        r.insert(QStringLiteral("source"), QStringLiteral("share-site"));
        recs[0] = r;
        o.insert(QStringLiteral("records"), recs);
        o.insert(QStringLiteral("sync"), true);
        write(file, QJsonDocument(o).toJson());
        {
            archive::PasswordVault v;
            QVERIFY(v.readOnlyReason().isEmpty());
            v.add(QStringLiteral("pw2"));
        }
        o = json(file);
        QVERIFY(o.value(QStringLiteral("sync")).toBool());
        QCOMPARE(o.value(QStringLiteral("records")).toArray().first().toObject().value(QStringLiteral("source")).toString(),
                 QStringLiteral("share-site"));
        QCOMPARE(o.value(QStringLiteral("records")).toArray().size(), 2);
        // 0.2 keeps version 1 but drops what it does not know; nothing it knew is lost
        downgradeRewrite(file, {QStringLiteral("version"), QStringLiteral("enabled"), QStringLiteral("records")});
        archive::PasswordVault v;
        QCOMPARE(v.records().size(), 2);
        QCOMPARE(v.records().first().note, QStringLiteral("site"));
        qunsetenv("XDG_DATA_HOME");
    }

    void vault_fileNewerAndCorrupt()
    {
        QTemporaryDir d;
        qputenv("XDG_DATA_HOME", QFile::encodeName(d.path()));
        const QString file = d.filePath(QStringLiteral("hx-erabu/password-vault.json"));
        const QByteArray newer = R"({"version":2,"enabled":true,"records":[{"password":"pw1","successes":3}]})";
        write(file, newer);
        {
            archive::PasswordVault v;
            QCOMPARE(v.readOnlyReason(), QStringLiteral("newer"));
            QCOMPARE(v.records().size(), 1); // still sniffed and listed
            v.add(QStringLiteral("pw2"));
            v.remove(QStringLiteral("pw1"));
            v.setEnabled(false);
            QCOMPARE(v.records().size(), 1);
        }
        QCOMPARE(read(file), newer);

        write(file, "{\"records\": [");
        {
            archive::PasswordVault v;
            QVERIFY(v.readOnlyReason().isEmpty());
            QVERIFY(v.records().isEmpty());
            v.add(QStringLiteral("pw3"));
        }
        QCOMPARE(corruptCopies(file).size(), 1);
        QCOMPARE(read(corruptCopies(file).first()), QByteArray("{\"records\": ["));
        QCOMPARE(json(file).value(QStringLiteral("records")).toArray().size(), 1);
        qunsetenv("XDG_DATA_HOME");
    }

    void vault_keyringNewerAndUnreadableLeftAlone()
    {
        int saves = 0;
        const QByteArray newer = R"({"version":2,"records":[{"password":"pw1"}]})";
        {
            archive::PasswordVault v(std::make_unique<MemoryStore>(newer, &saves));
            QCOMPARE(v.readOnlyReason(), QStringLiteral("newer"));
            QCOMPARE(v.records().size(), 1);
            v.add(QStringLiteral("pw2"));
        }
        QCOMPARE(saves, 0);
        {
            archive::PasswordVault v(std::make_unique<MemoryStore>(QByteArray("\x01garbage"), &saves));
            QCOMPARE(v.readOnlyReason(), QStringLiteral("unreadable"));
            v.add(QStringLiteral("pw2"));
        }
        QCOMPARE(saves, 0);
        {
            archive::PasswordVault v(std::make_unique<MemoryStore>(QByteArray(R"({"version":1,"records":[]})"), &saves));
            v.add(QStringLiteral("pw2"));
        }
        QCOMPARE(saves, 1);
    }
};

QTEST_GUILESS_MAIN(TstStateFiles)
#include "tst_statefiles.moc"
