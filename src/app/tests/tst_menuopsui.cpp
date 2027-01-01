// The menu and operation components alone, offscreen (qml/components/menu, qml/components/ops): each loads with the
// real controller it is given (FileActions' ConflictResolver, TrashBin, jobs), the conflict dialog opens on a question
// and its keys answer it, the delete / rename questions send what they say, the context menu splits off its icon row
#include "FileActions.h"

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace erabu;

namespace {

QByteArray imports()
{
    const QByteArray dir = QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR)).toString().toUtf8();
    return "import QtQuick\nimport QtQuick.Controls.Basic as B\nimport HxUi\nimport \"" + dir + "/components/menu\"\nimport \"" + dir
         + "/components/ops\"\n";
}

} // namespace

class TstMenuOpsUi : public QObject
{
    Q_OBJECT
    QQmlEngine m_engine;
    FileActions *m_actions = nullptr;

    std::unique_ptr<QObject> make(const QByteArray &body)
    {
        QQmlComponent c(&m_engine);
        c.setData(imports() + "B.ApplicationWindow { id: root; width: 800; height: 600; visible: true\n" + body + "\n}", QUrl());
        std::unique_ptr<QObject> win(c.create());
        if (!win)
            qWarning() << c.errorString();
        return win;
    }

private slots:
    void initTestCase()
    {
        m_actions = new FileActions(this);
        m_engine.rootContext()->setContextProperty(QStringLiteral("fa"), m_actions);
    }

    void everyComponentLoads()
    {
        for (const char *type : {"FileContextMenu {}", "DropMenu {}", "DeleteConfirm {}", "RenameConfirm {}",
                                 "ConflictDialog { resolver: fa.conflicts }", "TaskCenter { actions: fa }",
                                 "TrashPage { anchors.fill: parent; bin: fa.trashBin }"}) {
            auto win = make(QByteArray(type));
            QVERIFY2(win, type);
        }
    }

    void conflictDialogAnswersByKeys()
    {
        auto win = make("ConflictDialog { objectName: \"dlg\"; resolver: fa.conflicts }");
        QVERIFY(win);
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(win.get())));
        QObject *dlg = win->findChild<QObject *>(QStringLiteral("dlg"));
        QVERIFY(dlg);
        ConflictResolver *r = m_actions->conflicts();
        QSignalSpy answered(r, &ConflictResolver::answered);
        Conflict c;
        c.source = QStringLiteral("/s/a.txt");
        c.target = QStringLiteral("/d/a.txt");
        c.rel = QStringLiteral("a.txt");
        r->ask(42, QStringLiteral("/d"), {c});
        QTRY_VERIFY(dlg->property("opened").toBool());
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QTest::keyClick(window, Qt::Key_2); // 替换
        QCOMPARE(r->data(r->index(0), ConflictResolver::ChoiceRole).toInt(), int(ConflictResolver::Replace));
        QTest::keyClick(window, Qt::Key_Return); // 继续
        QTRY_COMPARE(answered.size(), 1);
        QVERIFY(answered.at(0).at(1).toBool());
        using Decisions = QHash<QString, ConflictChoice>;
        const Decisions decided = answered.at(0).at(2).value<Decisions>();
        QVERIFY(decided.value(QStringLiteral("/d/a.txt")) == ConflictChoice::Overwrite);
    }

    void deleteAndRenameQuestions()
    {
        auto win = make("property var sent: []\n"
                        "DeleteConfirm { objectName: \"del\"; onRecycleRequested: p => root.sent = [\"recycle\"].concat(p) }\n"
                        "RenameConfirm { objectName: \"ren\"; onAgreed: (p, n) => root.sent = [\"agreed\", p, n];"
                        " onMergeRequested: (p, n) => root.sent = [\"merge\", p, n] }");
        QVERIFY(win);
        QObject *del = win->findChild<QObject *>(QStringLiteral("del"));
        QObject *ren = win->findChild<QObject *>(QStringLiteral("ren"));
        QVERIFY(del && ren);
        QVERIFY(QMetaObject::invokeMethod(del, "ask", Q_ARG(QVariant, QStringLiteral("recycle")), Q_ARG(QVariant, QStringList{QStringLiteral("/x/a.txt")})));
        QCOMPARE(del->property("title").toString(), QStringLiteral("移到回收站？"));
        QCOMPARE(del->property("text").toString(), QStringLiteral("“a.txt”将移到回收站。"));
        QVERIFY(QMetaObject::invokeMethod(del, "accepted"));
        QCOMPARE(win->property("sent").toStringList(), (QStringList{QStringLiteral("recycle"), QStringLiteral("/x/a.txt")}));
        QVERIFY(QMetaObject::invokeMethod(ren, "ask", Q_ARG(QVariant, QStringLiteral("ext")), Q_ARG(QVariant, QStringLiteral("/x/a.txt")),
                                          Q_ARG(QVariant, QStringLiteral("a.md")), Q_ARG(QVariant, QVariant())));
        QCOMPARE(ren->property("title").toString(), QStringLiteral("要更改扩展名吗？"));
        QVERIFY(QMetaObject::invokeMethod(ren, "accepted"));
        QCOMPARE(win->property("sent").toStringList(), (QStringList{QStringLiteral("agreed"), QStringLiteral("/x/a.txt"), QStringLiteral("a.md")}));
        QVERIFY(QMetaObject::invokeMethod(ren, "ask", Q_ARG(QVariant, QStringLiteral("merge")), Q_ARG(QVariant, QStringLiteral("/x/b")),
                                          Q_ARG(QVariant, QStringLiteral("c")), Q_ARG(QVariant, QVariant())));
        QCOMPARE(ren->property("confirmText").toString(), QStringLiteral("合并"));
        QVERIFY(QMetaObject::invokeMethod(ren, "accepted"));
        QCOMPARE(win->property("sent").toStringList().constFirst(), QStringLiteral("merge"));
    }

    // saying no, or a name the system refused: the box is back on the row, holding what was typed (rename.rs RenameAgain)
    void renameBoxComesBackWithTheText()
    {
        auto win = make("ListModel { id: rows; ListElement { name: \"a.txt\" } ListElement { name: \"b.txt\" } }\n"
                        "DetailList { objectName: \"list\"; anchors.fill: parent; model: rows; titleRole: \"name\" }\n"
                        "RenameConfirm { objectName: \"ren\" }");
        QVERIFY(win);
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(win.get())));
        QObject *list = win->findChild<QObject *>(QStringLiteral("list"));
        QObject *ren = win->findChild<QObject *>(QStringLiteral("ren"));
        QVERIFY(list && ren);
        QVERIFY(QMetaObject::invokeMethod(list, "select", Q_ARG(QVariant, 1), Q_ARG(QVariant, 0)));
        QVariant ok;
        QVERIFY(QMetaObject::invokeMethod(ren, "reopen", Q_RETURN_ARG(QVariant, ok), Q_ARG(QVariant, QVariant::fromValue(list)),
                                          Q_ARG(QVariant, 1), Q_ARG(QVariant, QStringLiteral("c/d.txt"))));
        QVERIFY(ok.toBool());
        QCOMPARE(list->property("renameIndex").toInt(), 1);
        QQuickItem *input = nullptr;
        for (QQuickItem *i : win->findChildren<QQuickItem *>()) {
            if (i->inherits("QQuickTextInput") && i->property("text").toString() == QStringLiteral("c/d.txt"))
                input = i;
        }
        QVERIFY(input);
        // the user went on to another item: the box stays shut
        list->setProperty("renameIndex", -1);
        QVERIFY(QMetaObject::invokeMethod(list, "select", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0)));
        QVERIFY(QMetaObject::invokeMethod(ren, "reopen", Q_RETURN_ARG(QVariant, ok), Q_ARG(QVariant, QVariant::fromValue(list)),
                                          Q_ARG(QVariant, 1), Q_ARG(QVariant, QStringLiteral("x.txt"))));
        QVERIFY(!ok.toBool());
        QCOMPARE(list->property("renameIndex").toInt(), -1);
    }

    // access keys reach into submenus (menu/keys.rs:225-259): the submenu's letter opens it on its first row, a
    // letter there runs its row
    void accessKeysOpenAndRunSubmenus()
    {
        auto win = make("property var ran: []\n"
                        "FileContextMenu { objectName: \"menu\"; accessHit: (p, l, r, s) => fa.accessHit(p, l, r, s);"
                        " onRun: (id, shift) => root.ran = root.ran.concat([id]) }");
        QVERIFY(win);
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *menu = win->findChild<QObject *>(QStringLiteral("menu"));
        QVERIFY(menu);
        QTemporaryDir d;
        menu->setProperty("entries", m_actions->menu({{QStringLiteral("folder"), d.path()}, {QStringLiteral("paths"), QStringList{}}}));
        QString sortKey, descKey, descId;
        for (const QVariant &v : menu->property("model").toList()) {
            const QVariantMap e = v.toMap();
            if (e.value(QStringLiteral("id")).toString() != QLatin1String("sortBy"))
                continue;
            sortKey = e.value(QStringLiteral("access")).toString();
            for (const QVariant &c : e.value(QStringLiteral("children")).toList()) {
                if (c.toMap().value(QStringLiteral("id")).toString() == QLatin1String("sortBy/descending")) {
                    descKey = c.toMap().value(QStringLiteral("access")).toString();
                    descId = c.toMap().value(QStringLiteral("id")).toString();
                }
            }
        }
        QVERIFY2(!sortKey.isEmpty() && !descKey.isEmpty(), "排序方式 and 递减 have access keys");
        QVERIFY(QMetaObject::invokeMethod(menu, "popup"));
        QTRY_VERIFY(menu->property("opened").toBool());
        QTest::qWait(50); // the submenus get their keys after the model (Qt.callLater)
        QTest::keyClick(window, sortKey.at(0).toLatin1());
        QVariant open;
        QTRY_VERIFY((QMetaObject::invokeMethod(menu, "openSubmenu", Q_RETURN_ARG(QVariant, open)), !open.isNull()));
        QTest::keyClick(window, descKey.at(0).toLatin1());
        QTRY_COMPARE(win->property("ran").toStringList(), QStringList{descId});
    }

    void contextMenuSplitsTheIconRow()
    {
        auto win = make("FileContextMenu { objectName: \"menu\" }");
        QVERIFY(win);
        QObject *menu = win->findChild<QObject *>(QStringLiteral("menu"));
        QVERIFY(menu);
        QTemporaryDir d;
        QFile f(d.filePath(QStringLiteral("a.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        const QVariantList entries = m_actions->menu({{QStringLiteral("folder"), d.path()}, {QStringLiteral("paths"), QStringList{f.fileName()}}});
        menu->setProperty("entries", entries);
        const QVariantList model = menu->property("model").toList();
        QVERIFY(!model.isEmpty());
        for (const QVariant &e : model)
            QVERIFY(!e.toMap().value(QStringLiteral("actions")).toBool());
        QVERIFY(menu->property("iconRow").toMap().value(QStringLiteral("actions")).toBool());
    }
};

QTEST_MAIN(TstMenuOpsUi)
#include "tst_menuopsui.moc"
