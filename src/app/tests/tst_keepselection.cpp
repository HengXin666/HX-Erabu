// KeepSelection.qml on a real DetailList over a FolderModel: the selected files and the current file stay selected
// when their rows move (a sort switch, a file added or removed on disk)
#include "FolderModel.h"

#include <HxUi/HxUi.h>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

void touch(const QString &path, qsizetype size)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray(size, 'x'));
}

bool settle(FolderModel &m)
{
    if (m.isSettled())
        return true;
    QSignalSpy s(&m, &FolderModel::settled);
    return s.wait(5000);
}

} // namespace

class TstKeepSelection : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    FolderModel m_model;
    QQmlEngine m_engine;
    QScopedPointer<QObject> m_win;
    QQuickItem *m_list = nullptr;

    QStringList selectedNames() const
    {
        return m_model.namesOf(m_list->property("selection").toList());
    }
    QString currentName() const
    {
        const QStringList n = m_model.namesOf({m_list->property("currentIndex")});
        return n.isEmpty() ? QString() : n.first();
    }
    void select(const QString &name, Qt::KeyboardModifiers mods)
    {
        QVERIFY(QMetaObject::invokeMethod(m_list, "select", Q_ARG(QVariant, m_model.indexOfName(name)),
                                          Q_ARG(QVariant, int(mods))));
    }

private slots:
    void initTestCase()
    {
        // f01 is the biggest: by size the order is the reverse of by name
        for (int i = 1; i <= 40; ++i)
            touch(m_dir.filePath(QStringLiteral("f%1").arg(i, 2, 10, QLatin1Char('0'))), 1000 - i);
        m_model.setFolder(m_dir.path());
        QVERIFY(settle(m_model));
        m_engine.rootContext()->setContextProperty(QStringLiteral("files"), &m_model);
        QQmlComponent c(&m_engine);
        c.setData(R"(
            import QtQuick
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR)).toString().toUtf8() + R"("
            Window {
                width: 500; height: 400; visible: true
                DetailList { id: list; objectName: "list"; anchors.fill: parent; model: files; titleRole: "name"; iconRole: "noIcon" }
                KeepSelection { objectName: "keep"; view: list; model: files }
            })",
                  QUrl());
        m_win.reset(c.create());
        QVERIFY2(m_win, qPrintable(c.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(m_win.get())));
        m_list = m_win->findChild<QQuickItem *>(QStringLiteral("list"));
        QVERIFY(m_list);
        QCOMPARE(m_list->property("count").toInt(), 40);
    }

    void followsASortSwitch()
    {
        select(QStringLiteral("f03"), Qt::NoModifier);
        select(QStringLiteral("f07"), Qt::ControlModifier);
        select(QStringLiteral("f05"), Qt::ControlModifier); // current
        const QStringList chosen{QStringLiteral("f03"), QStringLiteral("f05"), QStringLiteral("f07")};
        QCOMPARE(selectedNames(), chosen);
        QCOMPARE(currentName(), QStringLiteral("f05"));
        const int rowBefore = m_model.indexOfName(QStringLiteral("f05"));

        m_model.sortBy(QStringLiteral("size"), true);
        QVERIFY(settle(m_model));
        QVERIFY(m_model.indexOfName(QStringLiteral("f05")) != rowBefore); // the rows did move
        QStringList now = selectedNames();
        now.sort();
        QCOMPARE(now, chosen);
        QCOMPARE(currentName(), QStringLiteral("f05"));
        QCOMPARE(m_list->property("currentIndex").toInt(), m_model.indexOfName(QStringLiteral("f05")));
        QCOMPARE(m_win->findChild<QObject *>(QStringLiteral("keep"))->property("moving").toBool(), false);
    }

    void followsTheDisk()
    {
        // by size ascending a new empty file lands on row 0, above everything selected
        touch(m_dir.filePath(QStringLiteral("new")), 0);
        QTRY_COMPARE_WITH_TIMEOUT(m_model.rowCount(), 41, 5000);
        QCOMPARE(m_model.indexOfName(QStringLiteral("new")), 0);
        QStringList now = selectedNames();
        now.sort();
        QCOMPARE(now, (QStringList{QStringLiteral("f03"), QStringLiteral("f05"), QStringLiteral("f07")}));
        QCOMPARE(currentName(), QStringLiteral("f05"));

        QVERIFY(QFile::remove(m_dir.filePath(QStringLiteral("f07"))));
        QTRY_COMPARE_WITH_TIMEOUT(m_model.rowCount(), 40, 5000);
        now = selectedNames();
        now.sort();
        QCOMPARE(now, (QStringList{QStringLiteral("f03"), QStringLiteral("f05")}));
        QCOMPARE(currentName(), QStringLiteral("f05"));
    }

    void selectAllStaysAll()
    {
        QVERIFY(QMetaObject::invokeMethod(m_list, "selectAll"));
        QCOMPARE(m_list->property("selectionCount").toInt(), 40);
        m_model.sortBy(QStringLiteral("name"), false);
        QVERIFY(settle(m_model));
        QCOMPARE(m_list->property("selectionCount").toInt(), 40);
    }

    // thousands of files selected, then a sort switch: the names go back in one pass (a select() per row re-sorted
    // the whole selection each time: quadratic)
    void manySelectedFollowASortSwitch()
    {
        QTemporaryDir dir;
        const int n = 10000;
        for (int i = 0; i < n; ++i)
            touch(QDir(dir.path()).filePath(QStringLiteral("g%1").arg(i, 5, 10, QLatin1Char('0'))), (i * 7919) % 1009);
        FolderModel model;
        model.setFolder(dir.path());
        QVERIFY(settle(model));
        QCOMPARE(model.rowCount(), n);
        m_engine.rootContext()->setContextProperty(QStringLiteral("many"), &model);
        QQmlComponent c(&m_engine);
        c.setData(R"(
            import QtQuick
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR)).toString().toUtf8() + R"("
            Window {
                width: 500; height: 400; visible: true
                DetailList { id: list; objectName: "list"; anchors.fill: parent; model: many; titleRole: "name"; iconRole: "noIcon" }
                KeepSelection { view: list; model: many }
            })",
                  QUrl());
        QScopedPointer<QObject> win(c.create());
        QVERIFY2(win, qPrintable(c.errorString()));
        QQuickItem *list = win->findChild<QQuickItem *>(QStringLiteral("list"));
        QVERIFY(list);
        QVariantList half;
        for (int i = 0; i < n; i += 2)
            half << i;
        QVERIFY(QMetaObject::invokeMethod(list, "setSelection", Q_ARG(QVariant, QVariant(half))));
        QStringList chosen = model.namesOf(list->property("selection").toList());
        QCOMPARE(chosen.size(), n / 2);
        chosen.sort();

        QElapsedTimer t;
        t.start();
        model.sortBy(QStringLiteral("size"), true);
        QVERIFY(settle(model)); // the selection is put back in the same update, before settled()
        const qint64 ms = t.elapsed();
        QStringList now = model.namesOf(list->property("selection").toList());
        now.sort();
        QCOMPARE(now, chosen);
        qInfo("sort switch with %d of %d rows selected: %lld ms", int(chosen.size()), n, ms);
        QVERIFY2(ms < 3000, qPrintable(QStringLiteral("%1 ms").arg(ms)));
    }

    void cleanupTestCase()
    {
        m_win.reset();
    }
};

QTEST_MAIN(TstKeepSelection)
#include "tst_keepselection.moc"
