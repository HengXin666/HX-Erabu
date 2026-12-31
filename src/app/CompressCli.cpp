// hx-erabu compress <file...> -o <archive> [--format zip|7z|tar.zst|tar.gz] [--password-file F|-] [--ask-password]
//                   [--encrypt-names] [--level N] [--overwrite | --skip]
// The format comes from --format, else from the output's suffix (zip when it has none; the suffix is added). The
// password is read from a file, stdin (-) or the terminal, never from argv (ps shows argv to every user). Progress
// goes to stderr on a terminal; the archive's final path to stdout (it differs from -o when a file of that name
// existed: "name (2).zip"). Ctrl-C cancels and leaves nothing. Exit code: the archive Status (0 ok, 1 usage,
// 7 unsupported, 9 no space, 11 cancelled, 12 io ...).
#include "CompressCli.h"

#include "ArchiveWriter.h"

#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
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

std::optional<QString> readHidden(const QString &prompt)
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
    return s;
}

QString human(qint64 b)
{
    const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = double(std::max<qint64>(0, b));
    int u = 0;
    while (v >= 1024 && u < 4) {
        v /= 1024;
        ++u;
    }
    return QStringLiteral("%1 %2").arg(v, 0, 'f', u ? 1 : 0).arg(QLatin1String(units[u]));
}

} // namespace

int runCompressCli(const QStringList &args)
{
    QStringList ids;
    for (const WriteFormatInfo &f : writeFormats())
        ids << f.id;
    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("把文件和文件夹压缩成 %1").arg(ids.join(QLatin1String(" / "))));
    p.addHelpOption();
    const QCommandLineOption out({QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("压缩包路径 (没有后缀时按格式补上)"), QStringLiteral("archive"));
    const QCommandLineOption format({QStringLiteral("f"), QStringLiteral("format")}, QStringLiteral("格式: %1 (默认按 -o 的后缀, 否则 zip)").arg(ids.join(QLatin1String(", "))), QStringLiteral("format"));
    const QCommandLineOption passwordFile(QStringLiteral("password-file"), QStringLiteral("从文件第一行读密码 (- 为标准输入); zip 用 AES-256"), QStringLiteral("file"));
    const QCommandLineOption askPassword(QStringLiteral("ask-password"), QStringLiteral("在终端输入密码 (输两次)"));
    const QCommandLineOption encryptNames(QStringLiteral("encrypt-names"), QStringLiteral("7z: 连文件名也加密 (没密码看不到列表)"));
    const QCommandLineOption level(QStringLiteral("level"), QStringLiteral("压缩级别 0 (只存储) .. 9"), QStringLiteral("n"));
    const QCommandLineOption overwrite(QStringLiteral("overwrite"), QStringLiteral("压缩包已存在时覆盖 (默认: 保留两者, 新的叫 \"名字 (2)\")"));
    const QCommandLineOption skip(QStringLiteral("skip"), QStringLiteral("压缩包已存在时什么都不做"));
    p.addOptions({out, format, passwordFile, askPassword, encryptNames, level, overwrite, skip});
    p.addPositionalArgument(QStringLiteral("files"), QStringLiteral("要压缩的文件和文件夹"), QStringLiteral("<文件...>"));
    if (!p.parse(QStringList{QStringLiteral("hx-erabu compress")} + args)) {
        err() << p.errorText() << "\n";
        return 1;
    }
    if (p.isSet(QStringLiteral("help"))) {
        QTextStream(stdout) << p.helpText();
        return 0;
    }
    const QStringList sources = p.positionalArguments();
    if (sources.isEmpty() || !p.isSet(out)) {
        err() << "用法: hx-erabu compress <文件...> -o <包> [--format zip|7z|tar.zst|tar.gz] [--password-file F] [--encrypt-names]\n";
        return 1;
    }
    if (p.isSet(overwrite) && p.isSet(skip)) {
        err() << "--overwrite 和 --skip 只能选一个\n";
        return 1;
    }

    CompressOptions opt;
    opt.sources = sources;
    QString output = p.value(out);
    if (p.isSet(format)) {
        const auto f = writeFormatFromId(p.value(format));
        if (!f) {
            err() << "未知格式: " << p.value(format) << " (可选: " << ids.join(QLatin1String(", ")) << ")\n";
            return 1;
        }
        opt.format = *f;
        if (writeFormatForPath(output) != f)
            output = withSuffix(output, *f);
    } else if (const auto f = writeFormatForPath(output)) {
        opt.format = *f;
    } else {
        opt.format = WriteFormat::Zip;
        output = withSuffix(output, WriteFormat::Zip);
    }
    opt.output = output;
    opt.encryptNames = p.isSet(encryptNames);
    if (p.isSet(level)) {
        bool ok = false;
        opt.level = p.value(level).toInt(&ok);
        if (!ok || opt.level < 0 || opt.level > 9) {
            err() << "--level 要 0..9\n";
            return 1;
        }
    }
    opt.conflicts = p.isSet(overwrite) ? ConflictPolicy::Overwrite : p.isSet(skip) ? ConflictPolicy::Skip : ConflictPolicy::KeepBoth;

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
        if (line.isEmpty()) {
            err() << "密码文件第一行是空的\n";
            return 1;
        }
        opt.password = line;
    } else if (p.isSet(askPassword)) {
        const auto a = readHidden(QStringLiteral("密码: "));
        const auto b = a ? readHidden(QStringLiteral("再输一次: ")) : std::nullopt;
        if (!a || a->isEmpty() || a != b) {
            err() << (a && b && a != b ? "两次输入的密码不一样\n" : "没有输入密码 (--ask-password 要在终端里用)\n");
            return 1;
        }
        opt.password = *a;
    }

    Control control;
    g_control = &control;
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    const bool tty = isatty(STDERR_FILENO);
    QElapsedTimer t;
    t.start();
    qint64 lastShown = -1000;
    qint64 total = 0;
    const Result r = compress(opt, [&](const Progress &pr) {
        total = pr.totalBytes;
        if (!tty || t.elapsed() - lastShown < 100)
            return;
        lastShown = t.elapsed();
        const int pct = pr.totalBytes > 0 ? int(100 * pr.doneBytes / pr.totalBytes) : 0;
        QString cur = pr.current;
        if (cur.size() > 50)
            cur = QStringLiteral("…") + cur.right(49);
        err() << QStringLiteral("\r\x1b[K[%1%] %2/%3  %4").arg(pct, 3).arg(pr.doneFiles).arg(pr.totalFiles).arg(cur) << Qt::flush;
    }, &control);
    if (tty)
        err() << "\r\x1b[K";
    if (!r.ok()) {
        err() << "失败: " << r.message << "\n";
        return int(r.status);
    }
    if (r.written.isEmpty()) {
        err() << r.message << "\n";
        return 0;
    }
    const QString final = r.written.constFirst();
    err() << QStringLiteral("完成: %1 (%2 → %3, %4 s)").arg(QDir::toNativeSeparators(final), human(total), human(QFileInfo(final).size()))
                 .arg(double(t.elapsed()) / 1000.0, 0, 'f', 1)
          << "\n";
    QTextStream(stdout) << final << "\n";
    return 0;
}

} // namespace erabu
