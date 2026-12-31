// erabu-viewbench: the picker's list (DetailList) or grid (ThumbnailGrid), configured as qml/Main.qml does, on
// one folder, offscreen. Prints one CSV line per round:
//   ready_ms     setFolder until the model is listed
//   frame_ms     setFolder until the first frame swapped after that (the rows on screen)
//   block_ms     longest gap between frames from setFolder to that frame, rendering continuously as a busy
//                indicator would (how long the window froze)
//   scroll_*     frame intervals while contentY moves by --step px every frame for --frames frames
//   sort_ms      sortBy("size") until the next frame (model reset, view rebuilt)
// then the median of every column. Usage:
//   QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software erabu-viewbench DIR [--view list|grid] [--runs N]
//                                                     [--frames N] [--step PX]
// Offscreen has no vsync: a frame follows the previous one as soon as the update request fires, so the
// intervals are the time one frame costs (GUI thread + software render), not a display's refresh
#include "FolderModel.h"
#include "IconTheme.h"
#include "ImageProviders.h"

#include <HxUi/HxUi.h>

#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QIcon>
#include <QImageReader>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>

#include <algorithm>

namespace {

constexpr char kQml[] = R"(
import QtQuick
import HxUi

Window {
    id: win
    width: 1040; height: 660; visible: true; color: Theme.background
    property string viewKind: "list"
    property alias view: loader.item
    Loader {
        id: loader
        anchors.fill: parent
        anchors.leftMargin: 241
        sourceComponent: win.viewKind === "grid" ? gridView : listView
    }
    Component {
        id: listView
        DetailList {
            model: files
            iconRole: "icon"
            titleRole: "name"
            dimRole: "dim"
            titleSortKey: "name"
            sortKey: files.sortKey
            ascending: files.ascending
            multiSelect: true
            columns: [{ role: "sizeText", title: qsTr("大小"), width: 96, align: "right", sortKey: "size" },
                      { role: "modifiedText", title: qsTr("修改时间"), width: 148, sortKey: "modified" }]
        }
    }
    Component {
        id: gridView
        ThumbnailGrid {
            model: files
            sourceRole: "source"
            titleRole: "name"
            compactRole: "compact"
            cellSize: 120
            aspect: 1
            fillMode: Image.PreserveAspectFit
            multiSelect: true
        }
    }
}
)";

double median(QList<double> v)
{
    if (v.isEmpty())
        return 0;
    std::sort(v.begin(), v.end());
    const qsizetype n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

double percentile(QList<double> v, double p)
{
    if (v.isEmpty())
        return 0;
    std::sort(v.begin(), v.end());
    return v[std::min<qsizetype>(v.size() - 1, qsizetype(p * (v.size() - 1) + 0.5))];
}

qint64 statusKb(const char *key)
{
    QFile f(QStringLiteral("/proc/self/status"));
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.startsWith(key))
            return line.mid(qstrlen(key)).trimmed().split(' ').value(0).toLongLong();
    }
    return -1;
}

// waits for the next frameSwapped (or the timeout), returning when it came on the clock
qint64 nextFrame(QQuickWindow *w, const QElapsedTimer &clock, int timeoutMs = 5000)
{
    QEventLoop loop;
    qint64 at = -1;
    auto c = QObject::connect(w, &QQuickWindow::frameSwapped, &loop, [&] {
        at = clock.nsecsElapsed();
        loop.quit();
    });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    w->update();
    loop.exec();
    QObject::disconnect(c);
    return at;
}

} // namespace

int main(int argc, char *argv[])
{
    qputenv("HXUI_REDUCED_MOTION", "1");
    QGuiApplication app(argc, argv);
    QCommandLineParser p;
    p.addPositionalArgument(QStringLiteral("dir"), QStringLiteral("folder to open"));
    const QCommandLineOption viewOpt(QStringLiteral("view"), QStringLiteral("list or grid"), QStringLiteral("v"), QStringLiteral("list"));
    const QCommandLineOption runsOpt(QStringLiteral("runs"), QStringLiteral("rounds"), QStringLiteral("n"), QStringLiteral("5"));
    const QCommandLineOption framesOpt(QStringLiteral("frames"), QStringLiteral("scroll frames"), QStringLiteral("n"), QStringLiteral("300"));
    const QCommandLineOption stepOpt(QStringLiteral("step"), QStringLiteral("scroll px per frame"), QStringLiteral("px"), QStringLiteral("40"));
    p.addOptions({viewOpt, runsOpt, framesOpt, stepOpt});
    p.process(app);
    const QString dir = p.positionalArguments().value(0);
    const int runs = std::max(1, p.value(runsOpt).toInt());
    const int frames = std::max(10, p.value(framesOpt).toInt());
    const qreal step = p.value(stepOpt).toDouble();
    QTextStream out(stdout);

    erabu::ensureIconSearchPaths();
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
        QIcon::setThemeName(QStringLiteral("breeze"));
    hxui::init(app);
    {
        QStringList mimes;
        for (const QByteArray &m : QImageReader::supportedMimeTypes())
            mimes.append(QString::fromLatin1(m));
        erabu::FolderModel::setDecodableMimes(mimes);
    }
    erabu::FolderModel files;
    files.setIconTheme(QSharedPointer<const erabu::IconTheme>::create(erabu::IconTheme::loadInstalled()));

    QQmlEngine engine;
    engine.addImageProvider(QStringLiteral("erabu-thumb"), new erabu::ThumbProvider);
    engine.addImageProvider(QStringLiteral("erabu-icon"), new erabu::ThemeIconProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("files"), &files);
    QQmlComponent component(&engine);
    component.setData(kQml, QUrl(QStringLiteral("qrc:/viewbench.qml")));
    QObject *root = component.createWithInitialProperties({{QStringLiteral("viewKind"), p.value(viewOpt)}});
    auto *win = qobject_cast<QQuickWindow *>(root);
    if (!win) {
        QTextStream(stderr) << component.errorString();
        return 1;
    }
    QElapsedTimer clock;
    clock.start();
    nextFrame(win, clock);

    out << "# dir " << dir << " view " << p.value(viewOpt) << " backend " << QQuickWindow::sceneGraphBackend()
        << " graphicsApi " << int(win->rendererInterface()->graphicsApi()) << " rss_start_kb " << statusKb("VmRSS:") << "\n";
    const QStringList cols = {QStringLiteral("ready_ms"), QStringLiteral("frame_ms"), QStringLiteral("block_ms"),
                              QStringLiteral("scroll_med_ms"), QStringLiteral("scroll_p95_ms"), QStringLiteral("scroll_max_ms"),
                              QStringLiteral("scroll_over33"), QStringLiteral("sort_ms"), QStringLiteral("rss_kb")};
    out << "round," << cols.join(QLatin1Char(',')) << ",rows\n";
    QHash<QString, QList<double>> all;
    for (int r = 1; r <= runs; ++r) {
        QHash<QString, double> v;
        files.setFolder(QString());
        files.sortBy(QStringLiteral("name"), true);
        nextFrame(win, clock);

        // open: every swapped frame from setFolder until the first one after listed
        QList<qint64> swaps;
        // keep asking for frames (as a busy indicator would), so a gap between two is the GUI thread blocked
        auto sc = QObject::connect(win, &QQuickWindow::frameSwapped, win, [&] {
            swaps.append(clock.nsecsElapsed());
            win->update();
        });
        win->update();
        qint64 ready = -1;
        QEventLoop listed;
        auto lc = QObject::connect(&files, &erabu::FolderModel::listed, &listed, [&] {
            ready = clock.nsecsElapsed();
            listed.quit();
        });
        const qint64 t0 = clock.nsecsElapsed();
        files.setFolder(dir);
        listed.exec();
        QObject::disconnect(lc);
        const qint64 shown = nextFrame(win, clock);
        QObject::disconnect(sc);
        v[QStringLiteral("ready_ms")] = (ready - t0) / 1e6;
        v[QStringLiteral("frame_ms")] = (shown - t0) / 1e6;
        qint64 prev = t0, worst = 0;
        for (qint64 s : std::as_const(swaps)) {
            worst = std::max(worst, s - prev);
            prev = s;
        }
        v[QStringLiteral("block_ms")] = worst / 1e6;

        // scroll: move one step per frame, measure the interval between swaps
        QObject *view = root->property("view").value<QObject *>();
        QList<double> gaps;
        qint64 last = clock.nsecsElapsed();
        QEventLoop scroll;
        auto fc = QObject::connect(win, &QQuickWindow::frameSwapped, win, [&] {
            const qint64 now = clock.nsecsElapsed();
            gaps.append((now - last) / 1e6);
            last = now;
            if (gaps.size() >= frames) {
                scroll.quit();
                return;
            }
            const qreal maxY = view->property("contentHeight").toReal() - view->property("height").toReal();
            qreal y = view->property("contentY").toReal() + step;
            if (y > maxY)
                y = 0;
            view->setProperty("contentY", y);
        });
        view->setProperty("contentY", view->property("contentY").toReal() + step);
        last = clock.nsecsElapsed();
        scroll.exec();
        QObject::disconnect(fc);
        v[QStringLiteral("scroll_med_ms")] = median(gaps);
        v[QStringLiteral("scroll_p95_ms")] = percentile(gaps, 0.95);
        v[QStringLiteral("scroll_max_ms")] = *std::max_element(gaps.cbegin(), gaps.cend());
        v[QStringLiteral("scroll_over33")] = double(std::count_if(gaps.cbegin(), gaps.cend(), [](double g) { return g > 33.4; }));

        const qint64 s0 = clock.nsecsElapsed();
        files.sortBy(QStringLiteral("size"), true);
        v[QStringLiteral("sort_ms")] = (nextFrame(win, clock) - s0) / 1e6;
        v[QStringLiteral("rss_kb")] = double(statusKb("VmRSS:"));

        out << r;
        for (const QString &c : cols) {
            all[c].append(v.value(c));
            out << ',' << QString::number(v.value(c), 'f', 1);
        }
        out << ',' << files.rowCount() << '\n';
        out.flush();
    }
    out << "median";
    for (const QString &c : cols)
        out << ',' << QString::number(median(all.value(c)), 'f', 1);
    out << ',' << files.rowCount() << '\n';
    out << "# peak_rss_kb " << statusKb("VmHWM:") << "\n";
    return 0;
}
