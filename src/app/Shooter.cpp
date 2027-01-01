#include "Shooter.h"

#include "Picker.h"
#include "Prefs.h"

#include <QCoreApplication>
#include <QDir>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTimer>

namespace erabu {

namespace {

struct Shot
{
    const char *name;
    PickMode mode;
    const char *view;
    bool directory;
    bool preview;
    bool browse = false; // the standalone window (Picker::browse) instead of a portal request
    const char *ui = nullptr; // Main.shotUi(ui) before the grab: "menu", "menuEmpty", "rename", "commands", "home", "settings", "palette" or "welcome"
    // a view key pressed before the grab (Ctrl+Shift+<digit>, as Arke binds the views) and the icon size it must give
    int viewKey = 0;
    int expectIcon = 0;
    bool split = false; // two tabs and two sides (PanesController::newTab, toggleSplit) before the grab
    bool tabs = false;  // three more tabs on the fixture's folders, one pinned (one side)
    // the window's size for the grab (0: as it is); the wide shots match Arke's hero picture (.github/assets/hero.webp,
    // its window about 1440 x 940)
    int width = 0;
    int height = 0;
    bool noFolder = false; // the window opened with no folder (hx-erabu alone): the first tab is the home folder (#69)
};

const Shot kShots[] = {
    {"open-list", PickMode::Open, "list", false, false},
    {"open-grid", PickMode::Open, "grid", false, false},
    {"open-preview", PickMode::Open, "list", false, true},
    {"save", PickMode::Save, "list", false, false},
    {"folder", PickMode::Open, "list", true, false},
    // #69: no folder given and no session to restore (the first browse shot: none saved yet): the home folder, not the Home page
    {"browse-start", PickMode::Open, "list", false, false, true, "start", 0, 0, false, false, 0, 0, true},
    {"browse", PickMode::Open, "list", false, false, true},
    {"browse-menu", PickMode::Open, "list", false, false, true, "menu"},
    {"browse-menu-empty", PickMode::Open, "list", false, false, true, "menuEmpty"},
    {"browse-rename", PickMode::Open, "list", false, false, true, "rename"},
    {"browse-commands", PickMode::Open, "list", false, false, true, "commands"},
    {"browse-icons-xl", PickMode::Open, "list", false, false, true, nullptr, Qt::Key_1, 192},
    {"browse-icons-small", PickMode::Open, "list", false, false, true, nullptr, Qt::Key_4, 48},
    {"browse-split", PickMode::Open, "list", false, false, true, nullptr, 0, 0, true},
    {"browse-tabs", PickMode::Open, "list", false, false, true, nullptr, 0, 0, false, true},
    // Home, Settings, the Ctrl+Shift+P palette and the welcome page (qml/components/{home,settings,palette,welcome}),
    // the sidebar foot (qml/components/sidebar/SidebarFoot.qml) in each
    {"browse-home", PickMode::Open, "list", false, false, true, "home"},
    {"browse-home-keys", PickMode::Open, "list", false, false, true, "home-keys"}, // Down, Right: the ring on a card
    {"browse-settings", PickMode::Open, "list", false, false, true, "settings"},
    {"browse-palette", PickMode::Open, "list", false, false, true, "palette"},
    {"browse-welcome", PickMode::Open, "list", false, false, true, "welcome"},
    // at the size of Arke's hero window: the list's share of the height against Arke's (docs/arke-parity/window.md, W)
    {"browse-wide", PickMode::Open, "list", false, true, true, nullptr, 0, 0, false, true, 1440, 940},
    {"browse-wide-split", PickMode::Open, "list", false, false, true, nullptr, 0, 0, true, false, 1440, 940},
    // #69: Settings opened from the sidebar's foot with the mouse, 浏览 chosen, 显示隐藏的项目 switched on: each step must
    // take (the window's page, Picker.showHidden), so a page that takes no input fails the shots
    {"browse-settings-use", PickMode::Open, "list", false, false, true, "settings-use"},
};

QQuickItem *findShown(QQuickItem *root, const QString &name)
{
    if (!root || !root->isVisible())
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (QQuickItem *c : root->childItems())
        if (QQuickItem *f = findShown(c, name))
            return f;
    return nullptr;
}

// a left click in the middle of the item, as the mouse gives it to the window
bool clickShown(QQuickWindow *w, const QString &name)
{
    QQuickItem *it = findShown(w->contentItem(), name);
    if (!it)
        return false;
    // the press and release straight to the control, at its middle: a QMouseEvent sent to the window by hand is
    // pressed on the control but its release never reaches it (the window's delivery drops the grab of an event that
    // did not come through the platform), so the click never ends
    const QPointF local(it->width() / 2, it->height() / 2);
    const QPointF at = it->mapToScene(local);
    const QPointF global = w->mapToGlobal(at.toPoint());
    QMouseEvent press(QEvent::MouseButtonPress, local, at, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, local, at, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(it, &press);
    QCoreApplication::sendEvent(it, &release);
    return true;
}

QVariant plainFilter(const QString &name, const QStringList &globs)
{
    QVariantList p;
    for (const QString &g : globs)
        p.append(QVariant(QVariantList{0u, g}));
    return QVariantList{name, QVariant(p)};
}

} // namespace

Shooter::Shooter(Picker *picker, QQuickWindow *window, QString outDir, QString folder, QString theme, QObject *parent)
    : QObject(parent), m_picker(picker), m_window(window), m_out(std::move(outDir)), m_folder(std::move(folder)),
      m_theme(std::move(theme))
{
}

QString Shooter::makeFixture()
{
    const QString root = QDir::temp().filePath(QStringLiteral("hx-erabu-fixture/Pictures"));
    QDir().mkpath(root);
    QDir d(root);
    for (const char *sub : {"2026", "东京", "壁纸", "node_modules", ".thumbnails"})
        d.mkpath(QString::fromUtf8(sub));
    const QList<QPair<QString, QColor>> images = {{QStringLiteral("IMG_0412.jpg"), QColor(0x5b, 0x8d, 0xb8)},
                                                 {QStringLiteral("IMG_0413.jpg"), QColor(0xc9, 0x8b, 0x6b)},
                                                 {QStringLiteral("夜景 合成.png"), QColor(0x2f, 0x3b, 0x55)},
                                                 {QStringLiteral("海边.png"), QColor(0x7f, 0xb0, 0xa8)}};
    for (const auto &[name, color] : images) {
        if (d.exists(name))
            continue;
        QImage img(640, 420, QImage::Format_RGB32);
        QPainter p(&img);
        QLinearGradient g(0, 0, 0, 420);
        g.setColorAt(0, color.lighter(140));
        g.setColorAt(1, color.darker(130));
        p.fillRect(img.rect(), g);
        p.setBrush(color.lighter(170));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPoint(460, 130), 60, 60);
        p.end();
        img.save(d.filePath(name));
    }
    for (const char *name : {"旅行记录.md", "行程.pdf", "notes.txt", "export.tar.gz", "main.cpp", ".directory"}) {
        QFile f(d.filePath(QString::fromUtf8(name)));
        if (!f.exists() && f.open(QIODevice::WriteOnly))
            f.write(QByteArray(1200, 'x'));
    }
    return root;
}

void Shooter::start()
{
    QDir().mkpath(m_out);
    shoot(0);
}

void Shooter::shoot(int i)
{
    if (i >= int(std::size(kShots))) {
        emit finished(m_failures);
        return;
    }
    const Shot &s = kShots[i];
    QVariantMap o{{QStringLiteral("current_folder"), QFile::encodeName(m_folder) + '\0'}};
    if (s.mode == PickMode::Open && !s.directory) {
        o.insert(QStringLiteral("multiple"), true);
        o.insert(QStringLiteral("filters"), QVariantList{plainFilter(QStringLiteral("图片"), {QStringLiteral("*.png"), QStringLiteral("*.jpg")}),
                                                         plainFilter(QStringLiteral("全部文件"), {QStringLiteral("*")})});
        o.insert(QStringLiteral("current_filter"), plainFilter(QStringLiteral("全部文件"), {QStringLiteral("*")}));
    }
    if (s.directory)
        o.insert(QStringLiteral("directory"), true);
    if (s.mode == PickMode::Save) {
        o.insert(QStringLiteral("current_name"), QStringLiteral("截图 2026-12-27.png"));
        o.insert(QStringLiteral("filters"), QVariantList{plainFilter(QStringLiteral("PNG 图片"), {QStringLiteral("*.png")}),
                                                         plainFilter(QStringLiteral("JPEG 图片"), {QStringLiteral("*.jpg")})});
        o.insert(QStringLiteral("choices"), QVariantList{QVariant(QVariantList{QStringLiteral("meta"), QStringLiteral("保留元数据"), QVariantList{}, QStringLiteral("true")})});
    }
    const PickRequest req = PickRequest::fromOptions(s.mode, QStringLiteral("shooter"), QString(),
                                                     s.directory ? QStringLiteral("选择上传目录") : QString(), o);
    if (s.browse)
        m_picker->browse(s.noFolder ? QString() : m_folder);
    else
        m_picker->begin(quint64(i + 1), req);
    if (s.width > 0)
        m_window->resize(s.width, s.height); // after browse(): the window's kept place would undo it
    m_picker->setView(QString::fromLatin1(s.view));
    m_picker->panes()->setPreviewOn(s.preview);
    if (s.tabs) {
        // the fixture's folders in tabs of their own, the first one pinned (it goes first), the window's own in front
        for (const char *sub : {"2026", "东京", "壁纸"})
            m_picker->panes()->openFolderTab(QDir(m_folder).filePath(QString::fromUtf8(sub)), false);
        m_picker->panes()->togglePin(0, 1);
    }
    if (s.split) {
        // a second tab on the left, then the right side on the same folder (Arke's split button)
        m_picker->panes()->newTab();
        m_picker->panes()->toggleSplit();
        m_picker->navigate(QDir(m_folder).filePath(QStringLiteral("壁纸"))); // the right side elsewhere: two full views
    }
    auto *conn = new QMetaObject::Connection;
    auto grab = [this, i, s, conn] {
        QObject::disconnect(*conn);
        delete conn;
        // let thumbnails and the tree settle before the grab
        QTimer::singleShot(700, this, [this, i, s] {
            if (s.width > 0 && (m_window->width() != s.width || m_window->height() != s.height))
                m_window->resize(s.width, s.height);
            if (s.preview || s.mode == PickMode::Save)
                QMetaObject::invokeMethod(m_window, "selectForShot", Q_ARG(QVariant, 3));
            if (s.viewKey) {
                const auto mods = Qt::ControlModifier | Qt::ShiftModifier;
                QKeyEvent press(QEvent::KeyPress, s.viewKey, mods);
                QKeyEvent release(QEvent::KeyRelease, s.viewKey, mods);
                QCoreApplication::sendEvent(m_window, &press);
                QCoreApplication::sendEvent(m_window, &release);
                if (m_picker->view() != QLatin1String("grid") || m_picker->iconSize() != s.expectIcon) {
                    qWarning() << "shot" << s.name << "view key gave" << m_picker->view() << m_picker->iconSize();
                    ++m_failures;
                }
            }
            if (s.ui) {
                QVariant shown;
                QMetaObject::invokeMethod(m_window, "shotUi", Q_RETURN_ARG(QVariant, shown), Q_ARG(QVariant, QString::fromLatin1(s.ui)));
                if (!shown.toBool()) {
                    qWarning() << "shot" << s.name << "did not show" << s.ui;
                    ++m_failures;
                }
                if (qstrcmp(s.ui, "home-keys") == 0)
                    QTimer::singleShot(300, this, [this] {
                        for (int key : {Qt::Key_Down, Qt::Key_Right}) {
                            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
                            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
                            QCoreApplication::sendEvent(m_window, &press);
                            QCoreApplication::sendEvent(m_window, &release);
                        }
                    });
                if (qstrcmp(s.ui, "start") == 0 && (m_picker->folder() != QDir::homePath() || m_window->property("page").toString() != QString())) {
                    qWarning() << "shot" << s.name << "opened" << m_picker->folder() << "page" << m_window->property("page");
                    ++m_failures;
                }
                if (qstrcmp(s.ui, "settings-use") == 0) {
                    const bool hiddenBefore = m_picker->showHidden();
                    if (!clickShown(m_window, QStringLiteral("foot-settings"))) {
                        qWarning() << "shot" << s.name << "no settings button in the sidebar's foot";
                        ++m_failures;
                    }
                    QTimer::singleShot(300, this, [this, s] {
                        if (m_window->property("page").toString() != QLatin1String("settings")) {
                            qWarning() << "shot" << s.name << "the foot's button did not open Settings";
                            ++m_failures;
                        }
                        if (!clickShown(m_window, QStringLiteral("settings-page-Browsing"))) {
                            qWarning() << "shot" << s.name << "no 浏览 page in Settings";
                            ++m_failures;
                        }
                    });
                    QTimer::singleShot(700, this, [this, s, hiddenBefore] {
                        if (!clickShown(m_window, QStringLiteral("setting-show-hidden"))) {
                            qWarning() << "shot" << s.name << "no 显示隐藏的项目 switch on 浏览";
                            ++m_failures;
                        }
                        QTimer::singleShot(200, this, [this, s, hiddenBefore] {
                            if (m_picker->showHidden() == hiddenBefore) {
                                qWarning() << "shot" << s.name << "the switch did not show hidden items";
                                ++m_failures;
                            }
                        });
                    });
                }
                if (qstrcmp(s.ui, "menu") == 0) // open 打开方式, as a Right key on the highlighted row does
                    QTimer::singleShot(300, this, [this] {
                        QKeyEvent press(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
                        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Right, Qt::NoModifier);
                        QCoreApplication::sendEvent(m_window, &press);
                        QCoreApplication::sendEvent(m_window, &release);
                    });
            }
            const bool slow = s.ui && qstrcmp(s.ui, "settings-use") == 0;
            QTimer::singleShot(slow ? 1400 : s.ui || s.viewKey ? 900 : 250, this, [this, i, s] {
                const QImage img = m_window->grabWindow();
                auto *engine = qmlEngine(m_window);
                qInfo() << "shot" << s.name << "folder" << m_picker->folder() << "rows" << m_picker->files()->rowCount()
                        << "same singleton" << (engine && engine->singletonInstance<Picker *>("HxErabu", "Picker") == m_picker);
                const QString file = QStringLiteral("%1/%2-%3-%4.png").arg(m_out, m_theme).arg(i + 1, 2, 10, QLatin1Char('0')).arg(QLatin1String(s.name));
                if (img.isNull() || !img.save(file))
                    ++m_failures;
                if (s.ui)
                    QMetaObject::invokeMethod(m_window, "shotUi", Q_ARG(QVariant, QStringLiteral("close")));
                if (s.ui && qstrcmp(s.ui, "settings-use") == 0 && Prefs::instance())
                    Prefs::instance()->reset(QStringLiteral("show_hidden")); // the next shots as before
                if (s.browse)
                    m_picker->reject();
                else
                    m_picker->cancel(quint64(i + 1));
                QTimer::singleShot(50, this, [this, i] { shoot(i + 1); });
            });
        });
    };
    *conn = connect(m_picker->files(), &FolderModel::listed, this, grab);
}

} // namespace erabu
