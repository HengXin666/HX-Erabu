// Open with: mimeapps.list precedence, added / removed associations, mimeinfo.cache, parent types, Exec field
// codes; setDefault; and files on the clipboard in Dolphin's and GNOME's formats
#include "FileClipboard.h"
#include "MimeApps.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QByteArray desktop(const char *name, const char *exec, const char *mimes, const char *extra = "")
{
    return QByteArray("[Desktop Entry]\nType=Application\nName=") + name + "\nName[zh_CN]=" + name + "-中文\nExec=" + exec
           + "\nMimeType=" + mimes + "\nIcon=" + name + "\n" + extra;
}

QStringList ids(const QList<DesktopApp> &apps)
{
    QStringList out;
    for (const DesktopApp &a : apps)
        out.append(a.id);
    return out;
}

} // namespace

class TstMimeApps : public QObject
{
    Q_OBJECT
    QTemporaryDir m_d;
    QString config, data, sys;

private slots:
    void initTestCase()
    {
        QLocale::setDefault(QLocale(QStringLiteral("zh_CN")));
        config = m_d.filePath(QStringLiteral("config"));
        data = m_d.filePath(QStringLiteral("data"));
        sys = m_d.filePath(QStringLiteral("sys"));
        const QString apps = sys + QStringLiteral("/applications");
        write(apps + QStringLiteral("/org.kde.kate.desktop"), desktop("Kate", "kate -b %U", "text/plain;"));
        write(apps + QStringLiteral("/org.kde.kwrite.desktop"), desktop("KWrite", "kwrite %U", "text/plain;"));
        write(apps + QStringLiteral("/gimp.desktop"), desktop("GIMP", "gimp-2.10 %f", "image/png;"));
        write(apps + QStringLiteral("/vlc.desktop"), desktop("VLC", "vlc --started-from-file", "video/mp4;"));
        write(apps + QStringLiteral("/hidden.desktop"), desktop("Hidden", "hidden %f", "text/plain;", "Hidden=true\n"));
        write(apps + QStringLiteral("/kde/okular.desktop"), desktop("Okular", "okular %U", "application/pdf;"));
        write(apps + QStringLiteral("/mimeinfo.cache"),
              "[MIME Cache]\ntext/plain=org.kde.kwrite.desktop;org.kde.kate.desktop;hidden.desktop;\nimage/png=gimp.desktop;\n"
              "video/mp4=vlc.desktop;\napplication/pdf=kde-okular.desktop;\n");
        // user data dir: no cache, so its MimeType= lines count; shadows nothing
        write(data + QStringLiteral("/applications/my-editor.desktop"), desktop("MyEd", "\"/opt/my editor/ed\" --new %F", "text/plain;"));
        write(config + QStringLiteral("/mimeapps.list"),
              "[Default Applications]\ntext/plain=missing.desktop;org.kde.kate.desktop;\n"
              "[Removed Associations]\ntext/plain=org.kde.kwrite.desktop;\n");
        write(config + QStringLiteral("/kde-mimeapps.list"), "[Added Associations]\nimage/png=org.kde.kate.desktop;\n");
    }

    void defaultsAndLists()
    {
        MimeApps m({config}, {data, sys}, {QStringLiteral("kde")});
        QCOMPARE(m.defaultFor(QStringLiteral("text/plain"))->id, QStringLiteral("org.kde.kate.desktop")); // first that exists
        QCOMPARE(m.defaultFor(QStringLiteral("text/plain"))->name, QStringLiteral("Kate-中文"));
        // kwrite removed, hidden left out, the user's editor from MimeType=
        QCOMPARE(ids(m.appsFor(QStringLiteral("text/plain"))), (QStringList{QStringLiteral("org.kde.kate.desktop"), QStringLiteral("my-editor.desktop")}));
        // the desktop-specific list adds kate for png, after nothing else is default there
        QCOMPARE(ids(m.appsFor(QStringLiteral("image/png"))), (QStringList{QStringLiteral("org.kde.kate.desktop"), QStringLiteral("gimp.desktop")}));
        // a subdirectory id, and a type known only by its parent (text/x-csrc is a text/plain)
        QCOMPARE(m.defaultFor(QStringLiteral("application/pdf"))->id, QStringLiteral("kde-okular.desktop"));
        QCOMPARE(m.defaultFor(QStringLiteral("text/x-csrc"))->id, QStringLiteral("org.kde.kate.desktop"));
        QVERIFY(!m.defaultFor(QStringLiteral("application/x-nothing-opens-this")));
    }

    // Arke apps::all_for (crates/platform/src/linux/apps.rs:64-88, 158-184, 273-285, 362; mime.rs:522-545): the type
    // and what it is a kind of (text/* always plain text), never application/octet-stream; [Default Applications] of
    // every list, then [Added Associations], then mimeinfo.cache; NoDisplay and other desktops' entries left out
    // unless a list names them the default
    void arkeOrderAndFilters()
    {
        QTemporaryDir d;
        const QString cfg = d.filePath(QStringLiteral("config")), usr = d.filePath(QStringLiteral("usr"));
        const QString apps = usr + QStringLiteral("/applications");
        write(apps + QStringLiteral("/firefox.desktop"), desktop("Firefox", "firefox %u", "text/html;image/svg+xml;application/pdf;"));
        write(apps + QStringLiteral("/chrome.desktop"), desktop("Chrome", "chrome %U", "text/html;application/pdf;"));
        write(apps + QStringLiteral("/com.chrome.desktop"), desktop("Chrome", "chrome %U", "text/html;application/pdf;", "NoDisplay=true\n"));
        write(apps + QStringLiteral("/kde-only.desktop"), desktop("KdeOnly", "kdeonly %f", "text/html;", "OnlyShowIn=KDE;\n"));
        write(apps + QStringLiteral("/gnome-only.desktop"), desktop("GnomeOnly", "gnomeonly %f", "text/html;", "OnlyShowIn=GNOME;\n"));
        write(apps + QStringLiteral("/not-kde.desktop"), desktop("NotKde", "notkde %f", "text/html;", "NotShowIn=KDE;\n"));
        write(apps + QStringLiteral("/hexed.desktop"), desktop("Hexed", "hexed %f", "application/octet-stream;"));
        write(apps + QStringLiteral("/kate.desktop"), desktop("Kate", "kate %U", "text/plain;"));
        write(apps + QStringLiteral("/pdfview.desktop"), desktop("PdfView", "pdfview %f", "application/pdf;", "NoDisplay=true\n"));
        write(apps + QStringLiteral("/mimeinfo.cache"),
              "[MIME Cache]\ntext/html=chrome.desktop;com.chrome.desktop;firefox.desktop;kde-only.desktop;gnome-only.desktop;not-kde.desktop;\n"
              "image/svg+xml=firefox.desktop;\napplication/pdf=chrome.desktop;com.chrome.desktop;firefox.desktop;pdfview.desktop;\n"
              "application/octet-stream=hexed.desktop;\ntext/plain=kate.desktop;\n");
        // the system list's default comes before the user's added association (Arke: every list's defaults first)
        write(apps + QStringLiteral("/mimeapps.list"), "[Default Applications]\ntext/html=firefox.desktop;\n");
        write(cfg + QStringLiteral("/mimeapps.list"),
              "[Added Associations]\ntext/html=kate.desktop;\n[Default Applications]\napplication/pdf=pdfview.desktop;\n");
        MimeApps m({cfg}, {usr}, {QStringLiteral("kde")});

        QCOMPARE(ids(m.appsFor(QStringLiteral("text/html"))),
                 (QStringList{QStringLiteral("firefox.desktop"), QStringLiteral("kate.desktop"), QStringLiteral("chrome.desktop"),
                              QStringLiteral("kde-only.desktop")}));
        // a text type: its own apps, then plain text's; never the apps for any file
        const QStringList svg = ids(m.appsFor(QStringLiteral("image/svg+xml")));
        QCOMPARE(svg.value(0), QStringLiteral("firefox.desktop"));
        QVERIFY(!svg.contains(QStringLiteral("hexed.desktop")));
        QCOMPARE(ids(m.appsFor(QStringLiteral("text/x-csrc"))), QStringList{QStringLiteral("kate.desktop")});
        QVERIFY(m.appsFor(QStringLiteral("application/x-nothing-opens-this")).isEmpty());
        QVERIFY(!m.defaultFor(QStringLiteral("application/x-nothing-opens-this")));
        // a NoDisplay app the user made the default stays, first; the NoDisplay copy of Chrome does not
        QCOMPARE(ids(m.appsFor(QStringLiteral("application/pdf"))),
                 (QStringList{QStringLiteral("pdfview.desktop"), QStringLiteral("chrome.desktop"), QStringLiteral("firefox.desktop")}));
        QCOMPARE(m.defaultFor(QStringLiteral("application/pdf"))->id, QStringLiteral("pdfview.desktop"));
        // without a named desktop every entry shows (GLib, Arke shown_in)
        MimeApps none({cfg}, {usr}, {});
        QVERIFY(ids(none.appsFor(QStringLiteral("text/html"))).contains(QStringLiteral("gnome-only.desktop")));
    }

    // Arke icons::named / find / base_dirs (crates/platform/src/linux/icons.rs:303-367): Icon= without its extension
    // in the theme, then a loose file of that name in ~/.icons, each data dir's icons, /usr/share/pixmaps
    void iconLookup()
    {
        QTemporaryDir d;
        const QString usr = d.filePath(QStringLiteral("usr"));
        write(usr + QStringLiteral("/icons/loose-app.png"), "png");
        write(usr + QStringLiteral("/icons/vec-app.svg"), "<svg/>");
        MimeApps m({d.filePath(QStringLiteral("cfg"))}, {usr}, {});
        QCOMPARE(MimeApps::themeIconName(QStringLiteral("htop.png")), QStringLiteral("htop"));
        QCOMPARE(MimeApps::themeIconName(QStringLiteral("org.app.Name")), QStringLiteral("org.app.Name"));
        QCOMPARE(m.looseIconFile(QStringLiteral("loose-app")), usr + QStringLiteral("/icons/loose-app.png"));
        QCOMPARE(m.looseIconFile(QStringLiteral("loose-app.png")), usr + QStringLiteral("/icons/loose-app.png"));
        QCOMPARE(m.looseIconFile(QStringLiteral("vec-app")), usr + QStringLiteral("/icons/vec-app.svg"));
        QCOMPARE(m.looseIconFile(QStringLiteral("no-such-icon")), QString());
        QCOMPARE(m.looseIconFile(QStringLiteral("../usr/icons/loose-app")), QString());
    }

    void setDefaultWritesUserList()
    {
        MimeApps m({config}, {data, sys}, {});
        QVERIFY(m.setDefault(QStringLiteral("image/png"), QStringLiteral("gimp.desktop")));
        QVERIFY(m.setDefault(QStringLiteral("text/plain"), QStringLiteral("my-editor.desktop")));
        QFile f(config + QStringLiteral("/mimeapps.list"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY(text.contains(QStringLiteral("text/plain=my-editor.desktop;\n")));
        QVERIFY(text.contains(QStringLiteral("image/png=gimp.desktop;\n")));
        QVERIFY(text.contains(QStringLiteral("[Removed Associations]\ntext/plain=org.kde.kwrite.desktop;")));
        m.refresh();
        QCOMPARE(m.defaultFor(QStringLiteral("text/plain"))->id, QStringLiteral("my-editor.desktop"));
    }

    void execLines()
    {
        MimeApps m({config}, {data, sys}, {});
        const QStringList files{QStringLiteral("/tmp/a b.txt"), QStringLiteral("/tmp/c.txt")};
        QCOMPARE(MimeApps::commandLines(*m.app(QStringLiteral("org.kde.kate.desktop")), files),
                 (QList<QStringList>{{QStringLiteral("kate"), QStringLiteral("-b"), QStringLiteral("file:///tmp/a%20b.txt"), QStringLiteral("file:///tmp/c.txt")}}));
        QCOMPARE(MimeApps::commandLines(*m.app(QStringLiteral("gimp.desktop")), files),
                 (QList<QStringList>{{QStringLiteral("gimp-2.10"), files.at(0)}, {QStringLiteral("gimp-2.10"), files.at(1)}}));
        QCOMPARE(MimeApps::commandLines(*m.app(QStringLiteral("my-editor.desktop")), files),
                 (QList<QStringList>{{QStringLiteral("/opt/my editor/ed"), QStringLiteral("--new"), files.at(0), files.at(1)}}));
        // no field code: the files go at the end
        QCOMPARE(MimeApps::commandLines(*m.app(QStringLiteral("vlc.desktop")), {files.at(1)}),
                 (QList<QStringList>{{QStringLiteral("vlc"), QStringLiteral("--started-from-file"), files.at(1)}}));
        QCOMPARE(MimeApps::splitExec(QStringLiteral("sh -c \"echo \\\"hi\\\" %%\" %i %c")),
                 (QStringList{QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("echo \"hi\" %%"), QStringLiteral("%i"), QStringLiteral("%c")}));
    }

    void terminalFromKdeglobals()
    {
        const QString g = m_d.filePath(QStringLiteral("kdeglobals"));
        write(g, "[General]\nTerminalApplication=sh -l\n");
        QCOMPARE(terminalCommand(g), (QStringList{QStringLiteral("sh"), QStringLiteral("-l")}));
    }

    void clipboardRoundTrip()
    {
        const QStringList paths{QStringLiteral("/tmp/a b.txt"), QStringLiteral("/tmp/中文")};
        std::unique_ptr<QMimeData> cut(encodeClipboardFiles(paths, true));
        QCOMPARE(cut->data(QStringLiteral("application/x-kde-cutselection")), QByteArray("1"));
        QCOMPARE(cut->data(QStringLiteral("x-special/gnome-copied-files")),
                 QByteArray("cut\nfile:///tmp/a%20b.txt\nfile:///tmp/%E4%B8%AD%E6%96%87"));
        QVERIFY(cut->hasFormat(QStringLiteral("text/uri-list")));
        QCOMPARE(cut->text(), paths.join(QLatin1Char('\n')));
        ClipboardFiles back = decodeClipboardFiles(cut.get());
        QCOMPARE(back.paths, paths);
        QVERIFY(back.cut);

        std::unique_ptr<QMimeData> copy(encodeClipboardFiles(paths, false));
        QVERIFY(!decodeClipboardFiles(copy.get()).cut);

        // what Dolphin puts there (uri-list + cut mark), and what Nautilus does (only the gnome format)
        QMimeData dolphin;
        dolphin.setData(QStringLiteral("text/uri-list"), "file:///home/x/a.txt\r\nhttps://example.org/\r\n");
        dolphin.setData(QStringLiteral("application/x-kde-cutselection"), "1");
        back = decodeClipboardFiles(&dolphin);
        QCOMPARE(back.paths, QStringList{QStringLiteral("/home/x/a.txt")});
        QVERIFY(back.cut);
        QMimeData nautilus;
        nautilus.setData(QStringLiteral("x-special/gnome-copied-files"), "copy\nfile:///home/x/b.txt");
        back = decodeClipboardFiles(&nautilus);
        QCOMPARE(back.paths, QStringList{QStringLiteral("/home/x/b.txt")});
        QVERIFY(!back.cut);
        QMimeData text;
        text.setText(QStringLiteral("/etc/passwd"));
        QVERIFY(decodeClipboardFiles(&text).paths.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstMimeApps)
#include "tst_mimeapps.moc"
