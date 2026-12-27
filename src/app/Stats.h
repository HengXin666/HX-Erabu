// org.hx.Erabu1 at /org/hx/Erabu: a Shown(ms) signal per opened dialog for benches, and with --test-hooks
// TestAccept(paths) / TestState() so a test can finish a dialog without input, and TestHang() which blocks the
// event loop for good after replying (watchdog tests)
#pragma once

#include <QDBusContext>
#include <QObject>
#include <QStringList>

namespace erabu {

class Picker;

class Stats : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hx.Erabu1")
public:
    Stats(Picker *picker, bool testHooks, QObject *parent = nullptr);

public slots:
    double LastOpenMs() const;
    QString TestAccept(const QStringList &paths, const QString &name);
    QString TestState() const;
    void TestHang();

signals:
    void Shown(double ms);

private:
    Picker *m_picker;
    bool m_hooks;
};

} // namespace erabu
