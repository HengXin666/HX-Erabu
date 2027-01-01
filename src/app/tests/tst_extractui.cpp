// qml/ArchivePrompt.qml on a real ArchiveTasks fed by scripted jobs, wired the way ExtractWindow.qml wires it: a job
// that hits a safety limit (ExtractJob::limitReached) shows the limit card with the engine's reason, 继续解压 /
// 取消解压 answer that job, and the queue moves on to the next question. HxErabu is a stand-in module here (the card
// only reads Vault.enabled from it). ERABU_SHOT_DIR set: the card is saved as extract-limit-{light,dark}.png.
#include "ArchiveTasks.h"

#include <HxUi/HxUi.h>

#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

class FakeTask : public ExtractTask
{
public:
    explicit FakeTask(QList<bool> *l) : limits(l) {}
    void start() override {}
    void pause() override {}
    void resume() override {}
    void cancel() override {}
    void answerPassword(std::optional<QString>) override {}
    void answerConflict(archive::ConflictAnswer) override {}
    void answerLimit(bool goOn) override { limits->append(goOn); }
    QList<bool> *limits;
};

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

} // namespace

class TstExtractUi : public QObject
{
    Q_OBJECT
private slots:
    // qml/components/archive on their own, each loaded alone as the window loads it: the password dialog with Arke's
    // words (archive_password.rs: 输入密码, “name”受密码保护。, 密码不正确，请重试。 after a wrong one, typing clears it),
    // 解压到…, the 解压 button, the zip's columns and the pane's signals
    void archiveComponents()
    {
        QTemporaryDir mods;
        QVERIFY(mods.isValid());
        write(mods.filePath(QStringLiteral("HxErabu/qmldir")),
              "module HxErabu\nsingleton Vault 1.0 Vault.qml\nArchivePrompt 1.0 ArchivePrompt.qml\n");
        write(mods.filePath(QStringLiteral("HxErabu/Vault.qml")),
              "pragma Singleton\nimport QtQml\nQtObject { property bool enabled: true }\n");
        QVERIFY(QFile::copy(QStringLiteral(ERABU_QML_DIR "/ArchivePrompt.qml"), mods.filePath(QStringLiteral("HxErabu/ArchivePrompt.qml"))));

        QList<QList<bool>> limits{{}};
        QList<FakeTask *> jobs;
        ArchiveTasks tasks{[&](const ExtractRequest &) {
            auto j = std::make_unique<FakeTask>(&limits[0]);
            jobs.append(j.get());
            return j;
        }};
        QQmlEngine engine;
        engine.addImportPath(mods.path());
        engine.rootContext()->setContextProperty(QStringLiteral("archiveTasks"), &tasks);
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR "/components/archive")).toString().toUtf8() + R"("
            B.ApplicationWindow {
                id: root
                width: 640; height: 480; visible: true
                color: Theme.background
                ArchiveAskDialog { objectName: "ask"; tasks: archiveTasks }
                ExtractToDialog { objectName: "extractTo"; folder: "/d" }
                ExtractAllButton { objectName: "extractAll" }
                ArchivePane { objectName: "pane" }
                FixedArchiveDrop { objectName: "fixedDrop"; width: 300; height: 200 }
                property ArchiveColumns zipColumns: ArchiveColumns { zip: true }
                property ArchiveColumns plainColumns: ArchiveColumns { zip: false }
            })",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto find = [&](const char *name) { return win->findChild<QObject *>(QLatin1String(name)); };
        QVERIFY(find("extractTo") && find("pane"));
        // the card over an archive that can't be changed (drop_policy.rs DestKind::FixedArchive): Arke's words, hidden
        // until something is dragged over it
        QVERIFY(find("fixedDrop"));
        QCOMPARE(find("fixedDrop")->property("text").toString(), QStringLiteral("无法更改此压缩文件"));
        QVERIFY(!find("fixedDrop")->property("hovering").toBool());
        QVERIFY(!find("extractAll")->property("visible").toBool()); // no archive in this pane
        QCOMPARE(win->property("zipColumns").value<QObject *>()->property("columns").toList().size(), 4);
        QCOMPARE(win->property("plainColumns").value<QObject *>()->property("columns").toList().size(), 2);

        QObject *ask = find("ask");
        QVERIFY(ask);
        tasks.extract(QStringLiteral("/d/42.zip"), QStringLiteral("/d/42"));
        emit jobs[0]->passwordRequested(archive::PasswordPrompt{QStringLiteral("42.zip"), 0, {}, false});
        QTRY_VERIFY(ask->property("opened").toBool());
        QCOMPARE(ask->property("title").toString(), QStringLiteral("输入密码"));
        QTRY_VERIFY(find("passwordIntro"));
        QCOMPARE(find("passwordIntro")->property("text").toString(), QStringLiteral("“42.zip”受密码保护。"));
        QVERIFY(!find("passwordWrong")->property("visible").toBool());
        QCOMPARE(find("unlockButton")->property("text").toString(), QStringLiteral("解压"));
        // a wrong one: said, and typing takes it away
        tasks.answerPassword(QStringLiteral("nope"));
        emit jobs[0]->passwordRequested(archive::PasswordPrompt{QStringLiteral("42.zip"), 1, {}, false});
        QTRY_VERIFY(find("passwordWrong")->property("visible").toBool());
        QCOMPARE(find("passwordWrong")->property("text").toString(), QStringLiteral("密码不正确，请重试。"));
        find("passwordField")->setProperty("text", QStringLiteral("x"));
        QVERIFY(!find("passwordWrong")->property("visible").toBool());
    }

    void limitCard()
    {
        QTemporaryDir mods;
        QVERIFY(mods.isValid());
        write(mods.filePath(QStringLiteral("HxErabu/qmldir")), "module HxErabu\nsingleton Vault 1.0 Vault.qml\n");
        write(mods.filePath(QStringLiteral("HxErabu/Vault.qml")),
              "pragma Singleton\nimport QtQml\nQtObject { property bool enabled: true }\n");

        QList<QList<bool>> limits{{}, {}};
        QList<FakeTask *> jobs;
        ArchiveTasks tasks{[&](const ExtractRequest &) {
            auto j = std::make_unique<FakeTask>(&limits[jobs.size()]);
            jobs.append(j.get());
            return j;
        }};

        QQmlEngine engine;
        engine.addImportPath(mods.path());
        engine.rootContext()->setContextProperty(QStringLiteral("tasks"), &tasks);
        QQmlComponent c(&engine);
        c.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR)).toString().toUtf8() + R"("
            B.ApplicationWindow {
                id: root
                width: 540; height: 360; visible: true
                color: Theme.background
                function setMode(m) { Theme.mode = m }
                ArchivePrompt {
                    objectName: "prompt"
                    x: 16; y: 16; width: root.width - 32
                    prompt: tasks.prompt
                    onPasswordGiven: pw => tasks.answerPassword(pw)
                    onConflictAnswered: (choice, forAll) => tasks.answerConflict(choice, forAll)
                    onLimitAnswered: goOn => tasks.answerLimit(goOn)
                }
            })",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto find = [&](const char *name) { return win->findChild<QQuickItem *>(QLatin1String(name)); };
        QQuickItem *prompt = find("prompt"), *card = find("limitCard"), *why = find("limitWhy"),
                   *goOn = find("limitGoOnButton"), *stop = find("limitStopButton");
        QVERIFY(prompt && card && why && goOn && stop);
        QVERIFY(!prompt->isVisible()); // nothing asked yet

        tasks.extract(QStringLiteral("/d/42.zip"), QStringLiteral("/d/42"));
        tasks.extract(QStringLiteral("/d/big.7z"), QStringLiteral("/d/big"));
        const QString ratio = QStringLiteral("解压后是压缩包的 4136 倍 (上限 2000 倍), 可能是压缩炸弹");
        emit jobs[0]->limitReached(ratio);
        emit jobs[1]->limitReached(QStringLiteral("解压总量超过 64 GiB"));
        QTRY_VERIFY(card->isVisible());
        QVERIFY(prompt->isVisible());
        QVERIFY(!find("passwordCard")->isVisible());
        QVERIFY(!find("conflictCard")->isVisible());
        QCOMPARE(why->property("text").toString(), ratio);

        const auto shoot = [&](const QString &tag) {
            const QString dir = qEnvironmentVariable("ERABU_SHOT_DIR");
            if (dir.isEmpty())
                return;
            QDir().mkpath(dir);
            QVERIFY(QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, tag)));
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(dir + QStringLiteral("/extract-limit-%1.png").arg(tag)));
        };
        shoot(QStringLiteral("light"));
        shoot(QStringLiteral("dark"));

        const auto click = [&](QQuickItem *button) {
            QVERIFY(button->isVisible() && button->isEnabled());
            const QPointF at = button->mapToScene(QPointF(button->width() / 2, button->height() / 2));
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at.toPoint());
        };
        click(goOn); // 继续解压: the first job goes past its limit, the second job's question comes up
        QCOMPARE(limits[0], QList<bool>{true});
        QVERIFY(limits[1].isEmpty());
        QTRY_COMPARE(why->property("text").toString(), QStringLiteral("解压总量超过 64 GiB"));
        QCOMPARE(tasks.prompt().value(QStringLiteral("row")).toInt(), 1);
        click(stop); // 取消解压: that job stops at its limit
        QCOMPARE(limits[1], QList<bool>{false});
        QTRY_VERIFY(!card->isVisible());
        QVERIFY(tasks.prompt().isEmpty());
    }
};

QTEST_MAIN(TstExtractUi)
#include "tst_extractui.moc"
