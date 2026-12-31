#include "Bench.h"

#include "FolderModel.h"
#include "HideRules.h"
#include "IconTheme.h"
#include "NaturalSort.h"
#include "PortalService.h"
#include "ThumbnailCache.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImageReader>
#include <QMimeDatabase>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <climits>
#include <malloc.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace erabu {

namespace {

class ShownWaiter : public QObject
{
    Q_OBJECT
public:
    double ms = -1;
    bool got = false;
public slots:
    void onShown(double v)
    {
        ms = v;
        got = true;
        emit arrived();
    }
signals:
    void arrived();
};

qint64 statusKb(uint pid, const char *key)
{
    QFile f(QStringLiteral("/proc/%1/%2").arg(pid).arg(qstrcmp(key, "Pss:") == 0 ? QStringLiteral("smaps_rollup") : QStringLiteral("status")));
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.startsWith(key))
            return line.mid(qstrlen(key)).trimmed().split(' ').value(0).toLongLong();
    }
    return -1;
}

double cpuSeconds(uint pid)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    const QByteArray s = f.readAll();
    const QList<QByteArray> fields = s.mid(s.lastIndexOf(')') + 2).split(' ');
    return (fields.value(11).toLongLong() + fields.value(12).toLongLong()) / double(sysconf(_SC_CLK_TCK));
}

bool waitFor(ShownWaiter &w, int timeoutMs)
{
    if (w.got)
        return true;
    QEventLoop loop;
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    QObject::connect(&w, &ShownWaiter::arrived, &loop, &QEventLoop::quit);
    loop.exec();
    return w.got;
}

// the longest gap between two ticks of a 1 ms timer on this thread: how long the event loop was blocked
class StallProbe : public QObject
{
public:
    StallProbe()
    {
        m_timer.setTimerType(Qt::PreciseTimer);
        m_timer.setInterval(1);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            const qint64 now = m_clock.nsecsElapsed();
            m_max = std::max(m_max, now - m_last);
            m_last = now;
        });
        m_clock.start();
        m_timer.start();
    }
    void reset() { m_last = m_clock.nsecsElapsed(); m_max = 0; }
    // includes the gap still open now, so a block right before the read counts
    double maxMs() const { return std::max(m_max, m_clock.nsecsElapsed() - m_last) / 1e6; }

private:
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_last = 0;
    qint64 m_max = 0;
};

double msSince(const QElapsedTimer &t) { return t.nsecsElapsed() / 1e6; }

double median(QList<double> v)
{
    if (v.isEmpty())
        return 0;
    std::sort(v.begin(), v.end());
    const qsizetype n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

// a synchronous FolderModel::list split into its steps, to say which one the listing time is
struct ListProfile
{
    double dirent = 0, stat = 0, mime = 0, icon = 0, thumb = 0, rules = 0;
};

ListProfile profileList(const QString &folder, const IconTheme *theme, const QSet<QString> &decodable)
{
    ListProfile p;
    QElapsedTimer t;
    t.start();
    const QFileInfoList infos = QDir(folder).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::NoSort);
    p.dirent = msSince(t);
    static const QMimeDatabase db;
    static const HideRules rules;
    qint64 stat = 0, mime = 0, icon = 0, thumb = 0, rul = 0;
    QElapsedTimer s;
    s.start();
    qint64 sink = 0;
    for (const QFileInfo &fi : infos) {
        qint64 a = s.nsecsElapsed();
        const bool dir = fi.isDir();
        sink += dir ? 0 : fi.size();
        sink += fi.lastModified().toMSecsSinceEpoch() & 1;
        qint64 b = s.nsecsElapsed();
        stat += b - a;
        const QString name = fi.fileName();
        sink += rules.hides(name);
        a = s.nsecsElapsed();
        rul += a - b;
        QString mt = QStringLiteral("inode/directory");
        QString iconName = QStringLiteral("folder");
        if (!dir) {
            const QMimeType m = db.mimeTypeForFile(fi, QMimeDatabase::MatchExtension);
            mt = m.name();
            iconName = m.iconName();
        }
        b = s.nsecsElapsed();
        mime += b - a;
        const QString svg = theme ? (dir ? theme->folderIcon(name) : theme->fileIcon(name)) : QString();
        const QString url = svg.isEmpty() ? QStringLiteral("image://erabu-icon/") + iconName : QUrl::fromLocalFile(svg).toString();
        sink += url.size() & 1;
        a = s.nsecsElapsed();
        icon += a - b;
        if (!dir)
            sink += decodable.contains(mt) || !thumbnailFile(fi.absoluteFilePath()).isEmpty();
        b = s.nsecsElapsed();
        thumb += b - a;
    }
    p.stat = stat / 1e6;
    p.mime = mime / 1e6;
    p.icon = icon / 1e6;
    p.thumb = thumb / 1e6;
    p.rules = rul / 1e6;
    if (sink == -1)
        qInfo() << sink;
    return p;
}

// hx-erabu bench --list DIR [--runs N]: the picker's folder model on DIR, in this process, N rounds. Per round:
// first_ms (setFolder until a view could show a row), ready_ms (until listed), block_ms (longest main thread
// block in between), sort_size_ms / sort_name_ms (sortBy until the rows are in the new order: the worker sorts),
// sort_block_ms (the longest main thread block over both sorts), leave_ms
// (setFolder away, freeing the rows), list_ms (the worker body alone), natsort_ms (natural sort keys of the names
// and a stable_sort by them), the steps of the worker body, and RSS once listed, before and after
// malloc_trim, malloc's bytes in use, and the peak so far (round 1: the opening's own peak). Then the median of every column
int runListBench(const QString &folder, int runs)
{
    QTextStream out(stdout);
    if (!QFileInfo(folder).isDir()) {
        QTextStream(stderr) << "bench: " << folder << " is not a folder\n";
        return 2;
    }
    {
        QStringList mimes;
        for (const QByteArray &m : QImageReader::supportedMimeTypes())
            mimes.append(QString::fromLatin1(m));
        FolderModel::setDecodableMimes(mimes);
    }
    QSet<QString> decodable;
    for (const QByteArray &m : QImageReader::supportedMimeTypes())
        decodable.insert(QString::fromLatin1(m));
    const auto theme = QSharedPointer<const IconTheme>::create(IconTheme::loadInstalled());
    const uint pid = uint(getpid());
    StallProbe probe;
    const QStringList cols = {QStringLiteral("first_ms"),     QStringLiteral("ready_ms"),     QStringLiteral("block_ms"),
                              QStringLiteral("sort_size_ms"), QStringLiteral("sort_name_ms"), QStringLiteral("sort_block_ms"),
                              QStringLiteral("leave_ms"),
                              QStringLiteral("list_ms"),      QStringLiteral("natsort_ms"),   QStringLiteral("dirent_ms"),
                              QStringLiteral("stat_ms"),      QStringLiteral("rules_ms"),     QStringLiteral("mime_ms"),
                              QStringLiteral("icon_ms"),      QStringLiteral("thumb_ms"),     QStringLiteral("rss_kb"),
                              QStringLiteral("rss_trim_kb"),  QStringLiteral("heap_kb"),      QStringLiteral("rss_hwm_kb")};
    QHash<QString, QList<double>> all;
    out << "# folder " << folder << " theme " << (theme->isValid() ? theme->id() : QStringLiteral("none")) << " rss_start_kb "
        << statusKb(pid, "VmRSS:") << "\n";
    out << "round," << cols.join(QLatin1Char(',')) << ",rows\n";
    int rows = 0;
    for (int r = 1; r <= runs; ++r) {
        QHash<QString, double> v;
        FolderModel model;
        model.setIconTheme(theme);
        QElapsedTimer clock;
        double first = -1;
        auto seen = [&] {
            if (first < 0 && model.rowCount() > 0)
                first = msSince(clock);
        };
        QObject::connect(&model, &QAbstractItemModel::modelReset, &model, seen);
        QObject::connect(&model, &QAbstractItemModel::rowsInserted, &model, seen);
        QEventLoop loop;
        QObject::connect(&model, &FolderModel::listed, &loop, &QEventLoop::quit);
        probe.reset();
        clock.start();
        model.setFolder(folder);
        loop.exec();
        v[QStringLiteral("ready_ms")] = msSince(clock);
        v[QStringLiteral("block_ms")] = probe.maxMs();
        v[QStringLiteral("first_ms")] = first;
        v[QStringLiteral("rss_kb")] = statusKb(pid, "VmRSS:");
        v[QStringLiteral("rss_hwm_kb")] = statusKb(pid, "VmHWM:"); // the opening's peak in round 1 only
        v[QStringLiteral("heap_kb")] = double(mallinfo2().uordblks / 1024); // bytes malloc has handed out and not got back
        malloc_trim(0); // what is left is the model's live data, not freed memory the allocator kept
        v[QStringLiteral("rss_trim_kb")] = statusKb(pid, "VmRSS:");
        rows = model.rowCount();
        // sortBy returns at once; the new order is in when the model has settled
        auto sorted = [&model] {
            if (model.isSettled())
                return;
            QEventLoop wait;
            QObject::connect(&model, &FolderModel::settled, &wait, &QEventLoop::quit);
            wait.exec();
        };
        probe.reset();
        clock.restart();
        model.sortBy(QStringLiteral("size"), true);
        sorted();
        v[QStringLiteral("sort_size_ms")] = msSince(clock);
        clock.restart();
        model.sortBy(QStringLiteral("name"), true);
        sorted();
        v[QStringLiteral("sort_name_ms")] = msSince(clock);
        v[QStringLiteral("sort_block_ms")] = probe.maxMs();
        clock.restart();
        model.setFolder(QStringLiteral("/"));
        v[QStringLiteral("leave_ms")] = msSince(clock);
        loop.exec(); // let the listing of / finish so it does not overlap the next round

        clock.restart();
        QString error;
        QList<Entry> entries = FolderModel::list(folder, theme.data(), HideRules(), &error);
        v[QStringLiteral("list_ms")] = msSince(clock);
        QStringList names;
        names.reserve(entries.size());
        for (const Entry &e : std::as_const(entries))
            names.append(e.name);
        entries.clear();
        // the natural order as the worker sorts: a collation key per name, then flat compares of the keys
        clock.restart();
        std::vector<std::pair<QString, QString>> keyed;
        keyed.reserve(size_t(names.size()));
        for (const QString &n : std::as_const(names))
            keyed.emplace_back(naturalSortKey(n), n);
        std::stable_sort(keyed.begin(), keyed.end());
        v[QStringLiteral("natsort_ms")] = msSince(clock);
        const ListProfile p = profileList(folder, theme.data(), decodable);
        v[QStringLiteral("dirent_ms")] = p.dirent;
        v[QStringLiteral("stat_ms")] = p.stat;
        v[QStringLiteral("rules_ms")] = p.rules;
        v[QStringLiteral("mime_ms")] = p.mime;
        v[QStringLiteral("icon_ms")] = p.icon;
        v[QStringLiteral("thumb_ms")] = p.thumb;

        out << r;
        for (const QString &c : cols) {
            all[c].append(v.value(c));
            out << ',' << QString::number(v.value(c), 'f', c.startsWith(QLatin1String("rss")) ? 0 : 1);
        }
        out << ',' << rows << '\n';
        out.flush();
    }
    out << "median";
    for (const QString &c : cols)
        out << ',' << QString::number(median(all.value(c)), 'f', c.startsWith(QLatin1String("rss")) ? 0 : 1);
    out << ',' << rows << '\n';
    out << "# peak_rss_kb " << statusKb(pid, "VmHWM:") << " end_rss_kb " << statusKb(pid, "VmRSS:") << "\n";
    return 0;
}

} // namespace

int runBench(const QStringList &args)
{
    QTextStream out(stdout);
    QTextStream err(stderr);
    int soak = 0;
    int idle = 0;
    bool viaPortal = false;
    int holdMs = 150;
    QString listDir;
    int runs = 5;
    for (qsizetype i = 0; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--soak") && i + 1 < args.size())
            soak = args[++i].toInt();
        else if (args[i] == QLatin1String("--list") && i + 1 < args.size())
            listDir = args[++i];
        else if (args[i] == QLatin1String("--runs") && i + 1 < args.size())
            runs = std::max(1, args[++i].toInt());
        else if (args[i] == QLatin1String("--idle") && i + 1 < args.size())
            idle = args[++i].toInt();
        else if (args[i] == QLatin1String("--hold") && i + 1 < args.size())
            holdMs = args[++i].toInt();
        else if (args[i] == QLatin1String("--via-portal"))
            viaPortal = true;
    }
    if (!listDir.isEmpty())
        return runListBench(listDir, runs);
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString name = qEnvironmentVariable("HX_ERABU_BUS", QString::fromLatin1(kBusName));
    if (!bus.interface()->isServiceRegistered(name)) {
        bus.interface()->startService(name);
        QThread::msleep(300);
    }
    const uint pid = bus.interface()->servicePid(name);
    if (!pid) {
        err << "bench: " << name << " is not running\n";
        return 2;
    }
    ShownWaiter waiter;
    bus.connect(name, QStringLiteral("/org/hx/Erabu"), QStringLiteral("org.hx.Erabu1"), QStringLiteral("Shown"), &waiter, SLOT(onShown(double)));

    if (soak > 0)
        out << "round,client_ms,frame_ms,rss_kb,pss_kb\n";
    for (int i = 1; i <= soak; ++i) {
        waiter.got = false;
        QElapsedTimer clock;
        clock.start();
        QString request;
        if (viaPortal) {
            QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
                                                               QStringLiteral("/org/freedesktop/portal/desktop"),
                                                               QStringLiteral("org.freedesktop.portal.FileChooser"),
                                                               QStringLiteral("OpenFile"));
            const QString token = QStringLiteral("erabu_bench_%1").arg(i);
            call << QString() << QStringLiteral("HX-Erabu bench") << QVariantMap{{QStringLiteral("handle_token"), token}};
            const QDBusMessage r = bus.call(call);
            if (r.type() != QDBusMessage::ReplyMessage) {
                err << "bench: portal OpenFile failed: " << r.errorMessage() << "\n";
                return 3;
            }
            request = r.arguments().value(0).value<QDBusObjectPath>().path();
        } else {
            request = QStringLiteral("/org/hx/erabu/bench/r%1").arg(i);
            QDBusMessage call = QDBusMessage::createMethodCall(name, QLatin1String(kObjectPath),
                                                               QStringLiteral("org.freedesktop.impl.portal.FileChooser"),
                                                               QStringLiteral("OpenFile"));
            call << QVariant::fromValue(QDBusObjectPath(request)) << QStringLiteral("hx-erabu-bench") << QString()
                 << QStringLiteral("HX-Erabu bench") << QVariantMap{};
            bus.asyncCall(call, INT_MAX);
        }
        if (!waitFor(waiter, 5000)) {
            err << "bench: round " << i << " never showed\n";
            return 4;
        }
        const double clientMs = clock.nsecsElapsed() / 1e6;
        QEventLoop hold;
        QTimer::singleShot(holdMs, &hold, &QEventLoop::quit);
        hold.exec();
        const QString service = viaPortal ? QStringLiteral("org.freedesktop.portal.Desktop") : name;
        const QString iface = viaPortal ? QStringLiteral("org.freedesktop.portal.Request") : QStringLiteral("org.freedesktop.impl.portal.Request");
        bus.call(QDBusMessage::createMethodCall(service, request, iface, QStringLiteral("Close")));
        QEventLoop settle;
        QTimer::singleShot(100, &settle, &QEventLoop::quit);
        settle.exec();
        out << i << ',' << QString::number(clientMs, 'f', 1) << ',' << QString::number(waiter.ms, 'f', 1) << ','
            << statusKb(pid, "VmRSS:") << ',' << statusKb(pid, "Pss:") << '\n';
        out.flush();
    }
    if (idle > 0) {
        const double before = cpuSeconds(pid);
        QThread::sleep(idle);
        const double after = cpuSeconds(pid);
        out << "idle_seconds," << idle << ",cpu_seconds," << QString::number(after - before, 'f', 3) << ",rss_kb,"
            << statusKb(pid, "VmRSS:") << ",pss_kb," << statusKb(pid, "Pss:") << '\n';
    }
    return 0;
}

} // namespace erabu

#include "Bench.moc"
