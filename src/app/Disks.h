// The system's disks for the sidebar, through UDisks2 on the system bus: its objects read once with
// GetManagedObjects into a UdModel (Arke crates/platform/src/linux/udisks.rs:295 `model_now`) and again when a
// disk comes or goes (InterfacesAdded / InterfacesRemoved, PropertiesChanged), eject as Arke does it (udisks.rs:371),
// and mount / unmount of one file system as Dolphin does on a click (the owner's own feature). Every bus call is
// asynchronous: polkit may ask for a password meanwhile, and the window keeps drawing. With no system bus or no
// UDisks, the model stays empty and nothing is offered
#pragma once

#include "UDisksModel.h"

#include <QObject>

class QDBusPendingCallWatcher;

namespace erabu {

class Disks : public QObject
{
    Q_OBJECT
public:
    explicit Disks(QObject *parent = nullptr);
    const UdModel &model() const { return m_model; }
    void refresh();

    // mounts the file system of the block object `block`; done(mountPoint, error)
    void mount(const QString &block);
    // unmounts the file system mounted at `root`
    void unmount(const QString &root);
    // Arke's eject of the drive the folder at `root` is on
    void eject(const QString &root);

signals:
    void changed();
    void mounted(const QString &block, const QString &mountPoint, const QString &error);
    void unmounted(const QString &root, const QString &error);
    void ejected(const QString &root, bool optical, const QString &error);

private slots:
    void objectsChanged();

private:
    UdModel m_model;
    bool m_reading = false;
    bool m_again = false;
    void runPlan(const QString &root, const UdModel::Plan &plan, int step);
};

// the words for a UDisks error as Arke says them (udisks.rs:320 `eject_error`): in use, or the bus's own message
QString diskError(const QString &dbusName, const QString &message);

} // namespace erabu
