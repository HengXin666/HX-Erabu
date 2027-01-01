// The file list's components (qml/components/list) each on its own, offscreen: DetailsView over a real FolderModel
// with ListColumns (rows, header, fit, the header's menu choices, groups), StatusBar on a ListStatus, EmptyFolder's
// Arke texts. The components are put in a HxErabu module of their own here, with the C++ types they use.
#include "FolderModel.h"
#include "ListColumns.h"
#include "ListOps.h"
#include "ListStatus.h"

#include <QDir>
#include <QDirIterator>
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

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

bool settle(FolderModel &m)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 10000) {
        QTest::qWait(20);
        if (!m.loading() && m.rowCount() > 0)
            return true;
    }
    return !m.loading();
}

} // namespace

class TstListUi : public QObject
{
    Q_OBJECT
    QTemporaryDir m_mods, m_dir;
    QQmlEngine m_engine;
    FolderModel m_files;
    ListColumns m_columns;

    std::unique_ptr<QObject> make(const QByteArray &body)
    {
        QQmlComponent c(&m_engine);
        c.setData("import QtQuick\nimport HxUi\nimport HxErabu\nWindow { width: 760; height: 420; visible: true\n" + body + "\n}\n",
                  QUrl());
        std::unique_ptr<QObject> win(c.create());
        if (!win)
            qWarning().noquote() << c.errorString();
        return win;
    }

private slots:
    void initTestCase()
    {
        // the module: every component of qml/components/list and ListStyle as its singleton
        QByteArray qmldir = "module HxErabu\n";
        QDirIterator it(QStringLiteral(ERABU_LIST_QML_DIR), {QStringLiteral("*.qml")});
        while (it.hasNext()) {
            const QFileInfo f(it.next());
            QVERIFY(QFile::copy(f.filePath(), m_mods.filePath(QStringLiteral("HxErabu/") + f.fileName())) ||
                    (QDir().mkpath(m_mods.filePath(QStringLiteral("HxErabu"))) &&
                     QFile::copy(f.filePath(), m_mods.filePath(QStringLiteral("HxErabu/") + f.fileName()))));
            const QByteArray type = f.completeBaseName().toUtf8();
            qmldir += (type == "ListStyle" ? "singleton " : "") + type + " 1.0 " + f.fileName().toUtf8() + "\n";
        }
        write(m_mods.filePath(QStringLiteral("HxErabu/qmldir")), qmldir);
        qmlRegisterSingletonType<ListOps>("HxErabu", 1, 0, "ListOps", [](QQmlEngine *, QJSEngine *) -> QObject * { return new ListOps; });
        qmlRegisterType<ListStatus>("HxErabu", 1, 0, "ListStatus");
        m_engine.addImportPath(m_mods.path());

        write(m_dir.filePath(QStringLiteral("alpha.txt")), QByteArray(431, 'a'));
        write(m_dir.filePath(QStringLiteral("beta.png")), QByteArray(2048, 'b'));
        write(m_dir.filePath(QStringLiteral("sub/inner")), QByteArray(10, 'c'));
        m_files.setFolder(m_dir.path());
        QVERIFY(settle(m_files));
        QCOMPARE(m_files.rowCount(), 3);
        m_engine.rootContext()->setContextProperty(QStringLiteral("files"), &m_files);
        m_engine.rootContext()->setContextProperty(QStringLiteral("cols"), &m_columns);
    }

    void detailsView()
    {
        auto win = make(R"(
            DetailsView { id: v; objectName: "view"; anchors.fill: parent; model: files; columnSet: cols
                          sortKey: "name"; ascending: true; iconRole: "noIcon" })");
        QVERIFY(win);
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(win.get())));
        auto *view = win->findChild<QQuickItem *>(QStringLiteral("view"));
        QVERIFY(view);
        QTRY_COMPARE(view->property("count").toInt(), 3);
        QCOMPARE(view->property("columns").toList().size(), 3); // 修改日期, 类型, 大小
        QVERIFY(view->property("nameWidth").toReal() >= 240);

        // the header menu's choices act on the columns
        QVERIFY(QMetaObject::invokeMethod(view, "runMenu", Q_ARG(QVariant, QStringLiteral("col:extension"))));
        QTRY_COMPARE(view->property("columns").toList().size(), 4);
        QVERIFY(QMetaObject::invokeMethod(view, "runMenu", Q_ARG(QVariant, QStringLiteral("col:extension"))));
        QTRY_COMPARE(view->property("columns").toList().size(), 3);
        QVERIFY(QMetaObject::invokeMethod(view, "openHeaderMenu", Q_ARG(QVariant, 40), Q_ARG(QVariant, 10), Q_ARG(QVariant, QStringLiteral("size"))));
        QVERIFY(QMetaObject::invokeMethod(view, "openGroupMenu", Q_ARG(QVariant, 40), Q_ARG(QVariant, 10)));

        // fitting the columns measures the rows on screen and saves widths
        QSignalSpy edited(&m_columns, &ListColumns::edited);
        QVariant fitted;
        QVERIFY(QMetaObject::invokeMethod(view, "fitAll", Q_RETURN_ARG(QVariant, fitted)));
        QVERIFY(fitted.toBool());
        QVERIFY(m_columns.nameWidth() > 0);

        // group by the sort asks the host; selecting works as DetailList's
        QSignalSpy group(view, SIGNAL(groupByRequested(bool)));
        QVERIFY(QMetaObject::invokeMethod(view, "runMenu", Q_ARG(QVariant, QStringLiteral("group:sort"))));
        QCOMPARE(group.count(), 1);
        QCOMPARE(group.first().first().toBool(), true);
        QVERIFY(QMetaObject::invokeMethod(view, "selectAll"));
        QCOMPARE(view->property("selectionCount").toInt(), 3);
        m_columns.fromJson({});
    }

    void iconAndFlowViews()
    {
        auto win = make(R"(
            Row { anchors.fill: parent
                IconView { objectName: "icons"; width: 380; height: parent.height; model: files; titleRole: "name"; sourceRole: "noIcon"; cellSize: 96 }
                FlowView { objectName: "flow"; width: 380; height: parent.height; model: files; iconRole: "noIcon" }
            })");
        QVERIFY(win);
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(win.get())));
        for (const char *name : {"icons", "flow"}) {
            auto *view = win->findChild<QQuickItem *>(QLatin1String(name));
            QVERIFY(view);
            QTRY_COMPARE(view->property("count").toInt(), 3);
            QVariant hits;
            QVERIFY(QMetaObject::invokeMethod(view, "hitsIn", Q_RETURN_ARG(QVariant, hits), Q_ARG(QVariant, 0.0), Q_ARG(QVariant, 0.0),
                                              Q_ARG(QVariant, 1000.0), Q_ARG(QVariant, 1000.0)));
            QCOMPARE(hits.toList().size(), 3);
            QVERIFY(QMetaObject::invokeMethod(view, "selectAll"));
            QCOMPARE(view->property("selectionCount").toInt(), 3);
        }
    }

    void statusBarAndEmpty()
    {
        auto win = make(R"(
            Column { anchors.fill: parent
                StatusBar { objectName: "bar"; width: parent.width; status: ListStatus { objectName: "status"; model: files; rows: [0] } }
                EmptyFolder { objectName: "empty" }
                EmptyFolder { objectName: "error"; title: "没有权限"; fillable: false }
            })");
        QVERIFY(win);
        auto *status = win->findChild<QObject *>(QStringLiteral("status"));
        QVERIFY(status);
        QTRY_VERIFY(status->property("info").toString().startsWith(QStringLiteral("3 个项目")));
        QVERIFY(status->property("selection").toString().startsWith(QStringLiteral("已选择 1 个")));
        QCOMPARE(win->findChild<QQuickItem *>(QStringLiteral("statusInfo"))->property("text").toString(),
                 status->property("info").toString());

        auto text = [&](const char *box, const char *part) {
            return win->findChild<QQuickItem *>(QLatin1String(box))->findChild<QQuickItem *>(QLatin1String(part))->property("text").toString();
        };
        QCOMPARE(text("empty", "emptyTitle"), QStringLiteral("此文件夹为空"));
        QCOMPARE(text("empty", "emptyHint"), QStringLiteral("将文件拖到这里，或按 Ctrl+Shift+N 新建文件夹"));
        QCOMPARE(text("error", "emptyHint"), QString());
    }
};

QTEST_MAIN(TstListUi)
#include "tst_listui.moc"
