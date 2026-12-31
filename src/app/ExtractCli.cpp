// hx-erabu extract <archive> [-o DIR] [--password P | --password-file F] [--encoding E] [--recursive] ...
// Any file, whatever its extension: detect() finds the archive (renamed, appended to a video/image, Apate, inside a
// container box). Encrypted: the password vault is sniffed first, then (on a terminal) it asks. Progress goes to
// stderr; the exit code is the archive Status (0 ok, 1 usage, 2 not an archive, 3 missing volumes, 4 need password,
// 5 wrong password, 6 corrupt, 7 unsupported, 8 unsafe, 9 no space, 10 limit, 11 cancelled, 12 io).
#include "ExtractCli.h"

#include "ArchiveEngine.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>

#include <csignal>
#include <cstdio>
#include <termios.h>
#include <unistd.h>

namespace erabu {

using namespace archive;

namespace {

Control *g_control = nullptr;

void onSignal(int)
{
    if (g_control)
        g_control->cancel();
}

QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

std::optional<QString> readPasswordFromTty(const QString &prompt)
{
    if (!isatty(STDIN_FILENO))
        return std::nullopt;
    err() << prompt << Qt::flush;
    termios old{};
    tcgetattr(STDIN_FILENO, &old);
    termios quiet = old;
    quiet.c_lflag &= ~tcflag_t(ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &quiet);
    char buf[1024];
    const bool ok = std::fgets(buf, sizeof buf, stdin) != nullptr;
    tcsetattr(STDIN_FILENO, TCSANOW, &old);
    err() << "\n" << Qt::flush;
    if (!ok)
        return std::nullopt;
    QString s = QString::fromUtf8(buf);
    while (s.endsWith(QLatin1Char('\n')) || s.endsWith(QLatin1Char('\r')))
        s.chop(1);
    if (s.isEmpty())
        return std::nullopt;
    return s;
}

QByteArray encodingArg(const QString &v)
{
    const QString s = v.toLower().remove(QLatin1Char('-')).remove(QLatin1Char('_'));
    if (s.isEmpty() || s == QLatin1String("auto"))
        return {};
    if (s == QLatin1String("utf8"))
        return encodings::Utf8;
    if (s == QLatin1String("cp932") || s == QLatin1String("sjis") || s == QLatin1String("shiftjis") || s == QLatin1String("ja"))
        return encodings::ShiftJis;
    if (s == QLatin1String("gbk") || s == QLatin1String("gb18030") || s == QLatin1String("gb2312") || s == QLatin1String("zh"))
        return encodings::Gbk;
    if (s == QLatin1String("big5") || s == QLatin1String("tw"))
        return encodings::Big5;
    return "?";
}

QString human(qint64 b)
{
    if (b < 0)
        return QStringLiteral("?");
    const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = double(b);
    int u = 0;
    while (v >= 1024 && u < 4) {
        v /= 1024;
        ++u;
    }
    return QStringLiteral("%1 %2").arg(v, 0, 'f', u ? 1 : 0).arg(QLatin1String(units[u]));
}

QString baseName(const Detection &d)
{
    QString n = QFileInfo(d.volumes.volumes.value(0, d.path)).fileName();
    static const QRegularExpression strip(QStringLiteral("(\\.part\\d+)?(\\.(7z|zip|rar|tar|tgz|gz|xz|bz2|zst|cbz|cbr|iso|\\d{3}|mp4|mkv|jpg|jpeg|png|gif|txt|webm|avi))+$"),
                                          QRegularExpression::CaseInsensitiveOption);
    n.remove(strip);
    return n.isEmpty() ? QStringLiteral("extracted") : n;
}

} // namespace

int runExtractCli(const QStringList &args)
{
    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("解压任意压缩包 (不看扩展名; 加密/分卷/伪装/编码)"));
    p.addHelpOption();
    const QCommandLineOption out({QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("目标目录 (默认: 包旁边, 多个顶层条目时建 <包名>/)"), QStringLiteral("dir"));
    const QCommandLineOption password(QStringLiteral("password"), QStringLiteral("密码 (会出现在 ps 里, 优先用 --password-file)"), QStringLiteral("pw"));
    const QCommandLineOption passwordFile(QStringLiteral("password-file"), QStringLiteral("从文件第一行读密码 (- 为标准输入)"), QStringLiteral("file"));
    const QCommandLineOption encoding(QStringLiteral("encoding"), QStringLiteral("文件名编码: auto, utf8, cp932, gbk, big5"), QStringLiteral("enc"), QStringLiteral("auto"));
    const QCommandLineOption recursive({QStringLiteral("r"), QStringLiteral("recursive")}, QStringLiteral("包里的包一路解到底"));
    const QCommandLineOption overwrite(QStringLiteral("overwrite"), QStringLiteral("同名覆盖 (默认: 保留两者)"));
    const QCommandLineOption skip(QStringLiteral("skip"), QStringLiteral("同名跳过"));
    const QCommandLineOption noSniff(QStringLiteral("no-sniff"), QStringLiteral("不试密码库"));
    const QCommandLineOption noRemember(QStringLiteral("no-remember"), QStringLiteral("成功的密码不记入密码库"));
    const QCommandLineOption listOnly({QStringLiteral("l"), QStringLiteral("list")}, QStringLiteral("只列出内容"));
    const QCommandLineOption detectOnly(QStringLiteral("detect"), QStringLiteral("只报告识别结果"));
    const QCommandLineOption force(QStringLiteral("force"), QStringLiteral("忽略压缩炸弹上限 (解压比例 2000 倍, 总量 64 GiB)"));
    p.addOptions({out, password, passwordFile, encoding, recursive, overwrite, skip, noSniff, noRemember, listOnly, detectOnly, force});
    p.addPositionalArgument(QStringLiteral("archive"), QStringLiteral("压缩包, 任意扩展名 (分卷给任意一卷)"));
    if (!p.parse(QStringList{QStringLiteral("hx-erabu extract")} + args)) {
        err() << p.errorText() << "\n";
        return 1;
    }
    if (p.isSet(QStringLiteral("help"))) {
        QTextStream(stdout) << p.helpText();
        return 0;
    }
    if (p.positionalArguments().size() != 1) {
        err() << "用法: hx-erabu extract <包> [-o 目录] [--password-file F] [--encoding X] [--recursive]\n";
        return 1;
    }
    const QString path = p.positionalArguments().constFirst();
    if (!QFileInfo(path).isFile()) {
        err() << "找不到文件: " << path << "\n";
        return int(Status::IoError);
    }
    const QByteArray enc = encodingArg(p.value(encoding));
    if (enc == "?") {
        err() << "未知编码: " << p.value(encoding) << "\n";
        return 1;
    }

    Control control;
    g_control = &control;
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    Detection d = detect(path, DetectDepth::Quick);
    if (!d.isArchive())
        d = detect(path, DetectDepth::Deep);
    if (!d.isArchive() && !d.volumes.complete()) {
        err() << "缺少分卷: " << d.volumes.missing.join(QLatin1String(", ")) << "\n";
        return int(Status::MissingVolumes);
    }
    if (!d.isArchive()) {
        err() << "不是压缩包 (扫了全文件也没找到): " << path << "\n";
        return int(Status::NotAnArchive);
    }
    err() << d.description;
    if (d.volumes.volumes.size() > 1)
        err() << QStringLiteral(", %1 卷").arg(d.volumes.volumes.size());
    err() << "\n";
    if (!d.volumes.complete()) {
        err() << "缺少分卷: " << d.volumes.missing.join(QLatin1String(", ")) << "\n";
        return int(Status::MissingVolumes);
    }
    if (p.isSet(detectOnly))
        return 0;

    OpenOptions open;
    open.encoding = enc;
    open.sniff = !p.isSet(noSniff);
    open.remember = !p.isSet(noRemember);
    if (p.isSet(password))
        open.password = p.value(password);
    if (p.isSet(passwordFile)) {
        QFile f;
        if (p.value(passwordFile) == QLatin1String("-"))
            (void)f.open(stdin, QIODevice::ReadOnly);
        else
            f.setFileName(p.value(passwordFile)), (void)f.open(QIODevice::ReadOnly);
        if (!f.isOpen()) {
            err() << "读不了密码文件\n";
            return 1;
        }
        QString line = QString::fromUtf8(f.readLine());
        while (line.endsWith(QLatin1Char('\n')) || line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        open.password = line;
    }
    open.askPassword = [](const PasswordPrompt &prompt) -> std::optional<QString> {
        if (prompt.attempt == 0 && !prompt.triedSources.isEmpty())
            err() << "密码库里的密码都不对 (" << prompt.triedSources.join(QLatin1String(", ")) << ")\n";
        else if (prompt.attempt > 0)
            err() << "密码不对\n";
        return readPasswordFromTty(QStringLiteral("%1 的密码: ").arg(prompt.archive));
    };

    // list: for --list, and for the default destination (one top-level entry → next to the archive)
    QSet<QString> roots;
    qint64 total = 0;
    int count = 0;
    QTextStream stdoutStream(stdout);
    const bool listing = p.isSet(listOnly);
    const Result lr = list(d, open, [&](const QList<Entry> &batch) {
        for (const Entry &e : batch) {
            roots.insert(e.path.section(QLatin1Char('/'), 0, 0, QString::SectionSkipEmpty));
            total += std::max<qint64>(0, e.size);
            ++count;
            if (listing)
                stdoutStream << (e.isDir ? QStringLiteral("        -") : QStringLiteral("%1").arg(e.size, 9)) << (e.encrypted ? " * " : "   ") << e.path << "\n";
        }
        return true;
    }, &control);
    stdoutStream.flush();
    if (!lr.ok()) {
        err() << "失败: " << lr.message << "\n";
        return int(lr.status);
    }
    if (!lr.password.isEmpty())
        open.password = lr.password;
    if (listing) {
        err() << QStringLiteral("%1 个条目, %2").arg(count).arg(human(total)) << "\n";
        if (!lr.comment.isEmpty())
            err() << "注释: " << lr.comment << "\n";
        return 0;
    }

    ExtractOptions opt;
    opt.open = open;
    opt.recursive = p.isSet(recursive);
    opt.conflicts = p.isSet(overwrite) ? ConflictPolicy::Overwrite : p.isSet(skip) ? ConflictPolicy::Skip : ConflictPolicy::KeepBoth;
    if (p.isSet(force)) { // the defaults are the safe limits (ratio 2000, 64 GiB in total)
        opt.maxRatio = 0;
        opt.maxTotalBytes = 0;
    }
    const QString dir = QFileInfo(d.path).absolutePath();
    opt.destination = p.isSet(out) ? p.value(out) : roots.size() <= 1 ? dir : dir + QLatin1Char('/') + baseName(d);

    const bool tty = isatty(STDERR_FILENO);
    QElapsedTimer t;
    t.start();
    qint64 lastShown = -1000;
    const Result r = extract(d, opt, [&](const Progress &pr) {
        if (!tty || t.elapsed() - lastShown < 100)
            return;
        lastShown = t.elapsed();
        const int pct = pr.totalBytes > 0 ? int(100 * pr.doneBytes / std::max<qint64>(1, pr.totalBytes)) : 0;
        QString cur = pr.current;
        if (cur.size() > 50)
            cur = QStringLiteral("…") + cur.right(49);
        err() << QStringLiteral("\r\x1b[K[%1%] %2%3  %4").arg(pct, 3).arg(pr.depth ? QStringLiteral("(内层) ") : QString())
                     .arg(pr.totalFiles > 0 ? QStringLiteral("%1/%2").arg(pr.doneFiles).arg(pr.totalFiles) : QString(), cur)
              << Qt::flush;
    }, &control);
    if (tty)
        err() << "\r\x1b[K";
    if (!r.ok()) {
        err() << "失败: " << r.message << "\n";
        return int(r.status);
    }
    if (!r.passwordSource.isEmpty())
        err() << "密码来自: " << r.passwordSource << "\n";
    for (const QString &u : r.skippedUnsafe)
        err() << "已跳过 (会写到目录外): " << u << "\n";
    err() << QStringLiteral("完成: %1 → %2 (%3, %4 s)").arg(QFileInfo(d.path).fileName(), QDir(opt.destination).absolutePath(), human(total))
                 .arg(double(t.elapsed()) / 1000.0, 0, 'f', 1)
          << "\n";
    for (const QString &w : r.written)
        QTextStream(stdout) << w << "\n";
    return 0;
}

} // namespace erabu
