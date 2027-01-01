// The path bar's logic as Arke has it (docs/arke-parity/pathbar-toolbar.md, section P), with Arke's own cases where it
// has them: core/src/path.rs `breadcrumbs`, explorer/layout.rs `collapse_crumbs` / `fit_crumbs`, platform/src/linux/
// env.rs `variables_and_the_home_folder_expand`, explorer/path_bar.rs `splits_typed_paths`, `prefix_matches_come_first`,
// `hidden_folders_need_a_typed_hidden_prefix`, `the_recent_list_shows_each_place_once_and_at_most_twenty`
#include "PathInput.h"

#include <QTest>

using namespace erabu;

class TstPathInput : public QObject
{
    Q_OBJECT
private slots:
    void breadcrumbsFromTheRoot()
    {
        const QList<Crumb> c = breadcrumbs(QStringLiteral("/home/hx/下载"));
        QCOMPARE(c.size(), 4);
        QCOMPARE(c[0], (Crumb{QStringLiteral("/"), QStringLiteral("/")}));
        QCOMPARE(c[1], (Crumb{QStringLiteral("home"), QStringLiteral("/home")}));
        QCOMPARE(c[3], (Crumb{QStringLiteral("下载"), QStringLiteral("/home/hx/下载")}));
        QCOMPARE(breadcrumbs(QStringLiteral("/")).size(), 1);
        QVERIFY(breadcrumbs(QStringLiteral("recent:///")).isEmpty());
    }

    void levelsFoldFromTheMiddle()
    {
        // everything fits: nothing folds; two levels: the first goes
        QVERIFY(!collapseCrumbs({30, 40, 50}, 200, 20));
        QCOMPARE(collapseCrumbs({100, 100}, 150, 20), std::make_pair(0, 1));
        // the middle one first (rounding towards the root), then alternately towards the root and the current folder
        QCOMPARE(collapseCrumbs({20, 50, 50, 50, 60}, 200, 20), std::make_pair(2, 3));
        QCOMPARE(collapseCrumbs({20, 50, 50, 50, 60}, 160, 20), std::make_pair(1, 3));
        QCOMPARE(collapseCrumbs({20, 50, 50, 50, 60}, 110, 20), std::make_pair(1, 4));
        // not even the root and the current folder fit: the root goes too
        QCOMPARE(collapseCrumbs({20, 50, 50, 50, 60}, 70, 20), std::make_pair(0, 4));
    }

    void theBlankEndGivesWayOnlyForAShortName()
    {
        // the current folder would get less than 100 px: the blank end's spare room counts (layout.rs:487)
        const CrumbFit tight = fitCrumbs({20, 50, 50, 50, 200}, 110, 20, 32);
        QVERIFY(tight.tight);
        const CrumbFit roomy = fitCrumbs({20, 50, 50, 50, 300}, 400, 20, 32);
        QVERIFY(!roomy.tight);
    }

    void variablesAndTheHomeFolderExpand()
    {
        const auto var = [](const QString &name) -> std::optional<QString> {
            if (name == QLatin1String("HOME"))
                return QStringLiteral("/home/me");
            if (name == QLatin1String("XDG_DATA_HOME"))
                return QStringLiteral("/home/me/.local/share");
            return std::nullopt;
        };
        const auto ex = [&](const char *in) { return expandTyped(QString::fromUtf8(in), QStringLiteral("/home/me"), var); };
        QCOMPARE(ex("~"), QStringLiteral("/home/me"));
        QCOMPARE(ex("  ~/Music "), QStringLiteral("/home/me/Music"));
        QCOMPARE(ex("$HOME/a"), QStringLiteral("/home/me/a"));
        QCOMPARE(ex("${XDG_DATA_HOME}/Trash"), QStringLiteral("/home/me/.local/share/Trash"));
        QCOMPARE(ex("$XDG_DATA_HOME.bak"), QStringLiteral("/home/me/.local/share.bak"));
        QCOMPARE(ex("$NOPE/x"), QStringLiteral("$NOPE/x"));
        QCOMPARE(ex("${HOME"), QStringLiteral("${HOME"));
        QCOMPARE(ex("a$"), QStringLiteral("a$"));
        QCOMPARE(ex("~other/x"), QStringLiteral("~other/x"));
        QCOMPARE(ex("/tmp/日本$HOME"), QStringLiteral("/tmp/日本/home/me"));
        QCOMPARE(expandTyped(QStringLiteral("~"), QStringLiteral("/"), var), QStringLiteral("/"));
    }

    void typedPathsResolveAndSplit()
    {
        QCOMPARE(resolveInput(QStringLiteral("/home/hx"), QStringLiteral("Pictures/../下载")), QStringLiteral("/home/hx/下载"));
        QCOMPARE(resolveInput(QStringLiteral("/home/hx"), QStringLiteral("\"/usr/share/\"")), QStringLiteral("/usr/share"));
        QVERIFY(resolveInput(QStringLiteral("/home/hx"), QStringLiteral("  ")).isEmpty());
        QCOMPARE(splitInput(QStringLiteral("/home/hx"), QStringLiteral("/usr/sh")), std::make_pair(QStringLiteral("/usr"), QStringLiteral("sh")));
        QCOMPARE(splitInput(QStringLiteral("/home/hx"), QStringLiteral("/usr/")), std::make_pair(QStringLiteral("/usr"), QString()));
        QCOMPARE(splitInput(QStringLiteral("/home/hx"), QStringLiteral("Pi")), std::make_pair(QStringLiteral("/home/hx"), QStringLiteral("Pi")));
        QCOMPARE(splitInput(QStringLiteral("/home/hx"), QStringLiteral("/")), std::make_pair(QStringLiteral("/"), QString()));
        QVERIFY(!splitInput(QStringLiteral("/home/hx"), QString()));
    }

    void prefixMatchesComeFirst()
    {
        const QList<NamedFolder> names{{QStringLiteral("Documents")}, {QStringLiteral("docker")}, {QStringLiteral("My Docs")},
                                       {QStringLiteral("Downloads")}, {QStringLiteral("doc")}};
        QCOMPARE(matchFolders(names, QStringLiteral("doc")), (QStringList{"Documents", "docker", "My Docs"}));
        QCOMPARE(matchFolders(names, QString()).size(), 5);
        QList<NamedFolder> many;
        for (int i = 0; i < 20; ++i)
            many.append({QStringLiteral("a%1").arg(i)});
        QCOMPARE(matchFolders(many, QStringLiteral("a")).size(), maxSuggestions);
    }

    void hiddenFoldersNeedATypedHiddenPrefix()
    {
        const QList<NamedFolder> names{{QStringLiteral(".config"), true}, {QStringLiteral("config"), false},
                                       {QStringLiteral(".cache"), true}};
        QCOMPARE(matchFolders(names, QStringLiteral("c")), QStringList{"config"});
        QCOMPARE(matchFolders(names, QStringLiteral(".c")), (QStringList{".config", ".cache"}));
        QCOMPARE(matchFolders(names, QString()), QStringList{"config"});
    }

    void theRecentListShowsEachPlaceOnceAndAtMostTwenty()
    {
        QStringList recent{QStringLiteral("/a"), QStringLiteral("/a/"), QStringLiteral("/b")};
        for (int i = 0; i < 30; ++i)
            recent.append(QStringLiteral("/f%1").arg(i));
        const QStringList shown = recentToShow(recent);
        QCOMPARE(shown.size(), recentShown);
        QCOMPARE(shown.mid(0, 2), (QStringList{"/a", "/b"}));
    }

    void aCommandIsNotAPath()
    {
        const auto none = [](const QString &) { return false; };
        QCOMPARE(commandInPathBar(QStringLiteral("konsole"), none), QStringLiteral("konsole"));
        QCOMPARE(commandInPathBar(QStringLiteral("code ."), none), QStringLiteral("code ."));
        QVERIFY(commandInPathBar(QStringLiteral("/usr/bin"), none).isEmpty());
        QVERIFY(commandInPathBar(QStringLiteral("~/a"), none).isEmpty());
        QVERIFY(commandInPathBar(QStringLiteral("./run.sh"), none).isEmpty());
        QCOMPARE(commandInPathBar(QStringLiteral("$HOME"), none), QStringLiteral("$HOME")); // `$` is no path character there
        // a folder here of that name is the folder, not a command
        QVERIFY(commandInPathBar(QStringLiteral("Music"), [](const QString &n) { return n == QLatin1String("Music"); }).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstPathInput)
#include "tst_pathinput.moc"
