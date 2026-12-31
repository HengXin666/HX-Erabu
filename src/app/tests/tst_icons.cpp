// image://erabu-icon/<name> under Qt Quick's async loading: every request comes back Ready with pixels, whichever thread
// asks, and offscreen (no desktop theme) still finds the XDG icon themes
#include "ImageProviders.h"

#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QMutex>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace erabu;

namespace {

// the mime icon names a 1k folder of mixed files asks for (scripts/bench-list.sh), plus one the theme lacks
const QStringList kNames = {
    QStringLiteral("folder"), QStringLiteral("text-x-generic"), QStringLiteral("text-markdown"),
    QStringLiteral("text-html"), QStringLiteral("image-png"), QStringLiteral("image-jpeg"),
    QStringLiteral("application-pdf"), QStringLiteral("application-json"), QStringLiteral("application-zip"),
    QStringLiteral("video-mp4"), QStringLiteral("application-x-nothing-like-this"),
};

QtMessageHandler g_prev = nullptr;
QAtomicInt g_failed;

void countFailures(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    if (msg.contains(QLatin1String("Failed to get image from provider")))
        g_failed.fetchAndAddRelaxed(1);
    g_prev(type, ctx, msg);
}

// a small scalable theme under <root>/icons so the test does not depend on what the machine has installed
void writeTheme(const QString &dataDir)
{
    const QString root = dataDir + QStringLiteral("/icons");
    QDir(root).mkpath(QStringLiteral("erabutest/scalable"));
    QFile index(root + QStringLiteral("/erabutest/index.theme"));
    QVERIFY(index.open(QIODevice::WriteOnly));
    index.write("[Icon Theme]\nName=erabutest\nDirectories=scalable\n\n"
                "[scalable]\nSize=32\nMinSize=8\nMaxSize=512\nType=Scalable\n");
    int hue = 0;
    for (const QString &n : kNames) {
        if (n.startsWith(QLatin1String("application-x-nothing")))
            continue;
        QFile svg(root + QStringLiteral("/erabutest/scalable/") + n + QStringLiteral(".svg"));
        QVERIFY(svg.open(QIODevice::WriteOnly));
        svg.write(QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='32' height='32'>"
                                 "<rect x='2' y='4' width='28' height='24' rx='3' fill='hsl(%1,70%,50%)'/>"
                                 "<path d='M6 10h20M6 16h20M6 22h12' stroke='#fff' stroke-width='2'/></svg>")
                      .arg(hue += 30)
                      .toUtf8());
    }
}

} // namespace

class TstIcons : public QObject
{
    Q_OBJECT
    QTemporaryDir m_themes;

private slots:
    void initTestCase()
    {
        QVERIFY(m_themes.isValid());
        writeTheme(m_themes.path());
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_themes.path() + QStringLiteral("/home")));
        qputenv("XDG_DATA_DIRS", QFile::encodeName(m_themes.path()));
        g_prev = qInstallMessageHandler(countFailures);
    }

    // the offscreen platform has no desktop theme, so Qt searches only :/icons until the XDG dirs are added
    void offscreenFindsXdgThemes()
    {
        QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
        ensureIconSearchPaths();
        QVERIFY2(QIcon::themeSearchPaths().contains(m_themes.path() + QStringLiteral("/icons")),
                 qPrintable(QIcon::themeSearchPaths().join(QLatin1Char(':'))));
        QIcon::setThemeName(QStringLiteral("erabutest"));
        QVERIFY(!QIcon::fromTheme(QStringLiteral("folder")).isNull());
    }

    // the views load icons with asynchronous: true, which runs the provider on QQuickPixmapReader's thread
    void asyncImagesAllLoad()
    {
        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("erabu-icon"), new ThemeIconProvider);
        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "Item {\n"
            "    id: root\n"
            "    property var names: []\n"
            "    property int ready: 0\n"
            "    property int blank: 0\n"
            "    property int failed: 0\n"
            "    Repeater {\n"
            "        model: 1000\n"
            "        Image {\n"
            "            required property int index\n"
            "            asynchronous: true\n"
            "            cache: false\n"
            "            sourceSize: Qt.size(24 + (index % 4) * 8, 24 + (index % 4) * 8)\n"
            "            source: \"image://erabu-icon/\" + root.names[index % root.names.length]\n"
            "            onStatusChanged: {\n"
            "                if (status === Image.Ready && implicitWidth > 0) root.ready++\n"
            "                else if (status === Image.Ready) root.blank++\n"
            "                else if (status === Image.Error) root.failed++\n"
            "            }\n"
            "        }\n"
            "    }\n"
            "}\n", QUrl());
        g_failed = 0;
        std::unique_ptr<QObject> root(component.createWithInitialProperties({{QStringLiteral("names"), kNames}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ready").toInt() + root->property("blank").toInt() + root->property("failed").toInt(),
                                 1000, 60000);
        qInfo("ready %d blank %d failed %d provider-failure-warnings %d", root->property("ready").toInt(),
              root->property("blank").toInt(), root->property("failed").toInt(), g_failed.loadRelaxed());
        QCOMPARE(root->property("ready").toInt(), 1000);
        QCOMPARE(g_failed.loadRelaxed(), 0);
    }

    // many threads ask for the same icon at once (what several reader threads or windows would do)
    void concurrentRequestsAgree()
    {
        ThemeIconProvider provider;
        constexpr int kThreads = 8;
        constexpr int kPerThread = 25;
        QMutex lock;
        QList<QImage> images;
        auto count = [&] {
            QMutexLocker l(&lock);
            return images.size();
        };
        std::vector<std::unique_ptr<QThread>> threads;
        for (int t = 0; t < kThreads; ++t) {
            auto &th = threads.emplace_back(std::make_unique<QThread>());
            th->start();
            auto *anchor = new QObject;
            anchor->moveToThread(th.get());
            QMetaObject::invokeMethod(anchor, [&, anchor] {
                for (int i = 0; i < kPerThread; ++i) {
                    QQuickImageResponse *r = provider.requestImageResponse(QStringLiteral("application-pdf"), QSize(48, 48));
                    connect(r, &QQuickImageResponse::finished, anchor, [&, r] {
                        std::unique_ptr<QQuickTextureFactory> f(r->textureFactory());
                        QMutexLocker l(&lock);
                        images.append(f ? f->image() : QImage());
                        r->deleteLater();
                    });
                }
            });
            connect(th.get(), &QThread::finished, anchor, &QObject::deleteLater);
        }
        QTRY_COMPARE_WITH_TIMEOUT(count(), kThreads * kPerThread, 30000);
        for (auto &th : threads) {
            th->quit();
            th->wait();
        }
        QVERIFY(!images.first().isNull());
        QCOMPARE(images.first().size(), QSize(48, 48));
        for (const QImage &img : std::as_const(images))
            QCOMPARE(img, images.first());
    }

    // a theme with nothing to give is an Image.Error, never a blank Ready
    void missingIconIsAnError()
    {
        QIcon::setThemeName(QStringLiteral("erabu-no-such-theme"));
        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("erabu-icon"), new ThemeIconProvider);
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "Image { asynchronous: true; sourceSize: Qt.size(32, 32); source: \"image://erabu-icon/folder\" }\n",
                          QUrl());
        std::unique_ptr<QObject> image(component.create());
        QVERIFY2(image, qPrintable(component.errorString()));
        QTRY_COMPARE_WITH_TIMEOUT(image->property("status").toInt(), 3 /* Image.Error */, 10000);
        QIcon::setThemeName(QStringLiteral("erabutest"));
    }
};

QTEST_MAIN(TstIcons)
#include "tst_icons.moc"
