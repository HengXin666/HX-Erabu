// VS Code icon theme lookup: settings.json picks the theme, its extension's JSON maps names to svgs
#include "IconTheme.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

class TstIconTheme : public QObject
{
    Q_OBJECT
private slots:
    void jsonc()
    {
        const QByteArray in = "{ // c\n \"a\": \"x//y\", /* b */ \"b\": [1,2,],\n}";
        const auto doc = QJsonDocument::fromJson(stripJsonc(in));
        QVERIFY(doc.isObject());
        QCOMPARE(doc.object().value(QStringLiteral("a")).toString(), QStringLiteral("x//y"));
        QCOMPARE(doc.object().value(QStringLiteral("b")).toArray().size(), 2);
    }

    void lookup()
    {
        QTemporaryDir d;
        QDir root(d.path());
        root.mkpath(QStringLiteral("cfg/Code/User"));
        root.mkpath(QStringLiteral("ext/old.icons-1.0/dist"));
        root.mkpath(QStringLiteral("ext/team.icons-2.0/dist"));
        auto write = [&](const QString &rel, const QByteArray &body) {
            QFile f(root.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(body);
        };
        write(QStringLiteral("cfg/Code/User/settings.json"), "{\n  // mine\n  \"workbench.iconTheme\": \"my-icons\",\n}");
        write(QStringLiteral("ext/old.icons-1.0/package.json"), R"({"contributes":{"iconThemes":[{"id":"other","path":"./dist/t.json"}]}})");
        write(QStringLiteral("ext/team.icons-2.0/package.json"), R"({"contributes":{"iconThemes":[{"id":"my-icons","path":"./dist/t.json"}]}})");
        write(QStringLiteral("ext/team.icons-2.0/dist/t.json"), R"({
            "iconDefinitions": {"_file": {"iconPath": "../icons/file.svg"}, "_folder": {"iconPath": "../icons/folder.svg"},
              "ts": {"iconPath": "../icons/ts.svg"}, "dts": {"iconPath": "../icons/dts.svg"}, "py": {"iconPath": "../icons/py.svg"},
              "docker": {"iconPath": "../icons/docker.svg"}, "src": {"iconPath": "../icons/src.svg"}},
            "file": "_file", "folder": "_folder",
            "fileExtensions": {"ts": "ts", "d.ts": "dts"},
            "fileNames": {"dockerfile": "docker"},
            "languageIds": {"python": "py"},
            "folderNames": {"src": "src"}})");
        const IconTheme t = IconTheme::fromVsCode({root.filePath(QStringLiteral("cfg/Code/User/settings.json"))},
                                                  {root.filePath(QStringLiteral("ext"))});
        QVERIFY(t.isValid());
        QCOMPARE(t.id(), QStringLiteral("my-icons"));
        const QString icons = root.filePath(QStringLiteral("ext/team.icons-2.0/icons/"));
        QCOMPARE(t.fileIcon(QStringLiteral("a.ts")), icons + QStringLiteral("ts.svg"));
        QCOMPARE(t.fileIcon(QStringLiteral("a.d.ts")), icons + QStringLiteral("dts.svg"));
        QCOMPARE(t.fileIcon(QStringLiteral("Dockerfile")), icons + QStringLiteral("docker.svg"));
        QCOMPARE(t.fileIcon(QStringLiteral("main.py")), icons + QStringLiteral("py.svg"));
        QCOMPARE(t.fileIcon(QStringLiteral("x.unknown")), icons + QStringLiteral("file.svg"));
        QCOMPARE(t.folderIcon(QStringLiteral("SRC")), icons + QStringLiteral("src.svg"));
        QCOMPARE(t.folderIcon(QStringLiteral("other")), icons + QStringLiteral("folder.svg"));
        QVERIFY(!IconTheme::fromVsCode({root.filePath(QStringLiteral("none.json"))}, {}).isValid());
    }
};

QTEST_GUILESS_MAIN(TstIconTheme)
#include "tst_icontheme.moc"
