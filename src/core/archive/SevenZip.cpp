// 7-Zip (7zz) as a child process: encrypted 7z (header encryption too), RAR4/RAR5, multi-volume sets and whatever
// libarchive refuses. The password goes to 7zz's stdin (its "Enter password" prompt reads it there), never into
// argv (visible in ps) or a log. Output is read line by line so a 100k-entry listing streams.
#include "Internal.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <csignal>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace erabu::archive::detail {

Format formatFromSevenZipType(const QString &t)
{
    const QString s = t.trimmed().toLower();
    if (s == QLatin1String("7z")) return Format::SevenZip;
    if (s == QLatin1String("zip")) return Format::Zip;
    if (s == QLatin1String("rar")) return Format::Rar4;
    if (s == QLatin1String("rar5")) return Format::Rar5;
    if (s == QLatin1String("gzip")) return Format::Gzip;
    if (s == QLatin1String("bzip2")) return Format::Bzip2;
    if (s == QLatin1String("xz")) return Format::Xz;
    if (s == QLatin1String("zstd")) return Format::Zstd;
    if (s == QLatin1String("tar")) return Format::Tar;
    if (s == QLatin1String("iso") || s == QLatin1String("udf")) return Format::Iso;
    if (s == QLatin1String("cab")) return Format::Cab;
    if (s == QLatin1String("arj")) return Format::Arj;
    if (s == QLatin1String("lzh")) return Format::Lzh;
    if (s == QLatin1String("wim")) return Format::Wim;
    if (s == QLatin1String("cpio")) return Format::Cpio;
    if (s == QLatin1String("ar")) return Format::Ar;
    if (s == QLatin1String("xar")) return Format::Xar;
    if (s == QLatin1String("lzma") || s == QLatin1String("lz4")) return Format::Lz4;
    return Format::Unknown;
}

void lowerThreadPriority()
{
    sched_param param{};
    sched_setscheduler(0, SCHED_IDLE, &param); // the calling thread on Linux
    setpriority(PRIO_PROCESS, pid_t(syscall(SYS_gettid)), 19);
}

namespace sz {

QString binary()
{
    static const QString path = [] {
        const QString env = qEnvironmentVariable("HX_ERABU_7ZZ");
        if (!env.isEmpty() && QFileInfo(env).isExecutable())
            return env;
        if (QCoreApplication::instance()) {
            const QString bundled = QCoreApplication::applicationDirPath() + QStringLiteral("/7zz");
            if (QFileInfo(bundled).isExecutable())
                return bundled;
        }
        for (const char *name : {"7zz", "7z"}) {
            const QString p = QStandardPaths::findExecutable(QString::fromLatin1(name));
            if (!p.isEmpty())
                return p;
        }
        return QString();
    }();
    return path;
}

void lowPriority(QProcess &p)
{
    p.setChildProcessModifier([] {
        sched_param param{};
        sched_setscheduler(0, SCHED_IDLE, &param);
        setpriority(PRIO_PROCESS, 0, 19);
    });
}

namespace {

QByteArray codePage(const QByteArray &enc)
{
    if (enc == "CP932") return "932";
    if (enc == "GB18030" || enc == "GBK") return "936";
    if (enc == "BIG5") return "950";
    if (enc == "UTF-8") return "65001";
    return {};
}

// How long 7zz may say nothing before it counts as hung (a KDF or a huge solid block is quiet for seconds, not
// minutes); HX_ERABU_7ZZ_STALL_MS overrides it
int stallMs()
{
    bool ok = false;
    const int env = qEnvironmentVariableIntValue("HX_ERABU_7ZZ_STALL_MS", &ok);
    return ok && env > 0 ? env : 5 * 60 * 1000;
}

struct Run {
    QProcess p;
    QString output; // everything stdout+stderr said (kept short: used for error classification only)
    bool stalled = false;

    bool start(const QStringList &args, const QString &password)
    {
        const QString bin = binary();
        if (bin.isEmpty())
            return false;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
        env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
        p.setProcessEnvironment(env);
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(bin, args);
        if (!p.waitForStarted(10000))
            return false;
        if (!password.isEmpty())
            p.write(password.toUtf8() + '\n');
        p.closeWriteChannel(); // no password: EOF at the prompt, 7zz stops ("Break signaled")
        return true;
    }

    // feeds complete lines; handles pause (SIGSTOP/SIGCONT) and cancel
    bool pump(Control *control, const std::function<bool(const QString &)> &onLine)
    {
        QByteArray pending;
        bool keep = true;
        QElapsedTimer quiet;
        quiet.start();
        const int limit = stallMs();
        while (true) {
            if (control && control->isCancelled()) {
                p.kill();
                p.waitForFinished(5000);
                return false;
            }
            if (control && control->isPaused()) {
                ::kill(pid_t(p.processId()), SIGSTOP);
                const bool go = control->checkpoint();
                ::kill(pid_t(p.processId()), SIGCONT);
                quiet.restart();
                if (!go)
                    continue;
            }
            const bool more = p.waitForReadyRead(200) || p.bytesAvailable() > 0;
            if (more)
                quiet.restart();
            else if (p.state() != QProcess::NotRunning && quiet.elapsed() > limit) {
                stalled = true;
                p.kill();
                p.waitForFinished(5000);
                return false;
            }
            pending += p.readAll();
            qsizetype nl;
            while ((nl = pending.indexOf('\n')) >= 0 || (nl = pending.indexOf('\r')) >= 0) {
                QByteArray line = pending.left(nl);
                pending.remove(0, nl + 1);
                line.replace('\b', "");
                const QString s = QString::fromUtf8(line);
                if (output.size() < 64 * 1024)
                    output += s + QLatin1Char('\n');
                if (keep && onLine && !onLine(s)) {
                    keep = false;
                    p.kill();
                }
            }
            if (!more && p.state() == QProcess::NotRunning)
                break;
        }
        if (!pending.isEmpty()) {
            const QString s = QString::fromUtf8(pending);
            output += s;
            if (keep && onLine)
                onLine(s);
        }
        p.waitForFinished(-1);
        return keep;
    }

    Status status(const QString &password) const
    {
        const QString &o = output;
        if (stalled || p.exitStatus() == QProcess::CrashExit)
            return Status::IoError;
        if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0)
            return Status::Ok;
        if (o.contains(QLatin1String("Wrong password")) || o.contains(QLatin1String("Data Error in encrypted file"))
            || o.contains(QLatin1String("CRC Failed in encrypted file")))
            return password.isEmpty() ? Status::NeedPassword : Status::WrongPassword;
        if (o.contains(QLatin1String("Cannot open encrypted archive")) || o.contains(QLatin1String("Enter password")))
            return password.isEmpty() ? Status::NeedPassword : Status::WrongPassword;
        if (o.contains(QLatin1String("Missing volume")) || o.contains(QLatin1String("Unexpected end of archive")))
            return Status::MissingVolumes;
        if (o.contains(QLatin1String("Unsupported Method")) || o.contains(QLatin1String("Unsupported")))
            return Status::Unsupported;
        if (o.contains(QLatin1String("Cannot open the file as archive")) || o.contains(QLatin1String("Can not open the file as archive")))
            return Status::NotAnArchive;
        if (o.contains(QLatin1String("not enough space"), Qt::CaseInsensitive))
            return Status::NoSpace;
        if (o.contains(QLatin1String("Data Error")) || o.contains(QLatin1String("CRC Failed")) || o.contains(QLatin1String("Headers Error")))
            return Status::Corrupt;
        return p.exitCode() == 255 ? Status::Cancelled : Status::Corrupt;
    }

    QString errorLines() const
    {
        if (stalled)
            return QStringLiteral("7zz %1 秒没有反应, 已终止").arg(stallMs() / 1000);
        if (p.exitStatus() == QProcess::CrashExit)
            return QStringLiteral("7zz 异常退出");
        QStringList out;
        for (const QString &l : output.split(QLatin1Char('\n')))
            if (l.contains(QLatin1String("ERROR")) || l.contains(QLatin1String("Error")))
                out.append(l.trimmed());
        return out.mid(0, 5).join(QLatin1String("; "));
    }
};

} // namespace

ListOutcome list(const QString &file, const QString &password, const QByteArray &encoding, Format format,
                 const std::function<bool(Entry &&)> &onEntry, Control *control)
{
    ListOutcome o;
    Run run;
    QStringList args{QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-sccUTF-8"), QStringLiteral("-scsUTF-8")};
    if (format == Format::Zip && !codePage(encoding).isEmpty())
        args << QStringLiteral("-mcp=") + QString::fromLatin1(codePage(encoding));
    args << QStringLiteral("--") << file;
    if (!run.start(args, password)) {
        o.status = Status::Unsupported;
        o.message = QStringLiteral("没有 7zz");
        return o;
    }
    bool inEntries = false;
    bool inComment = false;
    QStringList comment;
    Entry cur;
    bool have = false;
    int index = 0;
    bool stop = false;
    auto flush = [&] {
        if (!have)
            return;
        cur.index = index++;
        if (!stop && !onEntry(std::move(cur)))
            stop = true;
        cur = Entry();
        have = false;
    };
    run.pump(control, [&](const QString &line) {
        if (!inEntries) {
            if (line == QLatin1String("----------")) {
                inEntries = true;
                return true;
            }
            if (inComment) {
                if (line == QLatin1String("{") && comment.isEmpty())
                    return true;
                if (line == QLatin1String("}"))
                    inComment = false;
                else
                    comment.append(line);
            } else if (line.startsWith(QLatin1String("Comment = "))) {
                const QString c = line.mid(10);
                if (c.isEmpty())
                    inComment = true;
                else
                    comment.append(c);
            } else if (line == QLatin1String("{") && inComment) {
            }
            return true;
        }
        if (line.isEmpty()) {
            flush();
            return !stop;
        }
        const qsizetype eq = line.indexOf(QLatin1String(" = "));
        if (eq < 0)
            return true;
        const QString key = line.left(eq), val = line.mid(eq + 3);
        if (key == QLatin1String("Path")) {
            flush();
            cur.path = val;
            have = true;
        } else if (key == QLatin1String("Folder")) {
            cur.isDir = val == QLatin1String("+");
        } else if (key == QLatin1String("Size")) {
            cur.size = val.isEmpty() ? -1 : val.toLongLong();
        } else if (key == QLatin1String("Packed Size")) {
            cur.packedSize = val.isEmpty() ? -1 : val.toLongLong();
        } else if (key == QLatin1String("Modified")) {
            cur.modified = QDateTime::fromString(val.left(19), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        } else if (key == QLatin1String("Attributes")) {
            if (val.startsWith(QLatin1Char('D')))
                cur.isDir = true;
            if (val.contains(QLatin1String(" l")))
                cur.isSymlink = true;
        } else if (key == QLatin1String("CRC")) {
            cur.crc32 = val.toUInt(nullptr, 16);
        } else if (key == QLatin1String("Encrypted")) {
            cur.encrypted = val == QLatin1String("+");
        } else if (key == QLatin1String("Symbolic Link") && !val.isEmpty()) {
            cur.isSymlink = true;
            cur.linkTarget = val;
        }
        return true;
    });
    flush();
    o.comment = comment.join(QLatin1Char('\n')).trimmed();
    if (control && control->isCancelled()) {
        o.status = Status::Cancelled;
        return o;
    }
    if (stop)
        return o;
    o.status = run.status(password);
    if (o.status == Status::Ok && !inEntries && run.output.contains(QLatin1String("Enter password")))
        o.status = password.isEmpty() ? Status::NeedPassword : Status::WrongPassword;
    if (o.status == Status::Ok && !inEntries) { // 7zz always prints the separator, even for an empty archive
        o.status = Status::Corrupt;
        o.message = QStringLiteral("7zz 没有给出列表");
        return o;
    }
    if (o.status != Status::Ok)
        o.message = run.errorLines();
    return o;
}

ListOutcome extract(const QString &file, const QString &password, const QByteArray &encoding, Format format,
                    const QStringList &include, const QStringList &exclude, const QString &staging,
                    const ProgressSink &progress, Control *control)
{
    ListOutcome o;
    QStringList args{QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-bsp1"), QStringLiteral("-bb0"),
                     QStringLiteral("-sccUTF-8"), QStringLiteral("-scsUTF-8"), QStringLiteral("-spd"),
                     QStringLiteral("-o") + staging};
    if (format == Format::Zip && !codePage(encoding).isEmpty())
        args << QStringLiteral("-mcp=") + QString::fromLatin1(codePage(encoding));
    QTemporaryFile inc, exc;
    auto listFile = [](QTemporaryFile &f, const QStringList &names) {
        if (!f.open())
            return false;
        f.write(names.join(QLatin1Char('\n')).toUtf8() + '\n');
        f.flush();
        return true;
    };
    if (!include.isEmpty() && listFile(inc, include))
        args << QStringLiteral("-i@") + inc.fileName();
    if (!exclude.isEmpty() && listFile(exc, exclude))
        args << QStringLiteral("-x@") + exc.fileName();
    args << QStringLiteral("--") << file;
    Run run;
    if (!run.start(args, password)) {
        o.status = Status::Unsupported;
        o.message = QStringLiteral("没有 7zz");
        return o;
    }
    static const QRegularExpression pct(QStringLiteral("(\\d+)%(?:\\s+(\\d+))?(?:\\s+-\\s+(.*))?"));
    Progress pr;
    pr.totalBytes = 100;
    run.pump(control, [&](const QString &line) {
        const auto m = pct.match(line);
        if (m.hasMatch()) {
            pr.doneBytes = m.captured(1).toInt();
            if (!m.captured(2).isEmpty())
                pr.doneFiles = m.captured(2).toInt();
            if (!m.captured(3).isEmpty())
                pr.current = m.captured(3).trimmed();
            if (progress)
                progress(pr);
        }
        return true;
    });
    if (control && control->isCancelled()) {
        o.status = Status::Cancelled;
        return o;
    }
    o.status = run.status(password);
    if (o.status != Status::Ok) {
        // 7zz refuses links that leave the destination and then cannot write below them: those are skipped
        // entries, not a failed extract, when they are the only errors
        static const QRegularExpression danger(QStringLiteral("Dangerous link path was ignored : (.*?) : "));
        static const QRegularExpression notDir(QStringLiteral("Cannot open output file : errno=20 : Not a directory : (.*)$"));
        bool other = false;
        for (const QString &raw : run.output.split(QLatin1Char('\n'))) {
            const QString line = raw.trimmed();
            if (!line.contains(QLatin1String("ERROR")))
                continue;
            if (auto m = danger.match(line); m.hasMatch())
                o.unsafe.append(m.captured(1));
            else if (auto m2 = notDir.match(line); m2.hasMatch())
                o.unsafe.append(QDir(staging).relativeFilePath(m2.captured(1)));
            else
                other = true;
        }
        if (!other && !o.unsafe.isEmpty())
            o.status = Status::Ok;
        else
            o.message = run.errorLines();
    }
    return o;
}

namespace {

class ProcessDevice : public QIODevice {
public:
    explicit ProcessDevice(std::unique_ptr<Run> run) : run_(std::move(run)) {}
    ~ProcessDevice() override
    {
        if (run_->p.state() != QProcess::NotRunning) {
            run_->p.kill();
            run_->p.waitForFinished(2000);
        }
    }
    bool isSequential() const override { return true; }

protected:
    qint64 readData(char *data, qint64 max) override
    {
        QProcess &p = run_->p;
        if (p.bytesAvailable() == 0) {
            if (p.state() == QProcess::NotRunning)
                return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 ? 0 : -1;
            if (!p.waitForReadyRead(stallMs()) && p.bytesAvailable() == 0) {
                if (p.state() != QProcess::NotRunning && !p.waitForFinished(1000)) {
                    p.kill(); // hung: an error for the reader, not a block forever
                    p.waitForFinished(5000);
                    setErrorString(QStringLiteral("7zz 没有反应, 已终止"));
                    return -1;
                }
                return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 ? 0 : -1;
            }
        }
        return p.read(data, max);
    }
    qint64 writeData(const char *, qint64) override { return -1; }

private:
    std::unique_ptr<Run> run_;
};

} // namespace

std::unique_ptr<QIODevice> open(const QString &file, const QString &entryPath, const QString &password, Result *result)
{
    auto run = std::make_unique<Run>();
    run->p.setProcessChannelMode(QProcess::SeparateChannels);
    const QString bin = binary();
    if (bin.isEmpty()) {
        if (result) {
            result->status = Status::Unsupported;
            result->message = QStringLiteral("没有 7zz");
        }
        return nullptr;
    }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    run->p.setProcessEnvironment(env);
    run->p.setReadChannel(QProcess::StandardOutput);
    run->p.start(bin, {QStringLiteral("e"), QStringLiteral("-so"), QStringLiteral("-sccUTF-8"), QStringLiteral("-scsUTF-8"),
                       QStringLiteral("-spd"), QStringLiteral("--"), file, entryPath});
    if (!run->p.waitForStarted(10000))
        return nullptr;
    if (!password.isEmpty())
        run->p.write(password.toUtf8() + '\n');
    run->p.closeWriteChannel();
    auto dev = std::make_unique<ProcessDevice>(std::move(run));
    dev->open(QIODevice::ReadOnly);
    return dev;
}

int verify(const QString &file, const QString &password, const QString &entryPath, Control *control)
{
    Run run;
    lowPriority(run.p);
    QStringList args;
    if (entryPath.isEmpty())
        args = {QStringLiteral("l"), QStringLiteral("-sccUTF-8"), QStringLiteral("--"), file};
    else if (entryPath == QLatin1String("*"))
        args = {QStringLiteral("t"), QStringLiteral("-sccUTF-8"), QStringLiteral("--"), file};
    else
        args = {QStringLiteral("t"), QStringLiteral("-sccUTF-8"), QStringLiteral("-scsUTF-8"), QStringLiteral("-spd"),
                QStringLiteral("--"), file, entryPath};
    if (!run.start(args, password))
        return 2;
    if (!run.pump(control, {}))
        return 2;
    const Status s = run.status(password);
    if (s == Status::Ok) // a name that matched nothing tests nothing: 7zz still exits 0
        return entryPath.isEmpty() || !run.output.contains(QLatin1String("No files to process")) ? 0 : 2;
    return s == Status::WrongPassword || s == Status::NeedPassword ? 1 : 2;
}

QList<QPair<Format, qint64>> parserScan(const QString &file)
{
    QList<QPair<Format, qint64>> out;
    Run run;
    if (!run.start({QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-t#"), QStringLiteral("--"), file}, QString()))
        return out;
    bool entries = false;
    Format type = Format::Unknown;
    run.pump(nullptr, [&](const QString &line) {
        if (line == QLatin1String("----------"))
            entries = true;
        if (!entries)
            return true;
        if (line.startsWith(QLatin1String("Type = ")))
            type = formatFromSevenZipType(line.mid(7));
        else if (line.startsWith(QLatin1String("Offset = ")) && type != Format::Unknown)
            out.append({type, line.mid(9).toLongLong()});
        return true;
    });
    return out;
}

} // namespace sz
} // namespace erabu::archive::detail
