// ArchiveTasks against a scripted engine job: progress, pause/resume/cancel, password and conflict questions,
// passwords the vault did not open, and where "解压到这里" / "解压到 包名/" put things
#include "ArchiveTasks.h"

#include <QDateTime>
#include <QSignalSpy>
#include <QTest>

using namespace erabu;
using archive::ConflictAnswer;
using archive::Status;

namespace {

archive::Conflict conflictAt(const QString &target, const QString &entry)
{
    archive::Conflict c;
    c.target = target;
    c.entryPath = entry;
    return c;
}

struct Calls
{
    int start = 0, pause = 0, resume = 0, cancel = 0;
    QList<std::optional<QString>> passwords;
    QList<ConflictAnswer> conflicts;
    QList<bool> limits;
};

class FakeTask : public ExtractTask
{
public:
    explicit FakeTask(Calls *c) : calls(c) {}
    void start() override { ++calls->start; }
    void pause() override { ++calls->pause; }
    void resume() override { ++calls->resume; }
    void cancel() override { ++calls->cancel; }
    void answerPassword(std::optional<QString> p) override { calls->passwords.append(p); }
    void answerConflict(ConflictAnswer a) override { calls->conflicts.append(a); }
    void answerLimit(bool goOn) override { calls->limits.append(goOn); }
    Calls *calls;
};

struct Rig
{
    QList<FakeTask *> jobs;
    QList<Calls> calls{Calls{}, Calls{}, Calls{}, Calls{}};
    QList<QPair<QString, QString>> started;
    QList<ExtractRequest> requests;
    ArchiveTasks tasks{[this](const ExtractRequest &r) {
                           started.append({r.archive, r.destination});
                           requests.append(r);
                           auto j = std::make_unique<FakeTask>(&calls[jobs.size()]);
                           jobs.append(j.get());
                           return j;
                       }};

    QVariant role(int row, int role) const { return tasks.data(tasks.index(row), role); }
    QString state(int row) const { return role(row, ArchiveTasks::StateRole).toString(); }
};

archive::Result result(Status s, const QString &source = {})
{
    archive::Result r;
    r.status = s;
    r.passwordSource = source;
    return r;
}

archive::Progress progress(qint64 done, qint64 total)
{
    archive::Progress p;
    p.doneBytes = done;
    p.totalBytes = total;
    p.current = QStringLiteral("CG/001.png");
    return p;
}

} // namespace

class TstExtract : public QObject
{
    Q_OBJECT
private slots:
    void folderNames_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("folder");
        QTest::newRow("zip") << "x.zip" << "x";
        QTest::newRow("part1") << "Game.part1.rar" << "Game";
        QTest::newRow("part01") << "Game.part01.RAR" << "Game";
        QTest::newRow("7z.001") << "pic.7z.001" << "pic";
        QTest::newRow("zip.001") << "a b.zip.001" << "a b";
        QTest::newRow("tar.gz") << "src.tar.gz" << "src";
        QTest::newRow("tar.zst") << "src.tar.zst" << "src";
        QTest::newRow("z01") << "big.z01" << "big";
        QTest::newRow("disguised") << "movie.mp4" << "movie";
        QTest::newRow("no extension") << "noext" << "noext.d";
        QTest::newRow("dots kept") << "v1.2.zip" << "v1.2";
        QTest::newRow("only ext") << ".zip" << ".zip.d";
    }
    void folderNames()
    {
        QFETCH(QString, file);
        QFETCH(QString, folder);
        QCOMPARE(archiveFolderName(file), folder);
    }

    void destinations()
    {
        QCOMPARE(extractDestination(QStringLiteral("/d/Game.part1.rar"), ExtractTarget::Here), QStringLiteral("/d"));
        QCOMPARE(extractDestination(QStringLiteral("/d/Game.part1.rar"), ExtractTarget::Subdir), QStringLiteral("/d/Game"));
        Rig rig;
        rig.tasks.extractTo(QStringLiteral("/d/pic.7z.001"), QStringLiteral("subdir"));
        rig.tasks.extractTo(QStringLiteral("/d/pic.7z.001"), QStringLiteral("here"));
        QCOMPARE(rig.started.at(0).second, QStringLiteral("/d/pic"));
        QCOMPARE(rig.started.at(1).second, QStringLiteral("/d"));
    }

    void progressThenDone()
    {
        Rig rig;
        QSignalSpy all(&rig.tasks, &ArchiveTasks::allFinished);
        QCOMPARE(rig.tasks.extract(QStringLiteral("/d/a.7z"), QStringLiteral("/d/a")), 0);
        QCOMPARE(rig.calls[0].start, 1);
        QCOMPARE(rig.state(0), QStringLiteral("running"));
        QCOMPARE(rig.role(0, ArchiveTasks::TitleRole).toString(), QStringLiteral("解压 a.7z"));
        QCOMPARE(rig.role(0, ArchiveTasks::ProgressRole).toDouble(), -1.0); // nothing known yet: indeterminate

        emit rig.jobs[0]->progress(progress(25, 100));
        QCOMPARE(rig.role(0, ArchiveTasks::ProgressRole).toDouble(), 0.25);
        QVERIFY(rig.role(0, ArchiveTasks::DetailRole).toString().contains(QStringLiteral("001.png")));
        QCOMPARE(rig.tasks.running(), 1);
        QCOMPARE(rig.tasks.overallProgress(), 0.25);

        archive::Result ok = result(Status::Ok);
        ok.written = {QStringLiteral("/d/a/CG")};
        emit rig.jobs[0]->finished(ok);
        QCOMPARE(rig.state(0), QStringLiteral("done"));
        QCOMPARE(rig.role(0, ArchiveTasks::ProgressRole).toDouble(), 1.0);
        QCOMPARE(rig.tasks.written(0), QStringList{QStringLiteral("/d/a/CG")});
        QCOMPARE(rig.tasks.running(), 0);
        QCOMPARE(all.count(), 1);
    }

    void pauseResumeCancel()
    {
        Rig rig;
        rig.tasks.extract(QStringLiteral("/d/a.zip"), QStringLiteral("/d"));
        rig.tasks.pause(0);
        QCOMPARE(rig.calls[0].pause, 1);
        QCOMPARE(rig.state(0), QStringLiteral("paused"));
        rig.tasks.pause(0); // already paused: nothing more reaches the job
        QCOMPARE(rig.calls[0].pause, 1);
        rig.tasks.resume(0);
        QCOMPARE(rig.calls[0].resume, 1);
        QCOMPARE(rig.state(0), QStringLiteral("running"));

        rig.tasks.cancel(0);
        QCOMPARE(rig.calls[0].cancel, 1);
        QCOMPARE(rig.tasks.rowCount(), 1); // stays until the job confirms
        emit rig.jobs[0]->finished(result(Status::Cancelled));
        QCOMPARE(rig.state(0), QStringLiteral("failed"));
        QCOMPARE(rig.tasks.failed(), 0); // a cancel is not a failure
        rig.tasks.cancel(0); // a finished row is dismissed
        QCOMPARE(rig.tasks.rowCount(), 0);
    }

    void passwordQuestion()
    {
        Rig rig;
        QSignalSpy promptChanged(&rig.tasks, &ArchiveTasks::promptChanged);
        rig.tasks.extract(QStringLiteral("/d/game.7z"), QStringLiteral("/d/game"));
        archive::PasswordPrompt p;
        p.headersEncrypted = true;
        p.triedSources = {QStringLiteral("本包记录"), QStringLiteral("密码库")};
        emit rig.jobs[0]->passwordRequested(p);
        QCOMPARE(promptChanged.count(), 1);
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("kind")).toString(), QStringLiteral("password"));
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("archive")).toString(), QStringLiteral("game.7z"));
        QVERIFY(rig.tasks.prompt().value(QStringLiteral("headersEncrypted")).toBool());
        QCOMPARE(rig.role(0, ArchiveTasks::IconRole).toString(), QStringLiteral("lock"));

        rig.tasks.answerPassword(QStringLiteral("wrong"));
        QVERIFY(rig.tasks.prompt().isEmpty());
        QCOMPARE(rig.calls[0].passwords, (QList<std::optional<QString>>{QStringLiteral("wrong")}));
        p.attempt = 1; // the engine asks again after a wrong one
        emit rig.jobs[0]->passwordRequested(p);
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("attempt")).toInt(), 1);
        rig.tasks.answerPassword(QStringLiteral("hx2026"));
        emit rig.jobs[0]->finished(result(Status::Ok, QStringLiteral("用户输入")));
        QCOMPARE(rig.state(0), QStringLiteral("done"));
        QVERIFY(!rig.role(0, ArchiveTasks::DetailRole).toString().contains(QStringLiteral("记住的密码")));

        // sniffed silently: nobody was asked, the detail says how it opened
        rig.tasks.extract(QStringLiteral("/d/b.7z"), QStringLiteral("/d/b"));
        emit rig.jobs[1]->finished(result(Status::Ok, QStringLiteral("同目录")));
        QVERIFY(rig.role(1, ArchiveTasks::DetailRole).toString().contains(QStringLiteral("已用记住的密码解锁 (同目录)")));

        rig.tasks.extract(QStringLiteral("/d/c.7z"), QStringLiteral("/d/c"));
        emit rig.jobs[2]->passwordRequested(p);
        rig.tasks.answerPassword(QStringLiteral("nope"));
        emit rig.jobs[2]->finished(result(Status::WrongPassword));
        QCOMPARE(rig.state(2), QStringLiteral("failed"));
        QCOMPARE(rig.role(2, ArchiveTasks::DetailRole).toString(), QStringLiteral("密码不对"));
    }

    void giveUpAnswersNothing()
    {
        Rig rig;
        rig.tasks.extract(QStringLiteral("/d/a.rar"), QStringLiteral("/d"));
        emit rig.jobs[0]->passwordRequested({});
        rig.tasks.answerPassword(QString());
        QCOMPARE(rig.calls[0].passwords, (QList<std::optional<QString>>{std::nullopt}));
        emit rig.jobs[0]->finished(result(Status::NeedPassword));
        QCOMPARE(rig.tasks.failed(), 1);
    }

    void conflictChoices()
    {
        Rig rig;
        rig.tasks.extract(QStringLiteral("/d/a.zip"), QStringLiteral("/d"));
        emit rig.jobs[0]->conflict(conflictAt(QStringLiteral("/d/readme.txt"), QStringLiteral("readme.txt")));
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("kind")).toString(), QStringLiteral("conflict"));
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("name")).toString(), QStringLiteral("readme.txt"));
        rig.tasks.answerConflict(QStringLiteral("overwrite"), true);
        emit rig.jobs[0]->conflict(conflictAt(QStringLiteral("/d/b.txt"), QStringLiteral("b.txt")));
        rig.tasks.answerConflict(QStringLiteral("skip"), false);
        emit rig.jobs[0]->conflict(conflictAt(QStringLiteral("/d/c.txt"), QStringLiteral("c.txt")));
        rig.tasks.answerConflict(QStringLiteral("keepBoth"), false);
        emit rig.jobs[0]->conflict(conflictAt(QStringLiteral("/d/d.txt"), QStringLiteral("d.txt")));
        rig.tasks.answerConflict(QStringLiteral("cancel"), false);
        QCOMPARE(rig.calls[0].conflicts, (QList<ConflictAnswer>{ConflictAnswer::OverwriteAll, ConflictAnswer::Skip,
                                                                ConflictAnswer::KeepBoth, ConflictAnswer::Cancel}));
        QCOMPARE(rig.state(0), QStringLiteral("running"));
    }

    void conflictShowsBothFilesFromTheEngine()
    {
        // sizes and times come with the engine's Conflict (v5): the target does not exist here, nothing is stat'ed
        Rig rig;
        rig.tasks.extract(QStringLiteral("/nowhere/a.zip"), QStringLiteral("/nowhere"));
        archive::Conflict c = conflictAt(QStringLiteral("/nowhere/cg/01.png"), QStringLiteral("cg/01.png"));
        c.incomingSize = 2048;
        c.incomingModified = QDateTime(QDate(2026, 12, 1), QTime(10, 0));
        c.existingSize = 1024;
        c.existingModified = QDateTime(QDate(2025, 1, 2), QTime(3, 4));
        emit rig.jobs[0]->conflict(c);
        const QVariantMap p = rig.tasks.prompt();
        QCOMPARE(p.value(QStringLiteral("name")).toString(), QStringLiteral("01.png"));
        QCOMPARE(p.value(QStringLiteral("entry")).toString(), QStringLiteral("cg/01.png"));
        QVERIFY(!p.value(QStringLiteral("existingSize")).toString().isEmpty());
        QVERIFY(!p.value(QStringLiteral("incomingSize")).toString().isEmpty());
        QVERIFY(p.value(QStringLiteral("incomingSize")) != p.value(QStringLiteral("existingSize")));
        QVERIFY(!p.value(QStringLiteral("existingModified")).toString().isEmpty());
        QVERIFY(!p.value(QStringLiteral("incomingModified")).toString().isEmpty());

        archive::Conflict dir = conflictAt(QStringLiteral("/nowhere/cg"), QStringLiteral("cg"));
        dir.existingIsDir = dir.incomingIsDir = true;
        rig.tasks.answerConflict(QStringLiteral("skip"), false);
        emit rig.jobs[0]->conflict(dir);
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("existingSize")).toString(), QStringLiteral("文件夹"));
    }

    void questionsQueueAcrossTasks()
    {
        Rig rig;
        rig.tasks.extract(QStringLiteral("/d/a.7z"), QStringLiteral("/d/a"));
        rig.tasks.extract(QStringLiteral("/d/b.zip"), QStringLiteral("/d/b"));
        emit rig.jobs[0]->passwordRequested({});
        emit rig.jobs[1]->conflict(conflictAt(QStringLiteral("/d/b/x"), QStringLiteral("x")));
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("row")).toInt(), 0);
        rig.tasks.answerConflict(QStringLiteral("skip"), false); // not the question on screen: ignored
        QVERIFY(rig.calls[1].conflicts.isEmpty());
        rig.tasks.answerPassword(QStringLiteral("pw"));
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("row")).toInt(), 1);
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("kind")).toString(), QStringLiteral("conflict"));
    }

    void playOnAskingRowBringsItsQuestionForward()
    {
        Rig rig;
        rig.tasks.extract(QStringLiteral("/d/a.7z"), QStringLiteral("/d/a"));
        rig.tasks.extract(QStringLiteral("/d/b.7z"), QStringLiteral("/d/b"));
        emit rig.jobs[0]->passwordRequested({});
        emit rig.jobs[1]->conflict(conflictAt(QStringLiteral("/d/b/x"), QString()));
        // TaskPanel shows an asking row as paused, with ▶: pressing it must do something
        QCOMPARE(rig.state(1), QStringLiteral("paused"));
        QSignalSpy prompt(&rig.tasks, &ArchiveTasks::promptChanged);
        rig.tasks.resume(1);
        QCOMPARE(prompt.count(), 1);
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("row")).toInt(), 1);
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("kind")).toString(), QStringLiteral("conflict"));
        QCOMPARE(rig.calls[1].resume, 0); // the job was never paused
        rig.tasks.answerConflict(QStringLiteral("overwrite"), false);
        QCOMPARE(rig.calls[1].conflicts, QList<ConflictAnswer>{ConflictAnswer::Overwrite});
        QCOMPARE(rig.state(1), QStringLiteral("running"));
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("row")).toInt(), 0); // the other question is still there
        rig.tasks.resume(0); // already in front: nothing changes
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("kind")).toString(), QStringLiteral("password"));
    }

    void someEntriesWithAKnownPassword()
    {
        Rig rig;
        rig.tasks.extract(ExtractRequest{QStringLiteral("/d/a.7z"), QStringLiteral("/d"), {3, 7}, QStringLiteral("pw"), "CP932"});
        QCOMPARE(rig.requests.size(), 1);
        QCOMPARE(rig.requests[0].selection, (QList<int>{3, 7}));
        QCOMPARE(rig.requests[0].password, QStringLiteral("pw"));
        QCOMPARE(rig.requests[0].encoding, QByteArray("CP932"));
        QCOMPARE(rig.role(0, ArchiveTasks::TitleRole).toString(), QStringLiteral("解压 a.7z 中选中的 2 项"));
    }

    void limitQuestion()
    {
        Rig rig;
        rig.tasks.extract(QStringLiteral("/d/42.zip"), QStringLiteral("/d/42"));
        rig.tasks.extract(QStringLiteral("/d/b.7z"), QStringLiteral("/d/b"));
        const QString why = QStringLiteral("解压后是压缩包的 4136 倍 (上限 2000 倍), 可能是压缩炸弹");
        emit rig.jobs[0]->limitReached(why);
        emit rig.jobs[1]->passwordRequested({});
        QCOMPARE(rig.state(0), QStringLiteral("paused")); // asking
        QCOMPARE(rig.role(0, ArchiveTasks::DetailRole).toString(), QStringLiteral("超出安全上限, 等你确认"));
        QVariantMap p = rig.tasks.prompt();
        QCOMPARE(p.value(QStringLiteral("kind")).toString(), QStringLiteral("limit"));
        QCOMPARE(p.value(QStringLiteral("why")).toString(), why);
        QCOMPARE(p.value(QStringLiteral("archive")).toString(), QStringLiteral("42.zip"));
        QCOMPARE(p.value(QStringLiteral("row")).toInt(), 0);
        rig.tasks.answerPassword(QStringLiteral("pw")); // not the question on screen: ignored
        QVERIFY(rig.calls[1].passwords.isEmpty());
        rig.tasks.answerLimit(true);
        QCOMPARE(rig.calls[0].limits, QList<bool>{true});
        QCOMPARE(rig.state(0), QStringLiteral("running"));
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("kind")).toString(), QStringLiteral("password"));
        rig.tasks.answerLimit(false); // the password question is in front now: ignored
        QCOMPARE(rig.calls[0].limits, QList<bool>{true});
        // a second limit (the total size, deeper in a nested archive) asked again; no ends that task
        rig.tasks.answerPassword(QStringLiteral("pw"));
        emit rig.jobs[0]->limitReached(QStringLiteral("解压总量超过 64 GiB"));
        rig.tasks.answerLimit(false);
        QCOMPARE(rig.calls[0].limits, (QList<bool>{true, false}));
        archive::Result stopped = result(Status::LimitExceeded);
        stopped.message = QStringLiteral("解压总量超过 64 GiB");
        emit rig.jobs[0]->finished(stopped);
        QCOMPARE(rig.state(0), QStringLiteral("failed"));
        QCOMPARE(rig.role(0, ArchiveTasks::DetailRole).toString(), QStringLiteral("解压总量超过 64 GiB"));
        QVERIFY(rig.tasks.prompt().isEmpty());
    }

    void cancellingDropsItsQuestion()
    {
        Rig rig;
        rig.tasks.extract(QStringLiteral("/d/a.7z"), QStringLiteral("/d/a"));
        rig.tasks.extract(QStringLiteral("/d/b.7z"), QStringLiteral("/d/b"));
        emit rig.jobs[0]->passwordRequested({});
        emit rig.jobs[1]->passwordRequested({});
        rig.tasks.cancel(0);
        QCOMPARE(rig.calls[0].cancel, 1);
        QCOMPARE(rig.tasks.prompt().value(QStringLiteral("row")).toInt(), 1);
        // a job that ends while asking takes its question with it
        emit rig.jobs[1]->finished(result(Status::Corrupt));
        QVERIFY(rig.tasks.prompt().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstExtract)
#include "tst_extract.moc"
