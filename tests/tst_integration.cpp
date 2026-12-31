// hx-erabu --install-integration: what lands in the user's data home, where Exec points, idempotence, uninstall
#include "Integration.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QStringList mimeTypes(const QString &desktopFile)
{
    for (const QByteArray &line : read(desktopFile).split('\n')) {
        if (line.startsWith("MimeType=")) {
            QStringList out = QString::fromUtf8(line.mid(9)).split(u';', Qt::SkipEmptyParts);
            out.sort();
            return out;
        }
    }
    return {};
}

} // namespace

class TstIntegration : public QObject
{
    Q_OBJECT
private slots:
    void installWritesEveryFileWithExecPointed()
    {
        QTemporaryDir home;
        const QString exec = QStringLiteral("/home/hx/Apps/HX-Erabu.AppImage");
        QString error;
        const QStringList written = integration::install(home.path(), exec, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(written.size(), 5);
        QVERIFY(integration::installed(home.path()));

        const QString menu = home.filePath(QStringLiteral("kio/servicemenus/hx-erabu-extract.desktop"));
        const QByteArray body = read(menu);
        QVERIFY(body.contains("Exec=/home/hx/Apps/HX-Erabu.AppImage extract --gui --to here %F"));
        QVERIFY(body.contains("Exec=/home/hx/Apps/HX-Erabu.AppImage extract --gui --to subdir %F"));
        QVERIFY(body.contains("Exec=/home/hx/Apps/HX-Erabu.AppImage %f"));
        QVERIFY(!body.contains("Exec=hx-erabu"));
        QVERIFY(QFileInfo(menu).permissions() & QFile::ExeOwner);

        const QString app = home.filePath(QStringLiteral("applications/hx-erabu.desktop"));
        const QByteArray entry = read(app);
        QVERIFY(entry.contains("Exec=/home/hx/Apps/HX-Erabu.AppImage %U"));
        QVERIFY(entry.contains("TryExec=/home/hx/Apps/HX-Erabu.AppImage"));
        QVERIFY(!(QFileInfo(app).permissions() & QFile::ExeOwner));

        QVERIFY(read(home.filePath(QStringLiteral("mime/packages/hx-erabu.xml"))).contains("*.001"));
        QVERIFY(read(home.filePath(QStringLiteral("icons/hicolor/scalable/apps/hx-erabu.svg"))).contains("<svg"));
    }

    void menuAndAppEntryOfferTheSameArchives()
    {
        QTemporaryDir home;
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        const QStringList menu = mimeTypes(home.filePath(QStringLiteral("kio/servicemenus/hx-erabu-extract.desktop")));
        const QStringList app = mimeTypes(home.filePath(QStringLiteral("applications/hx-erabu.desktop")));
        QCOMPARE(menu, app);
        for (const char *m : {"application/zip", "application/x-7z-compressed", "application/vnd.rar", "application/x-hx-erabu-volume"})
            QVERIFY2(menu.contains(QLatin1String(m)), m);
    }

    void videosAndPicturesGetOneFindRow()
    {
        // a disguised archive (a 7z behind a playable mp4) is video/mp4 to KIO: videos and pictures get a single row
        // that looks inside, not the archive submenu, and the app entry does not claim them (no 打开方式 entry)
        QTemporaryDir home;
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        const QString find = home.filePath(QStringLiteral("kio/servicemenus/hx-erabu-find.desktop"));
        QCOMPARE(mimeTypes(find), (QStringList{QStringLiteral("image/*"), QStringLiteral("video/*")}));
        const QByteArray body = read(find);
        QVERIFY(body.contains("\nActions=findHidden;\n"));
        QVERIFY(!body.contains("X-KDE-Submenu"));
        QVERIFY(body.contains("Name[zh_CN]=HX-Erabu: 查找并解压藏着的压缩包"));
        QVERIFY(body.contains("Exec=/x/hx-erabu extract --gui --find-hidden %F"));
        QVERIFY(QFileInfo(find).permissions() & QFile::ExeOwner);
        const QStringList app = mimeTypes(home.filePath(QStringLiteral("applications/hx-erabu.desktop")));
        for (const QString &m : app)
            QVERIFY2(!m.startsWith(QLatin1String("video/")) && !m.startsWith(QLatin1String("image/")), qPrintable(m));
    }

    void neverTakesTheDefaultApp()
    {
        // HX-Erabu shows up in 打开方式 and Dolphin's service menu, but Ark (InitialPreference=3) stays the default:
        // no mimeapps.list, no [Default Applications], and the lowest preference in the app entry
        QTemporaryDir home;
        const QStringList written = integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        for (const QString &f : written)
            QVERIFY2(!f.contains(QLatin1String("mimeapps")), qPrintable(f));
        QVERIFY(!QFileInfo::exists(home.filePath(QStringLiteral("applications/mimeapps.list"))));
        const QByteArray entry = read(home.filePath(QStringLiteral("applications/hx-erabu.desktop")));
        QVERIFY(entry.contains("\nInitialPreference=1\n"));
        QVERIFY(!entry.contains("Default Applications"));
    }

    void execWithSpacesIsQuoted()
    {
        QCOMPARE(integration::quoteExec(QStringLiteral("/opt/hx-erabu")), QStringLiteral("/opt/hx-erabu"));
        QCOMPARE(integration::quoteExec(QStringLiteral("/home/hx/My Apps/HX-Erabu.AppImage")),
                 QStringLiteral("\"/home/hx/My Apps/HX-Erabu.AppImage\""));
        // $ is escaped for Exec, then the backslash once more for the string value
        QCOMPARE(integration::quoteExec(QStringLiteral("/a$b")), QStringLiteral("\"/a\\\\$b\""));

        QTemporaryDir home;
        integration::install(home.path(), QStringLiteral("/home/hx/My Apps/HX-Erabu.AppImage"));
        const QByteArray body = read(home.filePath(QStringLiteral("kio/servicemenus/hx-erabu-extract.desktop")));
        QVERIFY(body.contains("Exec=\"/home/hx/My Apps/HX-Erabu.AppImage\" extract --gui --to here %F"));
    }

    void installTwiceIsTheSameAsOnce()
    {
        QTemporaryDir home;
        integration::install(home.path(), QStringLiteral("/a/hx-erabu"));
        integration::install(home.path(), QStringLiteral("/b/hx-erabu"));
        const QByteArray body = read(home.filePath(QStringLiteral("kio/servicemenus/hx-erabu-extract.desktop")));
        QVERIFY(body.contains("Exec=/b/hx-erabu extract"));
        QVERIFY(!body.contains("/a/hx-erabu"));
        QStringList all;
        for (const QString &d : {QStringLiteral("applications"), QStringLiteral("kio/servicemenus"), QStringLiteral("mime/packages")})
            all += QDir(home.filePath(d)).entryList(QDir::Files);
        QCOMPARE(all.size(), 4); // no .new or temp files left behind
    }

    void uninstallRemovesOnlyOursAndRemembers()
    {
        QTemporaryDir home;
        QDir().mkpath(home.filePath(QStringLiteral("kio/servicemenus")));
        QFile other(home.filePath(QStringLiteral("kio/servicemenus/ark.desktop")));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.close();

        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QVERIFY(!integration::declined(home.path()));
        QCOMPARE(integration::uninstall(home.path()).size(), 5);
        QVERIFY(!integration::installed(home.path()));
        QVERIFY(integration::declined(home.path()));
        QVERIFY(QFileInfo::exists(other.fileName()));
        QCOMPARE(integration::uninstall(home.path()).size(), 0); // again: nothing left, no error

        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QVERIFY(!integration::declined(home.path())); // an explicit install clears the mark
    }

    void anOlderInstallIsNotInstalled()
    {
        // installed by a version without the videos / pictures row: the first start installs again and adds it
        QTemporaryDir home;
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QVERIFY(QFile::remove(home.filePath(QStringLiteral("kio/servicemenus/hx-erabu-find.desktop"))));
        QVERIFY(!integration::installed(home.path()));
        QVERIFY(!integration::declined(home.path()));
    }
};

QTEST_GUILESS_MAIN(TstIntegration)
#include "tst_integration.moc"
