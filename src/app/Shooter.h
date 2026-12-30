// hx-erabu --shot DIR: opens the picker for a set of requests (open list and grid, save with filters and
// choices, folder) and the browse window on a folder, grabs each first settled frame to DIR/<theme>-<NN>-<name>.png and quits
#pragma once

#include <QObject>
#include <QString>

class QQuickWindow;

namespace erabu {

class Picker;

class Shooter : public QObject
{
    Q_OBJECT
public:
    Shooter(Picker *picker, QQuickWindow *window, QString outDir, QString folder, QString theme, QObject *parent = nullptr);
    void start();
    static QString makeFixture(); // a small folder of images, documents and subfolders under the temp dir

signals:
    void finished(int failures);

private:
    void shoot(int i);
    Picker *m_picker;
    QQuickWindow *m_window;
    QString m_out;
    QString m_folder;
    QString m_theme;
    int m_failures = 0;
};

} // namespace erabu
