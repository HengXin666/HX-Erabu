// ArchiveWriter: every format round-trips through ArchiveEngine byte for byte (Chinese and Japanese names, empty
// folders, symlinks, hidden files, a sparse file past 4 GiB), encrypted archives refuse to open without the password,
// the password never reaches 7zz's argv, a cancel leaves nothing behind, and an existing output is kept or replaced
// as asked. 7z needs 7zz (QSKIP without it).
#include "ArchiveWriter.h"
#include "Internal.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QProcess>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <unistd.h>

using namespace erabu::archive;

namespace {

QByteArray randomBytes(qsizetype n, quint32 seed)
{
    QByteArray b(n, Qt::Uninitialized);
    QRandomGenerator g(seed);
    g.fillRange(reinterpret_cast<quint32 *>(b.data()), n / 4);
    return b;
}

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(f.write(data), data.size());
}

// what a tree holds, by relative path: "d" folder, "l:<target>" link, "f:<sha1>" file
QMap<QString, QString> snapshot(const QString &root)
{
    QMap<QString, QString> out;
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        const QString rel = QDir(root).relativeFilePath(p);
        struct stat st {};
        ::lstat(QFile::encodeName(p).constData(), &st);
        if (S_ISLNK(st.st_mode)) {
            char buf[4096];
            const ssize_t n = ::readlink(QFile::encodeName(p).constData(), buf, sizeof buf);
            out.insert(rel, QStringLiteral("l:") + QFile::decodeName(QByteArray(buf, int(n))));
        } else if (S_ISDIR(st.st_mode)) {
            out.insert(rel, QStringLiteral("d"));
        } else {
            QFile f(p);
            f.open(QIODevice::ReadOnly);
            QCryptographicHash h(QCryptographicHash::Sha1);
            h.addData(&f);
            out.insert(rel, QStringLiteral("f:") + QString::fromLatin1(h.result().toHex()));
        }
    }
    return out;
}

Result extractAll(const QString &archive, const QString &dest, const std::optional<QString> &password)
{
    Detection d = detect(archive, DetectDepth::Quick);
    if (!d.isArchive())
        d = detect(archive, DetectDepth::Deep);
    ExtractOptions opt;
    opt.destination = dest;
    opt.open.password = password;
    opt.open.sniff = false;
    opt.open.remember = false;
    return extract(d, opt, {});
}

bool has7zz() { return !sevenZipPath().isEmpty(); }

} // namespace

class TestArchiveWrite : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_src;     // the tree every round trip compresses
    QString m_single;  // a loose file given beside it
    QString m_argvLog; // what the 7zz wrapper was started with

    QString path(const QString &rel) const { return m_dir.filePath(rel); }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        // 7zz behind a wrapper that records its argv: the password must never be in it
        // found here, before the engine resolves (and caches) its own choice
        QString real = qEnvironmentVariable("HX_ERABU_7ZZ");
        for (const char *name : {"7zz", "7z"})
            if (real.isEmpty())
                real = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!real.isEmpty()) {
            m_argvLog = path(QStringLiteral("7zz-argv.log"));
            const QString wrapper = path(QStringLiteral("bin/7zz"));
            writeFile(wrapper, QStringLiteral("#!/bin/sh\nprintf '%s\\n' \"$*\" >> '%1'\nexec '%2' \"$@\"\n").arg(m_argvLog, real).toUtf8());
            QFile::setPermissions(wrapper, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            qputenv("HX_ERABU_7ZZ", QFile::encodeName(wrapper));
        }

        m_src = path(QStringLiteral("素材"));
        writeFile(m_src + QStringLiteral("/中文目录/文件.txt"), QStringLiteral("你好, 压缩\n").toUtf8());
        writeFile(m_src + QStringLiteral("/日本語フォルダ/ファイル名・テスト.bin"), randomBytes(300 * 1024, 1));
        writeFile(m_src + QStringLiteral("/한국어/파일.txt"), "korean\n");
        writeFile(m_src + QStringLiteral("/.hidden"), "dot\n");
        writeFile(m_src + QStringLiteral("/text.log"), QByteArray(200 * 1024, 'a'));
        QVERIFY(QDir().mkpath(m_src + QStringLiteral("/空目录")));
        QVERIFY(QDir().mkpath(m_src + QStringLiteral("/nested/empty/deeper")));
        QVERIFY(QFile::link(QStringLiteral("中文目录/文件.txt"), m_src + QStringLiteral("/链接.txt")));
        QVERIFY(QFile::link(QStringLiteral("../日本語フォルダ"), m_src + QStringLiteral("/中文目录/目录链接")));
        m_single = path(QStringLiteral("トップ レベル.bin"));
        writeFile(m_single, randomBytes(64 * 1024, 2));
    }

    void formatTable()
    {
        QCOMPARE(writeFormatForPath(QStringLiteral("/x/a.tar.zst")), WriteFormat::TarZst);
        QCOMPARE(writeFormatForPath(QStringLiteral("a.tgz")), WriteFormat::TarGz);
        QCOMPARE(writeFormatForPath(QStringLiteral("A.7Z")), WriteFormat::SevenZip);
        QCOMPARE(writeFormatForPath(QStringLiteral("a.zip")), WriteFormat::Zip);
        QVERIFY(!writeFormatForPath(QStringLiteral("a.rar")));
        QVERIFY(!writeFormatForPath(QStringLiteral(".zip")));
        QCOMPARE(writeFormatFromId(QStringLiteral("tar.zst")), WriteFormat::TarZst);
        QVERIFY(!writeFormatFromId(QStringLiteral("rar")));
        QCOMPARE(withSuffix(QStringLiteral("相册"), WriteFormat::SevenZip), QStringLiteral("相册.7z"));
        QCOMPARE(withSuffix(QStringLiteral("a.zip"), WriteFormat::Zip), QStringLiteral("a.zip"));
        QCOMPARE(suggestedBaseName({m_src}), QStringLiteral("素材"));
        QCOMPARE(suggestedBaseName({m_single}), QStringLiteral("トップ レベル"));
        QCOMPARE(suggestedBaseName({m_src, m_single}), QFileInfo(m_dir.path()).fileName());
        writeFile(path(QStringLiteral("free/a.tar.gz")), "x");
        writeFile(path(QStringLiteral("free/a (2).tar.gz")), "x");
        QCOMPARE(freeName(path(QStringLiteral("free/a.tar.gz"))), path(QStringLiteral("free/a (3).tar.gz")));
        QCOMPARE(freeName(path(QStringLiteral("free/b"))), path(QStringLiteral("free/b (2)")));
    }

    void roundTrip_data()
    {
        QTest::addColumn<WriteFormat>("format");
        QTest::addColumn<QString>("password");
        QTest::addColumn<bool>("encryptNames");
        QTest::newRow("zip") << WriteFormat::Zip << QString() << false;
        QTest::newRow("zip-aes256") << WriteFormat::Zip << QStringLiteral("密码 p@ss") << false;
        QTest::newRow("7z") << WriteFormat::SevenZip << QString() << false;
        QTest::newRow("7z-password") << WriteFormat::SevenZip << QStringLiteral("パスワード") << false;
        QTest::newRow("7z-encrypted-names") << WriteFormat::SevenZip << QStringLiteral("s3cret-名") << true;
        QTest::newRow("tar.zst") << WriteFormat::TarZst << QString() << false;
        QTest::newRow("tar.gz") << WriteFormat::TarGz << QString() << false;
    }

    void roundTrip()
    {
        QFETCH(WriteFormat, format);
        QFETCH(QString, password);
        QFETCH(bool, encryptNames);
        if ((format == WriteFormat::SevenZip || !password.isEmpty()) && !has7zz())
            QSKIP("no 7zz (7z is written by it; the engine reads AES zip through it)");
        const QString tag = QString::fromLatin1(QTest::currentDataTag());
        CompressOptions opt;
        opt.sources = {m_src, m_single};
        opt.output = path(QStringLiteral("out/") + withSuffix(QStringLiteral("包-") + tag, format));
        opt.format = format;
        if (!password.isEmpty())
            opt.password = password;
        opt.encryptNames = encryptNames;
        Progress last;
        const Result r = compress(opt, [&](const Progress &p) { last = p; });
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(r.written, QStringList{opt.output});
        QVERIFY(QFileInfo(opt.output).isFile());
        QCOMPARE(last.totalBytes, last.doneBytes);
        QVERIFY(last.totalBytes > 500 * 1024);
        QVERIFY(QDir(path(QStringLiteral("out"))).entryList(QStringList{QStringLiteral(".hx-erabu-part-*")}, QDir::AllEntries | QDir::Hidden).isEmpty());

        const QString dest = path(QStringLiteral("back/") + tag);
        const Result x = extractAll(opt.output, dest, password.isEmpty() ? std::nullopt : std::optional<QString>(password));
        QVERIFY2(x.ok(), qPrintable(x.message));
        auto want = snapshot(m_src);
        if (format == WriteFormat::SevenZip && !password.isEmpty()) {
            // the engine extracts an encrypted 7z with 7zz, which refuses every link target with ".." in it (even one
            // that stays inside). The link is in the archive all the same: its data is the target
            const QString dirLink = QStringLiteral("素材/中文目录/目录链接");
            QCOMPARE(x.skippedUnsafe, QStringList{dirLink});
            const Detection d = detect(opt.output);
            OpenOptions open;
            open.sniff = false;
            open.password = password;
            QList<Entry> entries;
            QVERIFY(list(d, open, [&](const QList<Entry> &b) { entries += b; return true; }).ok());
            const auto link = std::find_if(entries.begin(), entries.end(), [&](const Entry &e) { return e.path == dirLink; });
            QVERIFY(link != entries.end());
            QVERIFY(link->isSymlink);
            auto dev = openEntry(d, link->index, open);
            QVERIFY(dev);
            const QByteArray target = dev->readAll();
            QCOMPARE(QString::fromUtf8(target), QStringLiteral("../日本語フォルダ"));
            want.remove(QStringLiteral("中文目录/目录链接"));
        } else {
            QVERIFY2(x.skippedUnsafe.isEmpty(), qPrintable(x.skippedUnsafe.join(QLatin1Char(','))));
        }
        const auto got = snapshot(dest + QStringLiteral("/素材"));
        for (auto it = want.begin(); it != want.end(); ++it)
            QVERIFY2(got.value(it.key()) == it.value(), qPrintable(QStringLiteral("%1: %2 != %3").arg(it.key(), got.value(it.key()), it.value())));
        QCOMPARE(got.size(), want.size());
        QCOMPARE(snapshot(dest).value(QStringLiteral("トップ レベル.bin")), snapshot(m_dir.path()).value(QStringLiteral("トップ レベル.bin")));
    }

    // zip: names carry the UTF-8 flag (bit 11), encrypted entries are WinZip AES-256 (method 99, strength 3)
    void zipHeaders()
    {
        for (const bool encrypted : {false, true}) {
            CompressOptions opt;
            opt.sources = {m_src};
            opt.output = path(QStringLiteral("hdr/%1.zip").arg(encrypted ? QStringLiteral("aes") : QStringLiteral("plain")));
            if (encrypted)
                opt.password = QStringLiteral("pw");
            const Result r = compress(opt, {});
            QVERIFY2(r.ok(), qPrintable(r.message));
            const Detection d = detect(opt.output);
            detail::View v(d);
            QVERIFY(v.open());
            const auto dir = detail::readZipDirectory(v);
            QVERIFY(dir);
            int nonAscii = 0, files = 0;
            for (const detail::ZipEntry &e : dir->entries) {
                if (QString::fromUtf8(e.name) != QString::fromLatin1(e.name)) {
                    ++nonAscii;
                    QVERIFY2(e.flags & 0x0800, e.name.constData());
                }
                // libarchive stores a symlink's target unencrypted (like its name); file data is what is locked
                const bool link = e.name.endsWith("链接.txt") || e.name.endsWith("目录链接");
                if (!e.name.endsWith('/') && !link && encrypted) {
                    ++files;
                    QVERIFY2(e.encrypted(), e.name.constData());
                    QCOMPARE(e.method, quint16(99));
                    QCOMPARE(e.aesStrength, 3);
                }
            }
            QVERIFY(nonAscii >= 6);
            QVERIFY(!encrypted || files >= 4);
        }
    }

    // without the password: a zip still lists (names are not encrypted in zip) but nothing comes out; a 7z with
    // encrypted names does not even list; a wrong password is told apart from a missing one
    void encryptedNeedsPassword_data()
    {
        QTest::addColumn<WriteFormat>("format");
        QTest::addColumn<bool>("encryptNames");
        QTest::newRow("zip") << WriteFormat::Zip << false;
        QTest::newRow("7z") << WriteFormat::SevenZip << false;
        QTest::newRow("7z-names") << WriteFormat::SevenZip << true;
    }

    void encryptedNeedsPassword()
    {
        QFETCH(WriteFormat, format);
        QFETCH(bool, encryptNames);
        if (!has7zz())
            QSKIP("no 7zz (the engine reads AES zip and encrypted 7z through it)");
        const QString tag = QString::fromLatin1(QTest::currentDataTag());
        CompressOptions opt;
        opt.sources = {m_src};
        opt.output = path(QStringLiteral("locked/") + withSuffix(tag, format));
        opt.format = format;
        opt.password = QStringLiteral("right-密码");
        opt.encryptNames = encryptNames;
        const Result r = compress(opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));

        const Detection d = detect(opt.output);
        QVERIFY(d.isArchive());
        const auto enc = probeEncryption(d);
        QVERIFY(enc);
        QVERIFY(enc->data || enc->headers);
        QCOMPARE(enc->headers, encryptNames);

        OpenOptions open;
        open.sniff = false;
        open.remember = false;
        int listed = 0;
        const Result l = list(d, open, [&](const QList<Entry> &b) { listed += int(b.size()); return true; });
        if (encryptNames) {
            QCOMPARE(l.status, Status::NeedPassword);
            QCOMPARE(listed, 0);
        } else {
            QVERIFY2(l.ok(), qPrintable(l.message));
            QVERIFY(listed > 5);
        }
        const QString dest = path(QStringLiteral("locked-out/") + tag);
        QCOMPARE(extractAll(opt.output, dest, std::nullopt).status, Status::NeedPassword);
        QCOMPARE(extractAll(opt.output, dest + QStringLiteral("-wrong"), QStringLiteral("wrong")).status, Status::WrongPassword);
        // nothing readable came out of the failed attempts
        for (const QString &tried : {dest, dest + QStringLiteral("-wrong")}) {
            QDirIterator it(tried, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                QVERIFY2(QFileInfo(f).size() == 0, qPrintable(f));
            }
        }
        QVERIFY(extractAll(opt.output, dest + QStringLiteral("-right"), QStringLiteral("right-密码")).ok());
    }

    void passwordNeverInArgv()
    {
        if (m_argvLog.isEmpty())
            QSKIP("no 7zz");
        if (sevenZipPath() != qEnvironmentVariable("HX_ERABU_7ZZ"))
            QSKIP("7zz was resolved before the wrapper was installed");
        QFile log(m_argvLog);
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QString all = QString::fromUtf8(log.readAll());
        QVERIFY2(all.contains(QLatin1String(" a ")) || all.startsWith(QLatin1String("a ")), qPrintable(all.left(400)));
        for (const QString &pw : {QStringLiteral("パスワード"), QStringLiteral("s3cret-名"), QStringLiteral("right-密码"), QStringLiteral("密码 p@ss")})
            QVERIFY2(!all.contains(pw), "a password reached 7zz's argv");
    }

    void refusesWhatTheFormatCannotDo()
    {
        CompressOptions opt;
        opt.sources = {m_single};
        opt.output = path(QStringLiteral("refuse/x.tar.zst"));
        opt.format = WriteFormat::TarZst;
        opt.password = QStringLiteral("pw");
        QCOMPARE(compress(opt, {}).status, Status::Unsupported);
        opt.format = WriteFormat::Zip;
        opt.encryptNames = true;
        QCOMPARE(compress(opt, {}).status, Status::Unsupported);
        opt.format = WriteFormat::SevenZip;
        opt.password.reset();
        QCOMPARE(compress(opt, {}).status, Status::Unsupported);
        opt.encryptNames = false;
        opt.format = WriteFormat::Zip;
        opt.sources = {path(QStringLiteral("does-not-exist"))};
        QCOMPARE(compress(opt, {}).status, Status::IoError);
        QVERIFY(!QFileInfo::exists(opt.output));
        QVERIFY(QDir(path(QStringLiteral("refuse"))).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }

    void conflicts()
    {
        const QString out = path(QStringLiteral("clash/a.tar.gz"));
        writeFile(out, "old");
        CompressOptions opt;
        opt.sources = {m_single};
        opt.output = out;
        opt.format = WriteFormat::TarGz;

        Result r = compress(opt, {}); // KeepBoth by default
        QVERIFY(r.ok());
        QCOMPARE(r.written, QStringList{path(QStringLiteral("clash/a (2).tar.gz"))});
        QCOMPARE(QFileInfo(out).size(), 3);

        opt.conflicts = ConflictPolicy::Skip;
        r = compress(opt, {});
        QVERIFY(r.ok());
        QVERIFY(r.written.isEmpty());
        QVERIFY(!QFileInfo::exists(path(QStringLiteral("clash/a (3).tar.gz"))));

        opt.conflicts = ConflictPolicy::Ask;
        QStringList asked;
        opt.resolve = [&](const Conflict &c) { asked << c.target; return ConflictAnswer::Cancel; };
        QCOMPARE(compress(opt, {}).status, Status::Cancelled);
        QCOMPARE(asked, QStringList{out});
        QCOMPARE(QFileInfo(out).size(), 3);

        opt.resolve = [](const Conflict &) { return ConflictAnswer::Overwrite; };
        r = compress(opt, {});
        QVERIFY(r.ok());
        QCOMPARE(r.written, QStringList{out});
        QVERIFY(QFileInfo(out).size() > 1000);
        QVERIFY(extractAll(out, path(QStringLiteral("clash-out")), std::nullopt).ok());
        QCOMPARE(QStringList(QDir(path(QStringLiteral("clash"))).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)),
                 (QStringList{QStringLiteral("a (2).tar.gz"), QStringLiteral("a.tar.gz")}));
    }

    // a cancel at any point leaves neither the archive nor the hidden staging folder; pause stops the progress
    void cancelAndPause_data()
    {
        QTest::addColumn<WriteFormat>("format");
        QTest::newRow("zip") << WriteFormat::Zip;
        QTest::newRow("7z") << WriteFormat::SevenZip;
    }

    void cancelAndPause()
    {
        QFETCH(WriteFormat, format);
        if (format == WriteFormat::SevenZip && !has7zz())
            QSKIP("no 7zz");
        const QString big = path(QStringLiteral("slow/random.bin"));
        if (!QFileInfo::exists(big))
            writeFile(big, randomBytes(96 * 1024 * 1024, 3));
        const QString outDir = path(QStringLiteral("slow-out/") + QString::fromLatin1(QTest::currentDataTag()));
        CompressOptions opt;
        opt.sources = {big};
        opt.output = outDir + QStringLiteral("/") + withSuffix(QStringLiteral("c"), format);
        opt.format = format;
        opt.level = 9;

        {
            CompressJob job(opt);
            QSignalSpy progress(&job, &CompressJob::progress);
            QSignalSpy finished(&job, &CompressJob::finished);
            job.start();
            QVERIFY(progress.wait(20000) || !finished.isEmpty());
            if (finished.isEmpty()) {
                job.pause();
                QVERIFY(job.isPaused());
                QTest::qWait(400); // a report already in flight lands
                const qsizetype seen = progress.size();
                QTest::qWait(700);
                QCOMPARE(progress.size(), seen);
                job.resume();
                job.cancel();
            }
            QVERIFY(finished.size() == 1 || finished.wait(20000));
            const auto r = finished.constFirst().constFirst().value<Result>();
            QCOMPARE(r.status, Status::Cancelled);
        }
        QVERIFY(!QFileInfo::exists(opt.output));
        const QStringList left = QDir(outDir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        QVERIFY2(left.isEmpty(), qPrintable(left.join(QLatin1Char(','))));

        // and the same job left alone finishes
        opt.level = 1;
        CompressJob job(opt);
        QSignalSpy finished(&job, &CompressJob::finished);
        job.start();
        QVERIFY(finished.wait(120000));
        const auto r = finished.constFirst().constFirst().value<Result>();
        QVERIFY2(r.ok(), qPrintable(r.message));
        QCOMPARE(r.written, QStringList{opt.output});
    }

    // a sparse file past 4 GiB (zip64): read back through the engine's stream and compared with the source
    void largeSparse_data()
    {
        QTest::addColumn<WriteFormat>("format");
        QTest::newRow("zip") << WriteFormat::Zip;
        QTest::newRow("tar.zst") << WriteFormat::TarZst;
    }

    void largeSparse()
    {
        QFETCH(WriteFormat, format);
        if (qEnvironmentVariableIsSet("ERABU_SKIP_LARGE"))
            QSKIP("ERABU_SKIP_LARGE");
        const qint64 size = (qint64(9) << 29) + 12345; // 4.5 GiB and a tail
        const QString big = path(QStringLiteral("large/大文件.img"));
        if (!QFileInfo::exists(big)) {
            QDir().mkpath(path(QStringLiteral("large")));
            QFile f(big);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.resize(size)); // a hole: no disk used
            for (const qint64 at : {qint64(0), (qint64(1) << 32) - 2048, size - 4096}) {
                f.seek(at);
                f.write(randomBytes(4096, quint32(at)));
            }
        }
        QCOMPARE(QFileInfo(big).size(), size);

        CompressOptions opt;
        opt.sources = {big};
        opt.output = path(QStringLiteral("large-out/") + withSuffix(QStringLiteral("big"), format));
        opt.format = format;
        opt.level = 1;
        QElapsedTimer t;
        t.start();
        const Result r = compress(opt, {});
        QVERIFY2(r.ok(), qPrintable(r.message));
        qInfo("%s: %lld bytes -> %lld in %lld ms", QTest::currentDataTag(), size, QFileInfo(opt.output).size(), t.elapsed());
        QVERIFY(QFileInfo(opt.output).size() < 64 * 1024 * 1024);

        const Detection d = detect(opt.output);
        OpenOptions open;
        open.sniff = false;
        QList<Entry> entries;
        QVERIFY(list(d, open, [&](const QList<Entry> &b) { entries += b; return true; }).ok());
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.constFirst().path, QStringLiteral("大文件.img"));
        QCOMPARE(entries.constFirst().size, size);
        Result orr;
        auto dev = openEntry(d, entries.constFirst().index, open, &orr);
        QVERIFY2(dev, qPrintable(orr.message));
        QFile src(big);
        QVERIFY(src.open(QIODevice::ReadOnly));
        QByteArray a(4 << 20, Qt::Uninitialized), b(4 << 20, Qt::Uninitialized);
        qint64 done = 0;
        while (done < size) {
            qint64 got = 0;
            const qint64 want = std::min<qint64>(a.size(), size - done);
            while (got < want) {
                const qint64 n = dev->read(a.data() + got, want - got);
                if (n <= 0 && !dev->waitForReadyRead(5000))
                    break;
                got += std::max<qint64>(0, n);
            }
            QCOMPARE(got, want);
            QCOMPARE(src.read(b.data(), want), want);
            QVERIFY2(memcmp(a.constData(), b.constData(), size_t(want)) == 0, qPrintable(QStringLiteral("differs near %1").arg(done)));
            done += want;
        }
        QCOMPARE(done, size);
        QFile::remove(opt.output);
    }

    // hx-erabu compress (the same code as erabu-compress): exit codes are the Status values
    void commandLine()
    {
        if (!has7zz())
            QSKIP("no 7zz");
        const QString pwFile = path(QStringLiteral("cli/pw.txt"));
        writeFile(pwFile, "命令行密码\n");
        const QString out = path(QStringLiteral("cli/out.7z"));
        QProcess p;
        p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        p.start(QStringLiteral(ERABU_COMPRESS_CLI), {QStringLiteral("compress"), m_src, m_single, QStringLiteral("-o"), out,
                                                    QStringLiteral("--password-file"), pwFile, QStringLiteral("--encrypt-names")});
        QVERIFY(p.waitForFinished(120000));
        QCOMPARE(p.exitCode(), 0);
        QCOMPARE(QString::fromUtf8(p.readAllStandardOutput()).trimmed(), out);
        QCOMPARE(probeEncryption(detect(out))->headers, true);
        const QString dest = path(QStringLiteral("cli/back"));
        QVERIFY(extractAll(out, dest, QStringLiteral("命令行密码")).ok());
        auto want = snapshot(m_src);
        want.remove(QStringLiteral("中文目录/目录链接")); // see roundTrip: 7zz will not write a ".." link
        QCOMPARE(snapshot(dest + QStringLiteral("/素材")), want);

        // the format from --format, the suffix added
        p.start(QStringLiteral(ERABU_COMPRESS_CLI), {QStringLiteral("compress"), m_single, QStringLiteral("-o"),
                                                    path(QStringLiteral("cli/named")), QStringLiteral("--format"), QStringLiteral("tar.zst")});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), 0);
        QVERIFY(QFileInfo::exists(path(QStringLiteral("cli/named.tar.zst"))));
        // a password for tar: Unsupported (7); no output: usage (1)
        p.start(QStringLiteral(ERABU_COMPRESS_CLI), {QStringLiteral("compress"), m_single, QStringLiteral("-o"),
                                                    path(QStringLiteral("cli/x.tar.gz")), QStringLiteral("--password-file"), pwFile});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), int(Status::Unsupported));
        p.start(QStringLiteral(ERABU_COMPRESS_CLI), {QStringLiteral("compress"), m_single});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), 1);
    }
};

QTEST_GUILESS_MAIN(TestArchiveWrite)
#include "tst_archivewrite.moc"
