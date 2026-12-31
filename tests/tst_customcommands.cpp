// The user's commands: shell-like splitting without a shell, {file} {files} {dir} expansion (a standalone {files}
// gives one argument per item), which commands apply to a click, and the JSON file round trip
#include "CustomCommands.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

class TstCustomCommands : public QObject
{
    Q_OBJECT

    static MenuContext click(const QStringList &paths, const QString &mime = QStringLiteral("text/plain"))
    {
        MenuContext c;
        c.folder = QStringLiteral("/home/u/文档");
        for (const QString &p : paths)
            c.items.append({p, mime, false});
        c.target = MenuContext::targetFor(c.items);
        return c;
    }

private slots:
    void split()
    {
        QStringList w;
        QVERIFY(CustomCommands::split(QStringLiteral("sh -c 'echo $1 | wc' _ \"a \\\"b\\\"\" c\\ d"), &w));
        QCOMPARE(w, (QStringList{QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("echo $1 | wc"), QStringLiteral("_"),
                                 QStringLiteral("a \"b\""), QStringLiteral("c d")}));
        QVERIFY(CustomCommands::split(QStringLiteral("x ''"), &w));
        QCOMPARE(w, (QStringList{QStringLiteral("x"), QString()}));
        QVERIFY(!CustomCommands::split(QStringLiteral("x 'open"), &w));
    }

    void expand()
    {
        const MenuContext two = click({QStringLiteral("/home/u/文档/a b.txt"), QStringLiteral("/home/u/文档/{dir}.txt")});
        QCOMPARE(CustomCommands::expand(QStringLiteral("du -sh {files}"), two),
                 (QStringList{QStringLiteral("du"), QStringLiteral("-sh"), QStringLiteral("/home/u/文档/a b.txt"),
                              QStringLiteral("/home/u/文档/{dir}.txt")}));
        QCOMPARE(CustomCommands::expand(QStringLiteral("echo --in={dir} {file}"), two),
                 (QStringList{QStringLiteral("echo"), QStringLiteral("--in=/home/u/文档"), QStringLiteral("/home/u/文档/a b.txt")}));
        // inside a word {files} joins with spaces; a path containing "{dir}" is not expanded again
        QCOMPARE(CustomCommands::expand(QStringLiteral("x \"[{files}]\""), two).at(1),
                 QStringLiteral("[/home/u/文档/a b.txt /home/u/文档/{dir}.txt]"));
        // empty space: {file} and {files} are the folder
        QCOMPARE(CustomCommands::expand(QStringLiteral("code {files}"), click({})),
                 (QStringList{QStringLiteral("code"), QStringLiteral("/home/u/文档")}));
        QString err;
        QVERIFY(CustomCommands::expand(QStringLiteral("x 'y"), two, &err).isEmpty());
        QVERIFY(!err.isEmpty());
    }

    void applicable()
    {
        CustomCommands cc(QString{});
        CustomCommand any{QStringLiteral("all"), QStringLiteral("x {files}")};
        CustomCommand images{QStringLiteral("img"), QStringLiteral("gimp {files}"), kAnyItem, {QStringLiteral("image/*")}};
        CustomCommand empty{QStringLiteral("here"), QStringLiteral("code {dir}"), MenuTargets(MenuTarget::Empty)};
        cc.setCommands({any, images, empty});
        QCOMPARE(cc.applicable(click({QStringLiteral("/a.txt")})), QList<int>{0});
        QCOMPARE(cc.applicable(click({QStringLiteral("/a.png"), QStringLiteral("/b.png")}, QStringLiteral("image/png"))), (QList<int>{0, 1}));
        QCOMPARE(cc.applicable(click({})), QList<int>{2});
    }

    void fileRoundTrip()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("sub/commands.json"));
        CustomCommands cc(file);
        QVERIFY(!cc.load());
        CustomCommand c{QStringLiteral("压缩"), QStringLiteral("7z a {dir}/out.7z {files}"),
                        MenuTargets(MenuTarget::File) | MenuTargets(MenuTarget::Multi), {QStringLiteral("text/*")}, QStringLiteral("package")};
        cc.setCommands({c});
        QVERIFY(cc.save());
        CustomCommands again(file);
        QVERIFY(again.load());
        QCOMPARE(again.commands().size(), 1);
        QVERIFY(again.commands().constFirst() == c);
        // rows without a name or a command are dropped; no targets means any item
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"commands":[{"name":"a","command":"x"},{"name":"","command":"y"},{"name":"b"}]})");
        f.close();
        QVERIFY(again.load());
        QCOMPARE(again.commands().size(), 1);
        QCOMPARE(again.commands().constFirst().targets, kAnyItem);
    }
};

QTEST_GUILESS_MAIN(TstCustomCommands)
#include "tst_customcommands.moc"
