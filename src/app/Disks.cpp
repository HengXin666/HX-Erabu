#include "Disks.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace erabu {

namespace {

const QString service = QStringLiteral("org.freedesktop.UDisks2");
const QString root = QStringLiteral("/org/freedesktop/UDisks2");
const QString blockIface = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString driveIface = QStringLiteral("org.freedesktop.UDisks2.Drive");
const QString fsIface = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
const QString cryptIface = QStringLiteral("org.freedesktop.UDisks2.Encrypted");
const QString tableIface = QStringLiteral("org.freedesktop.UDisks2.PartitionTable");

using Props = QVariantMap;
using Interfaces = QMap<QString, Props>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

QString tr(const char *text)
{
    return QCoreApplication::translate("erabu::Places", text);
}

QString objectOf(const Props &p, const char *name)
{
    const QString o = qvariant_cast<QDBusObjectPath>(p.value(QLatin1String(name))).path();
    return o == QLatin1String("/") ? QString() : o;
}

// an `ay` holding a NUL-ended path
QString bytesText(const QVariant &v)
{
    QByteArray b;
    if (v.metaType() == QMetaType::fromType<QDBusArgument>())
        v.value<QDBusArgument>() >> b;
    else
        b = v.toByteArray();
    const qsizetype nul = b.indexOf('\0');
    return QFile::decodeName(nul >= 0 ? b.left(nul) : b);
}

QStringList mountPoints(const Props &fs)
{
    QStringList out;
    const QVariant v = fs.value(QStringLiteral("MountPoints"));
    if (v.metaType() != QMetaType::fromType<QDBusArgument>())
        return out;
    const QDBusArgument arg = v.value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        QByteArray b;
        arg >> b;
        const qsizetype nul = b.indexOf('\0');
        const QString p = QFile::decodeName(nul >= 0 ? b.left(nul) : b);
        if (!p.isEmpty())
            out.append(p);
    }
    arg.endArray();
    return out;
}

UdModel modelOf(const Objects &objects)
{
    UdModel m;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const Interfaces &ifs = it.value();
        if (ifs.contains(driveIface)) {
            const Props &p = ifs.value(driveIface);
            UdDrive d;
            d.path = it.key().path();
            d.id = p.value(QStringLiteral("Id")).toString();
            d.ejectable = p.value(QStringLiteral("Ejectable")).toBool();
            d.canPowerOff = p.value(QStringLiteral("CanPowerOff")).toBool();
            d.optical = p.value(QStringLiteral("Optical")).toBool();
            for (const QString &c : p.value(QStringLiteral("MediaCompatibility")).toStringList())
                d.optical = d.optical || c.startsWith(QLatin1String("optical_"));
            d.removable = p.value(QStringLiteral("MediaRemovable")).toBool() || p.value(QStringLiteral("Removable")).toBool();
            m.drives.append(d);
        }
        if (ifs.contains(blockIface)) {
            const Props &p = ifs.value(blockIface);
            UdBlock b;
            b.path = it.key().path();
            b.device = bytesText(p.value(QStringLiteral("PreferredDevice")));
            if (b.device.isEmpty())
                b.device = bytesText(p.value(QStringLiteral("Device")));
            b.drive = objectOf(p, "Drive");
            b.backing = objectOf(p, "CryptoBackingDevice");
            b.label = p.value(QStringLiteral("IdLabel")).toString();
            b.uuid = p.value(QStringLiteral("IdUUID")).toString();
            b.fsType = p.value(QStringLiteral("IdType")).toString();
            b.usage = p.value(QStringLiteral("IdUsage")).toString();
            b.hintName = p.value(QStringLiteral("HintName")).toString();
            b.hintIgnore = p.value(QStringLiteral("HintIgnore")).toBool();
            b.hintSystem = p.value(QStringLiteral("HintSystem")).toBool();
            b.size = p.value(QStringLiteral("Size")).toLongLong();
            b.hasFilesystem = ifs.contains(fsIface);
            if (b.hasFilesystem)
                b.mounts = mountPoints(ifs.value(fsIface));
            b.encrypted = ifs.contains(cryptIface);
            b.partitionTable = ifs.contains(tableIface);
            m.blocks.append(b);
        }
    }
    return m;
}

// the programs of this user that have something open or run under `point` (Arke udisks.rs:341 `busy_by`, through
// open_files::holders): their names from /proc/<pid>/comm
QStringList holders(const QString &point)
{
    QStringList names;
    const auto inside = [&](const QString &target) {
        return target == point || target.startsWith(point + QLatin1Char('/'));
    };
    const QDir proc(QStringLiteral("/proc"));
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        pid.toInt(&number);
        if (!number || pid.toLongLong() == QCoreApplication::applicationPid())
            continue;
        const QString dir = QStringLiteral("/proc/") + pid;
        bool holds = inside(QFileInfo(dir + QStringLiteral("/cwd")).symLinkTarget());
        if (!holds) {
            const QDir fds(dir + QStringLiteral("/fd"));
            for (const QFileInfo &fd : fds.entryInfoList(QDir::System | QDir::NoDotAndDotDot))
                if (inside(fd.symLinkTarget())) {
                    holds = true;
                    break;
                }
        }
        if (!holds)
            continue;
        QFile comm(dir + QStringLiteral("/comm"));
        if (comm.open(QIODevice::ReadOnly)) {
            const QString name = QString::fromUtf8(comm.readAll()).trimmed();
            if (!name.isEmpty() && !names.contains(name))
                names.append(name);
        }
    }
    return names;
}

QDBusMessage methodCall(const QString &path, const QString &iface, const QString &method, bool withOptions = true)
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, iface, method);
    if (withOptions)
        m << QVariantMap();
    return m;
}

} // namespace

QString diskError(const QString &dbusName, const QString &message)
{
    if (dbusName == QLatin1String("org.freedesktop.UDisks2.Error.DeviceBusy"))
        return tr("设备正在使用中，请关闭正在使用它的程序后重试");
    if (dbusName == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")
        || dbusName == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner"))
        return tr("找不到此驱动器对应的设备");
    return message.isEmpty() ? dbusName : message;
}

Disks::Disks(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<Props>();
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return;
    // a disk plugged in or out, a file system mounted or not: read again (event-only, nothing while idle)
    bus.connect(service, root, QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"), this,
                SLOT(objectsChanged()));
    bus.connect(service, root, QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"), this,
                SLOT(objectsChanged()));
    bus.connect(service, QString(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                SLOT(objectsChanged()));
    refresh();
}

void Disks::objectsChanged()
{
    refresh();
}

void Disks::refresh()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return;
    if (m_reading) {
        m_again = true;
        return;
    }
    m_reading = true;
    const QDBusMessage call = QDBusMessage::createMethodCall(service, root, QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                             QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_reading = false;
        const QDBusPendingReply<Objects> reply = *w;
        if (!reply.isError()) {
            m_model = modelOf(reply.value());
            emit changed();
        }
        if (m_again) {
            m_again = false;
            refresh();
        }
    });
}

void Disks::mount(const QString &block)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(methodCall(block, fsIface, QStringLiteral("Mount")), 600000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, block](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> reply = *w;
        if (reply.isError())
            emit mounted(block, QString(), diskError(reply.error().name(), reply.error().message()));
        else
            emit mounted(block, reply.value(), QString());
        refresh();
    });
}

void Disks::unmount(const QString &point)
{
    const UdBlock *b = m_model.blockAt(point);
    if (!b) {
        emit unmounted(point, tr("找不到此驱动器对应的设备"));
        return;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(methodCall(b->path, fsIface, QStringLiteral("Unmount")), 600000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, point](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<> reply = *w;
        QString error;
        if (reply.isError()) {
            error = diskError(reply.error().name(), reply.error().message());
            if (reply.error().name() == QLatin1String("org.freedesktop.UDisks2.Error.DeviceBusy")) {
                const QStringList by = holders(point);
                if (!by.isEmpty())
                    error = tr("“%1”正在使用它").arg(by.join(QStringLiteral(", ")));
            }
        }
        emit unmounted(point, error);
        refresh();
    });
}

void Disks::eject(const QString &point)
{
    const UdModel::Plan plan = m_model.plan(point);
    if (!plan.error.isEmpty()) {
        emit ejected(point, false,
                     plan.error == QLatin1String("notFound") ? tr("找不到此驱动器对应的设备") : tr("只能弹出驱动器"));
        return;
    }
    runPlan(point, plan, 0);
}

// the plan's calls one after another: unmount each file system (one already unmounted is what was asked for), lock
// each unlocked volume, then eject or power off the drive (udisks.rs:371-402)
void Disks::runPlan(const QString &point, const UdModel::Plan &plan, int step)
{
    const UdDrive *drive = nullptr;
    for (const UdDrive &d : m_model.drives)
        if (d.path == plan.drive)
            drive = &d;
    const bool optical = drive && drive->optical;
    const int unmounts = int(plan.unmount.size());
    const int locks = int(plan.lock.size());
    QDBusMessage call;
    if (step < unmounts)
        call = methodCall(plan.unmount[step], fsIface, QStringLiteral("Unmount"));
    else if (step < unmounts + locks)
        call = methodCall(plan.lock[step - unmounts], cryptIface, QStringLiteral("Lock"));
    else if (step == unmounts + locks && plan.action != UdModel::Plan::Nothing)
        call = methodCall(plan.drive, driveIface, plan.action == UdModel::Plan::PowerOff ? QStringLiteral("PowerOff") : QStringLiteral("Eject"));
    else {
        emit ejected(point, optical, QString());
        refresh();
        return;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call, 600000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, point, plan, step, unmounts, optical](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<> reply = *w;
        if (reply.isError() && !(step < unmounts && reply.error().name() == QLatin1String("org.freedesktop.UDisks2.Error.NotMounted"))) {
            QString error = diskError(reply.error().name(), reply.error().message());
            if (step < unmounts && reply.error().name() == QLatin1String("org.freedesktop.UDisks2.Error.DeviceBusy")) {
                QStringList by;
                for (const UdBlock &b : m_model.blocks)
                    if (b.path == plan.unmount[step])
                        for (const QString &m : b.mounts)
                            by += holders(m);
                by.removeDuplicates();
                if (!by.isEmpty())
                    error = tr("“%1”正在使用它").arg(by.join(QStringLiteral(", ")));
            }
            emit ejected(point, optical, error);
            refresh();
            return;
        }
        runPlan(point, plan, step + 1);
    });
}

} // namespace erabu
