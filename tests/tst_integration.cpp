// hx-erabu --install-integration: what lands in the user's data home, where Exec points, idempotence, uninstall
#include "ArchiveDefaults.h"
#include "Integration.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <memory>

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
    std::unique_ptr<QTemporaryDir> m_config;
    QString config(const QString &name) const { return QDir(m_config->path()).filePath(name); }
    static void write(const QString &path, const QByteArray &data)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }

private slots:
    // never the real ~/.config/mimeapps.list: each test has a config home of its own
    void init()
    {
        m_config = std::make_unique<QTemporaryDir>();
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_config->path()));
        qunsetenv("XDG_CURRENT_DESKTOP");
    }
    void installWritesEveryFileWithExecPointed()
    {
        QTemporaryDir home;
        const QString exec = QStringLiteral("/home/hx/Apps/HX-Erabu.AppImage");
        QString error;
        const QStringList written = integration::install(home.path(), exec, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(written.size(), 9); // and mimeapps.list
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

    void takesTheArchiveDefaultsAndPutsThemBack()
    {
        // HX-Erabu opens archives (the owner, 2027-01-01): every MimeType of the app entry gets it first in the
        // user's mimeapps.list, the program named before stays behind it; uninstall puts the list back as it was
        QTemporaryDir home;
        const QString list = config(QStringLiteral("mimeapps.list"));
        const QByteArray before = "# mine\n[Added Associations]\ntext/plain=kate.desktop;\n\n[Default Applications]\n"
                                  "application/zip=org.kde.ark.desktop;\ntext/plain=org.kde.kate.desktop;\n";
        write(list, before);
        const QStringList written = integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QVERIFY(written.contains(list));
        const QString text = QString::fromUtf8(read(list));
        const QStringList types = mimeTypes(home.filePath(QStringLiteral("applications/hx-erabu.desktop")));
        QVERIFY(types.contains(QStringLiteral("application/x-7z-compressed")));
        for (const QString &m : types)
            QVERIFY2(integration::defaultValue(text, m).value_or(QString()).startsWith(QLatin1String("hx-erabu.desktop;")), qPrintable(m));
        QCOMPARE(*integration::defaultValue(text, QStringLiteral("application/zip")), QStringLiteral("hx-erabu.desktop;org.kde.ark.desktop;"));
        QCOMPARE(*integration::defaultValue(text, QStringLiteral("text/plain")), QStringLiteral("org.kde.kate.desktop;"));
        QVERIFY(text.startsWith(QLatin1String("# mine\n[Added Associations]\ntext/plain=kate.desktop;\n")));
        QVERIFY(integration::installed(home.path()));

        integration::uninstall(home.path());
        QCOMPARE(read(list), before);
    }

    void installAgainTakesTheDefaultBackLikeArke()
    {
        // Arke folder_handler.rs:118-165: registering again puts Arke first again, the record keeps the first value
        QTemporaryDir home;
        const QString list = config(QStringLiteral("mimeapps.list"));
        write(list, "[Default Applications]\napplication/zip=org.kde.ark.desktop;\n");
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QString text = QString::fromUtf8(read(list));
        text = integration::withDefault(text, QStringLiteral("application/zip"), QStringLiteral("org.kde.ark.desktop;"));
        write(list, text.toUtf8());
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QCOMPARE(*integration::defaultValue(QString::fromUtf8(read(list)), QStringLiteral("application/zip")),
                 QStringLiteral("hx-erabu.desktop;org.kde.ark.desktop;"));
        integration::uninstall(home.path());
        QCOMPARE(*integration::defaultValue(QString::fromUtf8(read(list)), QStringLiteral("application/zip")),
                 QStringLiteral("org.kde.ark.desktop;"));
    }

    void uninstallLeavesADefaultTheUserChangedSince()
    {
        // Arke folder_handler.rs:170-181: unregister puts back only what is still Arke's
        QTemporaryDir home;
        const QString list = config(QStringLiteral("mimeapps.list"));
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QString text = QString::fromUtf8(read(list));
        text = integration::withDefault(text, QStringLiteral("application/zip"), QStringLiteral("org.kde.ark.desktop;"));
        write(list, text.toUtf8());
        integration::uninstall(home.path());
        const QString after = QString::fromUtf8(read(list));
        QCOMPARE(*integration::defaultValue(after, QStringLiteral("application/zip")), QStringLiteral("org.kde.ark.desktop;"));
        QVERIFY(!integration::defaultValue(after, QStringLiteral("application/x-7z-compressed")));
    }

    void theDesktopsOwnListWinsWhenItNamesADefault()
    {
        QTemporaryDir home;
        qputenv("XDG_CURRENT_DESKTOP", "KDE");
        const QString own = config(QStringLiteral("kde-mimeapps.list"));
        write(own, "[Default Applications]\napplication/zip=org.kde.ark.desktop;\n");
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        qunsetenv("XDG_CURRENT_DESKTOP");
        QCOMPARE(*integration::defaultValue(QString::fromUtf8(read(own)), QStringLiteral("application/zip")),
                 QStringLiteral("hx-erabu.desktop;org.kde.ark.desktop;"));
        // the types kde-mimeapps.list names nothing for go in mimeapps.list
        QVERIFY(!integration::defaultValue(QString::fromUtf8(read(own)), QStringLiteral("application/x-7z-compressed")));
        QCOMPARE(*integration::defaultValue(QString::fromUtf8(read(config(QStringLiteral("mimeapps.list")))),
                                            QStringLiteral("application/x-7z-compressed")),
                 QStringLiteral("hx-erabu.desktop;"));
        integration::uninstall(home.path());
        QCOMPARE(read(own), QByteArray("[Default Applications]\napplication/zip=org.kde.ark.desktop;\n"));
    }

    void withDefaultKeepsEveryOtherLine()
    {
        using integration::withDefault;
        QCOMPARE(withDefault(QString(), QStringLiteral("a/b"), QStringLiteral("x;")), QStringLiteral("[Default Applications]\na/b=x;\n"));
        QCOMPARE(withDefault(QStringLiteral("[Added Associations]\nq=r;\n"), QStringLiteral("a/b"), QStringLiteral("x;")),
                 QStringLiteral("[Added Associations]\nq=r;\n\n[Default Applications]\na/b=x;\n"));
        // a key given twice is left once; the new one after the group's last line, before the blank lines
        QCOMPARE(withDefault(QStringLiteral("[Default Applications]\na/b=1;\nc=d;\na/b=2;\n"), QStringLiteral("a/b"), QStringLiteral("x;")),
                 QStringLiteral("[Default Applications]\na/b=x;\nc=d;\n"));
        QCOMPARE(withDefault(QStringLiteral("[Default Applications]\nc=d;\n\n[Other]\n"), QStringLiteral("a/b"), QStringLiteral("x;")),
                 QStringLiteral("[Default Applications]\nc=d;\na/b=x;\n\n[Other]\n"));
        QCOMPARE(withDefault(QStringLiteral("[Default Applications]\na/b=x;\nc=d;\n"), QStringLiteral("a/b"), std::nullopt),
                 QStringLiteral("[Default Applications]\nc=d;\n"));
        // a comment that looks like the key is not it
        QVERIFY(!integration::defaultValue(QStringLiteral("[Default Applications]\n# a/b=x;\n"), QStringLiteral("a/b")));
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
        QCOMPARE(integration::uninstall(home.path()).size(), 9); // and mimeapps.list put back
        for (const char *size : {"48x48", "128x128", "256x256", "scalable"})
            QVERIFY2(QDir(home.filePath(QStringLiteral("icons/hicolor/%1/apps").arg(QLatin1String(size)))).isEmpty(), size);
        QVERIFY(!integration::installed(home.path()));
        QVERIFY(integration::declined(home.path()));
        QVERIFY(QFileInfo::exists(other.fileName()));
        QCOMPARE(integration::uninstall(home.path()).size(), 0); // again: nothing left, no error

        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        QVERIFY(!integration::declined(home.path())); // an explicit install clears the mark
    }

    void entryIconAndWindowsShareOneName()
    {
        // the task manager and Alt+Tab find a window's icon through its app_id: the entry's file name, its Icon= and
        // StartupWMClass= and every icon file are kAppId (Arke: desktop_entry.rs APP_ID, ICON_SIZES)
        const QString id = QString::fromLatin1(integration::kAppId);
        QTemporaryDir home;
        integration::install(home.path(), QStringLiteral("/x/hx-erabu"));
        const QByteArray entry = read(home.filePath(QStringLiteral("applications/%1.desktop").arg(id)));
        QVERIFY(entry.contains("\nIcon=" + id.toUtf8() + "\n"));
        QVERIFY(entry.contains("\nStartupWMClass=" + id.toUtf8() + "\n"));
        QVERIFY(entry.contains("\nStartupNotify=true\n"));
        for (int size : {48, 128, 256}) {
            // a PNG's IHDR: width and height, big endian, at bytes 16 and 20
            const QByteArray png = read(home.filePath(QStringLiteral("icons/hicolor/%1x%1/apps/%2.png").arg(size).arg(id)));
            QVERIFY(png.startsWith("\x89PNG\r\n\x1a\n"));
            QCOMPARE(qFromBigEndian<quint32>(png.constData() + 16), quint32(size));
            QCOMPARE(qFromBigEndian<quint32>(png.constData() + 20), quint32(size));
        }
        QVERIFY(read(home.filePath(QStringLiteral("icons/hicolor/scalable/apps/%1.svg").arg(id))).contains("<svg"));
    }

    void refreshesAnIconCacheThatIsThere()
    {
        // a running desktop with an icon-theme.cache for the user's icons reads them from it alone and showed a blank
        // icon after the install (Arke #1704): the cache is brought up to date once there and once gone; without a
        // cache there is nothing to refresh
        QTemporaryDir root;
        const QString home = root.filePath(QStringLiteral("home"));
        const QString tools = root.filePath(QStringLiteral("tools"));
        const QString calls = root.filePath(QStringLiteral("calls"));
        const QString icon = home + QStringLiteral("/icons/hicolor/48x48/apps/hx-erabu.png");
        QVERIFY(QDir().mkpath(tools));
        QFile tool(tools + QStringLiteral("/gtk-update-icon-cache"));
        QVERIFY(tool.open(QIODevice::WriteOnly));
        // writes down what it was asked and whether the icon was there, then fails (a failing tool fails nothing)
        tool.write(QStringLiteral("#!/bin/sh\n[ -e '%1' ] && there=yes || there=no\necho \"$* $there\" >>'%2'\nexit 1\n")
                       .arg(icon, calls).toUtf8());
        tool.close();
        tool.setPermissions(tool.permissions() | QFile::ExeOwner);
        const QByteArray path = qgetenv("PATH");
        // only the fake: the other refreshers (kbuildsycoca6 would rebuild the real session's cache) are skipped
        qputenv("PATH", QFile::encodeName(tools));
        const auto run = [&](bool install) {
            if (install)
                integration::install(home, QStringLiteral("/x/hx-erabu"));
            else
                integration::uninstall(home);
            integration::refreshCaches(home, true);
            return QString::fromUtf8(read(calls));
        };

        QCOMPARE(run(true), QString()); // no cache, nothing to refresh
        QFile cache(home + QStringLiteral("/icons/hicolor/icon-theme.cache"));
        QVERIFY(cache.open(QIODevice::WriteOnly));
        cache.write("old");
        cache.close();
        const QString installed = QStringLiteral("-f -t %1/icons/hicolor yes\n").arg(home);
        QCOMPARE(run(true), installed);
        QCOMPARE(run(false), installed + QStringLiteral("-f -t %1/icons/hicolor no\n").arg(home));
        qputenv("PATH", path);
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
