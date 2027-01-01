#include "PanesController.h"

#include <QSet>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

namespace erabu {

namespace {

// Arke's path_move (crates/core/src/path.rs:593-609): the step from `from` to `to` when one is inside the other,
// as the names gone down into (down) or the levels gone up (up)
struct PathMove {
    QStringList down;
    int up = 0;
    bool valid = false;
};

QStringList parts(const QString &p)
{
    return QDir::cleanPath(p).split(QLatin1Char('/'), Qt::SkipEmptyParts);
}

PathMove pathMove(const QString &from, const QString &to)
{
    if (!from.startsWith(QLatin1Char('/')) || !to.startsWith(QLatin1Char('/')))
        return {};
    const QStringList a = parts(from), b = parts(to);
    int common = 0;
    while (common < a.size() && common < b.size() && a.at(common) == b.at(common))
        ++common;
    if (common == a.size() && b.size() > common)
        return {b.mid(common), 0, true};
    if (common == b.size() && a.size() > common)
        return {{}, int(a.size()) - common, true};
    return {};
}

} // namespace

PanesController::PanesController(QObject *parent)
    : QObject(parent)
{
    wire(0);
    wire(1);
}

void PanesController::wire(int s)
{
    TabsModel *m = side(s);
    connect(m, &TabsModel::currentFolderChanged, this, [this, s] {
        emit sideFolderChanged(s, side(s)->currentFolder());
        if (s == m_active)
            emit folderChanged();
    });
    connect(m, &TabsModel::countChanged, this, [this] {
        if (!m_settling)
            settleSides();
    });
}

bool PanesController::canBack() const
{
    const TabsModel *m = side(m_active);
    return m->current() >= 0 && m->at(m->current()).canBack();
}

bool PanesController::canForward() const
{
    const TabsModel *m = side(m_active);
    return m->current() >= 0 && m->at(m->current()).canForward();
}

void PanesController::setRatio(qreal r)
{
    // a restored or dragged divider keeps both sides usable (sides.rs restore_sides clamps to 0.2..0.8)
    r = qBound(0.2, r, 0.8);
    if (qFuzzyCompare(r, m_ratio))
        return;
    m_ratio = r;
    emit ratioChanged();
}

void PanesController::setPreviewOn(bool on)
{
    if (on == m_previewOn)
        return;
    m_previewOn = on;
    emit previewOnChanged();
}

void PanesController::setSynced(bool on)
{
    // toggle_sync (saved.rs:192): only with two sides, and not with a pinned tab shown (it keeps its folder)
    if (on && (!split() || m_sides[0].at(m_sides[0].current()).pinned || m_sides[1].at(m_sides[1].current()).pinned))
        on = false;
    if (on == m_synced)
        return;
    m_synced = on;
    emit syncedChanged();
}

void PanesController::setActive(int s)
{
    s = qBound(0, s, 1);
    if (side(s)->count() == 0)
        s = 0;
    if (s == m_active)
        return;
    m_active = s;
    emit activeSideChanged();
    emit folderChanged();
}

void PanesController::reset(const QString &folder)
{
    m_settling = true;
    m_sides[1].clear();
    m_sides[0].clear();
    m_settling = false;
    m_fresh = 0;
    const bool hadClosed = !m_closed.isEmpty();
    m_closed.clear();
    if (hadClosed)
        emit closedChanged();
    if (m_synced) {
        m_synced = false;
        emit syncedChanged();
    }
    const bool wasActive = m_active;
    m_active = 0;
    m_sides[0].open(folder, 0, true, nextId());
    if (wasActive)
        emit activeSideChanged();
    emit splitChanged();
    emit folderChanged();
}

void PanesController::record(const QString &folder)
{
    TabsModel *m = activeTabs();
    if (m->current() < 0) {
        m->open(folder, 0, true, nextId());
        return;
    }
    const QString old = m->currentFolder();
    // a pinned tab keeps its folder (tabs.rs navigate_active / active_pinned_elsewhere, sync_locks): another folder
    // opens in a new tab right after it
    if (m->at(m->current()).pinned && !old.isEmpty() && folder != old) {
        openChildTab(folder, true);
        return;
    }
    m->record(folder);
    // a tab the split button opened and then used is kept when the split closes (Sides::fresh)
    if (m_fresh && m->at(m->current()).id == m_fresh && m->at(m->current()).canBack())
        m_fresh = 0;
    // synchronized browsing (saved.rs pane_navigated): the same step in the other side, when it exists there
    if (!m_synced || !split() || old.isEmpty())
        return;
    const PathMove step = pathMove(old, m->currentFolder());
    if (!step.valid)
        return;
    TabsModel *other = side(1 - m_active);
    const QString base = other->currentFolder();
    if (!base.startsWith(QLatin1Char('/')))
        return;
    QString target;
    if (step.up > 0) {
        QDir d(base);
        for (int k = 0; k < step.up; ++k)
            if (!d.cdUp())
                return;
        target = d.absolutePath();
    } else {
        target = QDir::cleanPath(base + QLatin1Char('/') + step.down.join(QLatin1Char('/')));
        if (!QFileInfo(target).isDir())
            return;
    }
    other->record(target);
}

QString PanesController::back()
{
    return activeTabs()->back();
}

QString PanesController::forward()
{
    return activeTabs()->forward();
}

QString PanesController::step(int n)
{
    return activeTabs()->step(n);
}

void PanesController::activateSide(int s)
{
    setActive(s);
}

void PanesController::activateTab(int s, int i)
{
    if (i < 0 || i >= side(s)->count())
        return;
    side(s)->setCurrent(i);
    setActive(s);
}

void PanesController::newTab()
{
    const QString here = folder().isEmpty() ? QDir::homePath() : folder();
    TabsModel *m = activeTabs();
    m->open(here, m->count(), true, nextId());
}

void PanesController::newTabOn(int s)
{
    setActive(s);
    newTab();
}

void PanesController::openFolderTab(const QString &path, bool inFront)
{
    openFolderTabAt(path, activeTabs()->count(), inFront);
}

void PanesController::openChildTab(const QString &path, bool inFront)
{
    TabsModel *m = activeTabs();
    const int opener = m->current();
    if (opener < 0 || opener >= m->count()) {
        openFolderTab(path, inFront);
        return;
    }
    const quint64 openerId = m->at(opener).id;
    // child_slot: after the last one of the opener's run, else right after the opener
    int at = opener + 1;
    if (m_runOpener == openerId) {
        for (int k = 0; k < m->count(); ++k)
            if (m->at(k).id == m_runLast && k > opener)
                at = k + 1;
    }
    QSet<quint64> before;
    for (const TabsModel::Tab &t : m->tabs())
        before.insert(t.id);
    openFolderTabAt(path, at, inFront);
    m_runOpener = m_runLast = 0;
    for (const TabsModel::Tab &t : m->tabs())
        if (!before.contains(t.id) && !inFront) {
            m_runOpener = openerId;
            m_runLast = t.id;
        }
}

void PanesController::openFolderTabAt(const QString &path, int at, bool inFront)
{
    TabsModel *m = activeTabs();
    // one tab per folder (Arke's setting, on by default), on the side it opens on
    const int there = m->showing(path);
    if (there >= 0) {
        if (inFront)
            m->setCurrent(there);
        else
            emit tabFlash(m_active, there);
        return;
    }
    m->open(path, at, inFront, nextId());
}

void PanesController::remember(int s, int i, bool withPrevious, bool shown)
{
    const TabsModel::Tab &t = side(s)->at(i);
    if (t.folder().isEmpty())
        return;
    Closed c;
    c.history = t.history;
    c.pos = t.pos;
    c.at = i;
    c.right = s == 1;
    c.pinned = t.pinned;
    c.name = t.name;
    c.shown = shown;
    c.withPrevious = withPrevious;
    m_closed.append(c);
    emit closedChanged();
}

void PanesController::takeTab(int s, int i)
{
    const bool wasSplit = split();
    side(s)->take(i);
    if (side(s)->count() == 0 && s == m_active)
        setActive(1 - s);
    settleSides();
    if (wasSplit != split())
        emit splitChanged();
}

void PanesController::settleSides()
{
    // a side without tabs is gone: the right side's tabs become the left side's (sides.rs settle_sides / drop_sides)
    if (m_sides[0].count() == 0 && m_sides[1].count() > 0) {
        m_settling = true;
        while (m_sides[1].count() > 0) {
            const bool wasCurrent = m_sides[1].current() == 0;
            TabsModel::Tab t = m_sides[1].take(0);
            const int at = m_sides[0].put(t, m_sides[0].count());
            if (wasCurrent)
                m_sides[0].setCurrent(at);
        }
        m_settling = false;
        if (m_active != 0) {
            m_active = 0;
            emit activeSideChanged();
        }
        emit splitChanged();
        emit folderChanged();
    }
    if (m_synced && !split()) {
        m_synced = false;
        emit syncedChanged();
    }
}

void PanesController::closeTab(int s, int i)
{
    TabsModel *m = side(s);
    if (i < 0 || i >= m->count())
        return;
    if (m_sides[0].count() + m_sides[1].count() == 1) {
        // By default the last tab closes the window, like File Explorer and browsers (tabs.rs close_tab)
        remember(s, i);
        emit lastTabClosed();
        return;
    }
    remember(s, i);
    takeTab(s, i);
}

void PanesController::closeActive()
{
    closeTab(m_active, activeTabs()->current());
}

void PanesController::reopenClosed()
{
    // the last one closed, with those closed together with it; the one of them that was shown comes in front
    quint64 shownId = 0;
    int shownSide = -1;
    while (!m_closed.isEmpty()) {
        const Closed c = m_closed.takeLast();
        // its side may be gone since: it comes back beside the others on the left (sides.rs slot_at)
        const int s = c.right && m_sides[1].count() > 0 ? 1 : 0;
        TabsModel *m = side(s);
        TabsModel::Tab t;
        t.id = nextId();
        t.history = c.history;
        t.pos = c.pos;
        t.pinned = c.pinned;
        t.name = c.name;
        const bool wasSplit = split();
        const int at = m->put(t, c.at);
        m->setCurrent(at);
        setActive(s);
        if (wasSplit != split())
            emit splitChanged();
        if (c.shown || shownSide < 0) {
            shownId = t.id;
            shownSide = s;
        }
        if (!c.withPrevious)
            break;
    }
    if (shownSide >= 0) {
        activateTab(shownSide, side(shownSide)->indexOfId(shownId));
    }
    emit closedChanged();
}

void PanesController::nextTab()
{
    TabsModel *m = activeTabs();
    if (m->count() > 0)
        m->setCurrent((m->current() + 1) % m->count());
}

void PanesController::prevTab()
{
    TabsModel *m = activeTabs();
    if (m->count() > 0)
        m->setCurrent((m->current() + m->count() - 1) % m->count());
}

void PanesController::selectTab(int n)
{
    TabsModel *m = activeTabs();
    if (n >= 1 && n <= 8 && n <= m->count())
        m->setCurrent(n - 1);
    else if (n == 9 && m->count() > 0)
        m->setCurrent(m->count() - 1);
}

void PanesController::duplicateTab(int s, int i)
{
    TabsModel *m = side(s);
    if (i < 0 || i >= m->count() || m->at(i).folder().isEmpty())
        return;
    // tabs.rs duplicate_tab: a tab on the same folder right after it, in front
    m->open(m->at(i).folder(), i + 1, true, nextId());
    setActive(s);
}

void PanesController::togglePin(int s, int i)
{
    side(s)->togglePin(i);
    if (m_synced)
        setSynced(true); // a pinned tab shown ends synchronized browsing
}

void PanesController::closeByIds(int s, const QList<quint64> &doomed)
{
    TabsModel *m = side(s);
    const quint64 activeId = m->current() >= 0 ? m->at(m->current()).id : 0;
    // tabs.rs close_tabs_by_id: from the back so indices stay valid; each one comes back with its own Ctrl+Shift+T
    for (int i = m->count() - 1; i >= 0; --i) {
        if (m->at(i).pinned || !doomed.contains(m->at(i).id))
            continue;
        remember(s, i);
        m_settling = true;
        m->take(i);
        m_settling = false;
    }
    const int keep = m->indexOfId(activeId);
    if (keep >= 0)
        m->setCurrent(keep);
    settleSides();
}

void PanesController::closeOtherTabs(int s, int i)
{
    TabsModel *m = side(s);
    if (i < 0 || i >= m->count())
        return;
    const quint64 keep = m->at(i).id;
    QList<quint64> doomed;
    for (const TabsModel::Tab &t : m->tabs())
        if (t.id != keep)
            doomed.append(t.id);
    m->setCurrent(i);
    closeByIds(s, doomed);
}

void PanesController::closeTabsAfter(int s, int i)
{
    TabsModel *m = side(s);
    if (i < 0 || i >= m->count())
        return;
    QList<quint64> doomed;
    for (int k = i + 1; k < m->count(); ++k)
        doomed.append(m->at(k).id);
    if (m->current() > i)
        m->setCurrent(i);
    closeByIds(s, doomed);
}

void PanesController::closeDuplicateTabs()
{
    for (int s = 1; s >= 0; --s)
        closeByIds(s, side(s)->duplicates(side(s)->current()));
}

void PanesController::closeAllTabs(const QString &home)
{
    // tabs.rs close_all_tabs: every tab that isn't pinned; with nothing pinned, one tab on the home folder stays
    bool anyPinned = false;
    for (int s = 0; s < 2; ++s)
        for (const TabsModel::Tab &t : side(s)->tabs())
            anyPinned |= t.pinned;
    quint64 kept = 0;
    if (!anyPinned) {
        TabsModel *m = activeTabs();
        kept = nextId();
        m->open(home, m->count(), false, kept);
    }
    for (int s = 1; s >= 0; --s) {
        QList<quint64> doomed;
        for (const TabsModel::Tab &t : side(s)->tabs())
            if (t.id != kept)
                doomed.append(t.id);
        closeByIds(s, doomed);
    }
    if (kept) {
        for (int s = 0; s < 2; ++s)
            if (const int i = side(s)->indexOfId(kept); i >= 0)
                activateTab(s, i);
    }
}

int PanesController::moveTab(int s, int from, int to)
{
    return side(s)->move(from, to);
}

void PanesController::moveToSide(int s, int i, int toSide, int at)
{
    TabsModel *from = side(s);
    if (m_sides[0].count() + m_sides[1].count() < 2 || i < 0 || i >= from->count())
        return;
    if (toSide == s && split())
        return;
    const bool wasSplit = split();
    if (!wasSplit) {
        // with one side the tab goes to a new one beside the others, on the right (sides.rs move_to_side / two_sides)
        toSide = 1;
    }
    m_settling = true;
    const TabsModel::Tab t = from->take(i);
    m_settling = false;
    TabsModel *to = side(toSide);
    const int put = to->put(t, at < 0 ? to->count() : at);
    to->setCurrent(put);
    m_active = -1; // force the signals: the side in use is the one it went to
    setActive(toSide);
    settleSides();
    if (wasSplit != split())
        emit splitChanged();
}

void PanesController::copyToOtherSide(int s, int i)
{
    TabsModel *m = side(s);
    if (i < 0 || i >= m->count() || m->at(i).folder().isEmpty())
        return;
    const QString f = m->at(i).folder();
    const bool wasSplit = split();
    if (wasSplit) {
        // sides.rs copy_tab_to_other_side: a tab there (one tab per folder: the one on it comes forward)
        setActive(1 - s);
        openFolderTab(f, true);
        return;
    }
    side(1)->open(f, 0, true, nextId());
    setActive(1);
    if (wasSplit != split())
        emit splitChanged();
}

QVariantMap PanesController::tabMenu(int s, int i) const
{
    const TabsModel *m = side(s);
    if (i < 0 || i >= m->count())
        return {};
    const auto closes = [&](int from, int to) {
        for (int k = from; k < to; ++k)
            if (k != i && !m->at(k).pinned)
                return true;
        return false;
    };
    const int total = m_sides[0].count() + m_sides[1].count();
    bool anyUnpinned = false;
    for (int k = 0; k < 2; ++k)
        for (const TabsModel::Tab &t : side(k)->tabs())
            anyUnpinned |= !t.pinned;
    const bool dups = !m_sides[0].duplicates(m_sides[0].current()).isEmpty()
                   || !m_sides[1].duplicates(m_sides[1].current()).isEmpty();
    return {
        {QStringLiteral("pinned"), m->at(i).pinned},
        // only a pinned tab can be named; the name goes with the pin (menu.rs:1841-1851)
        {QStringLiteral("rename"), m->at(i).pinned},
        {QStringLiteral("closeOthers"), closes(0, m->count())},
        {QStringLiteral("closeAfter"), closes(i + 1, m->count())},
        {QStringLiteral("closeDuplicates"), dups},
        {QStringLiteral("closeAll"), anyUnpinned && total > 1},
        {QStringLiteral("reopen"), canReopen()},
        // sidebar/menu.rs tab_side_rows: "移到另一侧" when its side keeps a tab without it (with one side, the tab in use
        // only)
        {QStringLiteral("toOtherSide"), split() ? m->count() > 1 : (i == m->current() && m->count() > 1)},
        {QStringLiteral("copyToOtherSide"), !m->at(i).folder().isEmpty()},
        {QStringLiteral("unsplit"), split()},
    };
}

void PanesController::toggleSplit()
{
    if (split()) {
        closeSides(m_active);
        return;
    }
    // sides.rs open_sides: a new tab on the folder in use on the right, in use
    const QString here = folder().isEmpty() ? QDir::homePath() : folder();
    const quint64 id = nextId();
    side(1)->open(here, 0, true, id);
    m_fresh = id;
    setActive(1);
    emit splitChanged();
}

void PanesController::closeSides(int keep)
{
    // sides.rs close_sides: the tab the split button had just opened, not used since and alone on its side, closes;
    // otherwise the window goes back to one side with every tab on it, the left side's first, `keep`'s tab in front
    if (!split())
        return;
    const int fresh = m_fresh ? side(1)->indexOfId(m_fresh) : -1;
    if (fresh >= 0 && side(1)->count() == 1 && !side(1)->at(fresh).canBack() && !side(1)->at(fresh).pinned) {
        const bool sameFolder = QDir::cleanPath(side(1)->currentFolder()) == QDir::cleanPath(side(0)->currentFolder());
        if (keep == 0 || sameFolder) {
            m_fresh = 0;
            m_settling = true;
            side(1)->take(fresh);
            m_settling = false;
            setActive(0);
            emit splitChanged();
            return;
        }
    }
    m_fresh = 0;
    const quint64 front = side(keep)->at(side(keep)->current()).id;
    m_settling = true;
    while (m_sides[1].count() > 0)
        m_sides[0].put(m_sides[1].take(0), m_sides[0].count());
    m_settling = false;
    m_sides[0].setCurrent(m_sides[0].indexOfId(front));
    if (m_active != 0) {
        m_active = 0;
        emit activeSideChanged();
    }
    if (m_synced) {
        m_synced = false;
        emit syncedChanged();
    }
    emit splitChanged();
    emit folderChanged();
}

void PanesController::swapSides()
{
    if (!split())
        return;
    // the tabs change sides; what was in use stays in use (now on the other side)
    QList<TabsModel::Tab> l = m_sides[0].tabs(), r = m_sides[1].tabs();
    const int lc = m_sides[0].current(), rc = m_sides[1].current();
    m_settling = true;
    m_sides[0].clear();
    m_sides[1].clear();
    for (const TabsModel::Tab &t : std::as_const(r))
        m_sides[0].put(t, m_sides[0].count());
    for (const TabsModel::Tab &t : std::as_const(l))
        m_sides[1].put(t, m_sides[1].count());
    m_sides[0].setCurrent(rc);
    m_sides[1].setCurrent(lc);
    m_settling = false;
    m_active = 1 - m_active;
    emit activeSideChanged();
    emit folderChanged();
}

void PanesController::sameFolderInOtherPane()
{
    const QString here = folder();
    if (here.isEmpty())
        return;
    if (!split()) {
        // panes.rs same_folder_beside: with one pane it opens beside it; the side in use stays in use
        side(1)->open(here, 0, true, nextId());
        emit splitChanged();
        return;
    }
    side(1 - m_active)->record(here);
}

void PanesController::openBeside(const QStringList &folders)
{
    if (folders.isEmpty() || folders.size() > 2)
        return;
    if (folders.size() == 2)
        record(folders.first()); // a pinned tab keeps its folder: the first opens beside it (record)
    const QString beside = folders.last();
    const bool wasSplit = split();
    const int other = wasSplit ? 1 - m_active : 1;
    if (wasSplit)
        side(other)->record(beside);
    else
        side(other)->open(beside, 0, true, nextId());
    setActive(other);
    if (!wasSplit)
        emit splitChanged();
    emit folderChanged();
}

QString PanesController::peerFolder() const
{
    return split() ? side(1 - m_active)->currentFolder() : QString();
}

QJsonObject PanesController::save() const
{
    // session_save.rs: each tab with its folder (the history stays in memory, as Arke's session keeps the folders)
    QJsonArray tabs;
    int rightFrom = -1;
    for (int s = 0; s < 2; ++s) {
        if (s == 1 && m_sides[1].count() > 0)
            rightFrom = int(tabs.size());
        for (const TabsModel::Tab &t : side(s)->tabs()) {
            if (t.folder().isEmpty())
                continue;
            QJsonObject o{{QStringLiteral("folder"), t.folder()}, {QStringLiteral("pinned"), t.pinned}};
            if (t.pinned && !t.name.isEmpty())
                o.insert(QStringLiteral("name"), t.name); // saved with the pin (SessionTab::name)
            tabs.append(o);
        }
    }
    QJsonObject o{{QStringLiteral("tabs"), tabs},
                  {QStringLiteral("shown"), QJsonArray{m_sides[0].current(), m_sides[1].current()}},
                  {QStringLiteral("active"), m_active},
                  {QStringLiteral("preview"), m_previewOn}};
    if (rightFrom > 0)
        o.insert(QStringLiteral("split"), QJsonObject{{QStringLiteral("right_from"), rightFrom},
                                                      {QStringLiteral("ratio"), m_ratio},
                                                      {QStringLiteral("synced"), m_synced}});
    return o;
}

bool PanesController::restore(const QJsonObject &o, const std::function<bool(const QString &)> &exists)
{
    const QJsonArray tabs = o.value(QStringLiteral("tabs")).toArray();
    const QJsonObject split = o.value(QStringLiteral("split")).toObject();
    const int rightFrom = split.isEmpty() ? -1 : split.value(QStringLiteral("right_from")).toInt(-1);
    QList<TabsModel::Tab> sides[2];
    for (int k = 0; k < tabs.size(); ++k) {
        const QJsonObject t = tabs.at(k).toObject();
        QString f = t.value(QStringLiteral("folder")).toString();
        // a tab saved on the old stand-in for the Home page (the sidebar's 主页 row opened recent:/// before #69)
        // comes back on the home folder: the owner's windows open folders, never the Home page (user's own, #69)
        if (f == QLatin1String("recent:///") || f == QLatin1String("recent:/") || f == QLatin1String("recent:"))
            f = QDir::homePath();
        if (f.isEmpty() || !(f.startsWith(QLatin1String("recent:")) || exists(f)))
            continue;
        TabsModel::Tab tab;
        tab.id = nextId();
        tab.history = {f};
        tab.pos = 0;
        tab.pinned = t.value(QStringLiteral("pinned")).toBool();
        if (tab.pinned)
            tab.name = t.value(QStringLiteral("name")).toString();
        sides[rightFrom > 0 && k >= rightFrom ? 1 : 0].append(tab);
    }
    if (sides[0].isEmpty() && sides[1].isEmpty())
        return false;
    if (sides[0].isEmpty())
        std::swap(sides[0], sides[1]);
    m_settling = true;
    m_sides[1].clear();
    m_sides[0].clear();
    const QJsonArray shown = o.value(QStringLiteral("shown")).toArray();
    for (int s = 0; s < 2; ++s) {
        for (const TabsModel::Tab &t : std::as_const(sides[s]))
            m_sides[s].put(t, m_sides[s].count());
        m_sides[s].setCurrent(qBound(0, shown.at(s).toInt(0), qMax(0, int(sides[s].size()) - 1)));
    }
    m_settling = false;
    m_fresh = 0;
    m_closed.clear();
    emit closedChanged();
    m_active = -1;
    setActive(o.value(QStringLiteral("active")).toInt(0));
    if (split.contains(QStringLiteral("ratio")))
        setRatio(split.value(QStringLiteral("ratio")).toDouble(0.5));
    setPreviewOn(o.value(QStringLiteral("preview")).toBool(m_previewOn));
    setSynced(split.value(QStringLiteral("synced")).toBool(false));
    emit splitChanged();
    emit sideFolderChanged(0, m_sides[0].currentFolder());
    emit sideFolderChanged(1, m_sides[1].currentFolder());
    return true;
}

} // namespace erabu
