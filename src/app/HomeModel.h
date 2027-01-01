// The Home page's data (Arke crates/app/src/home.rs): its parts in Home's order (favorites, drives, network locations,
// recent files; HomePart, settings.rs:128-149), which of them Settings hides (home_hidden; the recent files by their own
// switch home_recent_files) and which are folded to their heading (home_folded), and the recent files: the desktop's
// list (recently-used.xbel, as Arke reads it on Linux: crates/platform/src/linux/recent.rs), read off the UI thread,
// the newest RECENT_MAX 10 that are still files, each with its name, a short folder ("图片 › 截图", short_folder) and
// how long ago it was used ("3 分钟前", ago). The cards of the other parts are the sidebar's places (Picker), given to
// it by the page (places) for the short folders.
#pragma once

#include <QDateTime>
#include <QObject>
#include <QVariantList>
#include <qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

namespace erabu {

class Prefs;

class HomeModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList parts READ parts NOTIFY partsChanged)
    Q_PROPERTY(bool nothingShown READ nothingShown NOTIFY partsChanged)
    Q_PROPERTY(QVariantList recentFiles READ recentFiles NOTIFY recentChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY recentChanged)
    Q_PROPERTY(QVariantList places READ places WRITE setPlaces NOTIFY placesChanged)
public:
    static constexpr int recentMax = 10; // RECENT_MAX, home.rs:296
    HomeModel(Prefs *prefs, QString recentList, QObject *parent = nullptr);
    static HomeModel *create(QQmlEngine *, QJSEngine *);
    static void setInstance(HomeModel *m);

    // [{key, title, hidden, folded}] in Home's order
    QVariantList parts() const;
    bool nothingShown() const;
    QVariantList recentFiles() const { return m_recent; }
    bool loading() const { return m_loading; }
    QVariantList places() const { return m_places; }
    void setPlaces(const QVariantList &p);

    // the part folded to its heading, or open again; kept (Settings::home_folded, home.rs fold)
    Q_INVOKABLE void fold(const QString &part, bool folded);
    // hidden from the part's menu (PartMenu) or Settings
    Q_INVOKABLE void setHidden(const QString &part, bool hidden);
    Q_INVOKABLE bool isHidden(const QString &part) const;
    Q_INVOKABLE bool isFolded(const QString &part) const;
    // reads the list again (the page is shown, or the list file changed)
    Q_INVOKABLE void reload();
    // takes the file off the desktop's list (recent.rs remove): its <bookmark> goes, the rest stays byte for byte
    Q_INVOKABLE bool forget(const QString &path);

    // step_to (home.rs:219-281): where an arrow key ("left" | "right" | "up" | "down") takes the keyboard from spot `at`.
    // spots are the headings and cards in drawing order, each { part, heading, folded, x, y, w, h } (no w: not drawn
    // yet). Left / Right stay in the part (Left from its first card, or a recent file, goes to its heading); Up / Down
    // go to the nearest card by its middle in the row above / below, on into the next part, passing over the headings
    // of open parts. -1: nowhere
    Q_INVOKABLE static int stepTo(const QVariantList &spots, int at, const QString &step);
    // ago (home.rs:617-650) in words: 刚刚, N 分钟前, N 小时前, 昨天, N 天前, else the date
    static QString agoText(const QDateTime &now, const QDateTime &then);
    // short_folder (home.rs:651-697): the deepest place holding it, then at most its last two folders
    static QString shortFolder(const QString &folder, const QVariantList &places);
    static QString withoutBookmark(const QString &xbel, const QString &path, bool *changed);

signals:
    void partsChanged();
    void recentChanged();
    void placesChanged();

private:
    void setRecent(const QVariantList &files);
    Prefs *m_prefs;
    QString m_list;
    QVariantList m_places;
    QVariantList m_recent;
    QList<QPair<QString, QDateTime>> m_raw;
    bool m_loading = false;
    int m_generation = 0;
};

} // namespace erabu
