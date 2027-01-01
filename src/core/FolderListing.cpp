#include "FolderListing.h"

#include "ListText.h"
#include "NaturalSort.h"

#include "DesktopFiles.h"
#include "HideRules.h"
#include "NaturalSort.h"
#include "SearchQuery.h"

#include <QFile>
#include <QHash>
#include <QFileInfo>
#include <QMimeDatabase>

#include <algorithm>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>

namespace erabu {

QString Store::path(quint32 i) const
{
    if (i < paths.size())
        return paths[i];
    const QString &name = items[i].name;
    return folder.endsWith(QLatin1Char('/')) ? folder + name : folder + QLatin1Char('/') + name;
}

Entry makeEntry(const QString &name, bool isDir, const HideRules &rules)
{
    Entry e;
    e.name = name;
    e.key = naturalSortKey(name);
    if (e.key == name)
        e.key = name; // a lower-case name without digits is its own key: share it
    e.isDir = isDir;
    e.hidden = name.startsWith(QLatin1Char('.'));
    e.noise = rules.hides(name);
    return e;
}

bool statEntry(Entry &e, const char *path, int dirFd)
{
    struct statx sx;
    constexpr unsigned kMask = STATX_TYPE | STATX_MODE | STATX_SIZE | STATX_MTIME | STATX_BTIME;
    // follows symlinks like QFileInfo::size/isDir did; DONT_SYNC: a network mount answers from its cache
    if (statx(dirFd, path, AT_STATX_DONT_SYNC, kMask, &sx) != 0) {
        // a dangling symlink: show the link itself
        if (statx(dirFd, path, AT_STATX_DONT_SYNC | AT_SYMLINK_NOFOLLOW, kMask, &sx) != 0)
            return false;
        e.isLink = S_ISLNK(sx.stx_mode);
    }
    e.isDir = S_ISDIR(sx.stx_mode);
    e.size = e.isDir ? 0 : qint64(sx.stx_size);
    e.mtime = qint64(sx.stx_mtime.tv_sec) * 1000 + sx.stx_mtime.tv_nsec / 1000000;
    // the Date created column (Arke's Col::Created): the birth time where the file system keeps one
    e.btime = (sx.stx_mask & STATX_BTIME) ? qint64(sx.stx_btime.tv_sec) * 1000 + sx.stx_btime.tv_nsec / 1000000 : kUnknownTime;
    e.mode = sx.stx_mode & 07777;
    e.statted = true;
    return true;
}

QString mimeForName(const QString &name, bool isDir)
{
    if (isDir)
        return QStringLiteral("inode/directory");
    static const QMimeDatabase db;
    return db.mimeTypeForFile(name, QMimeDatabase::MatchExtension).name();
}

namespace {

bool needsMime(const ViewParams &p)
{
    return std::any_of(p.type.patterns.cbegin(), p.type.patterns.cend(),
                       [](const FilterPattern &f) { return f.kind == FilterPattern::Mime; });
}

void fillMimes(const Store &store, std::vector<QString> &mimes, quint32 from = 0)
{
    if (mimes.size() < store.items.size())
        mimes.resize(store.items.size());
    for (size_t i = from; i < store.items.size(); ++i) {
        if (mimes[i].isEmpty())
            mimes[i] = mimeForName(store.items[i].name, store.items[i].isDir);
    }
}

enum class SortKey { Name, Size, Modified, Type, Created, Extension, Attributes };

SortKey sortKeyOf(const QString &k)
{
    // Arke's SortColumn (crates/core/src/sort.rs:21-47) as far as Erabu has the columns
    if (k == QLatin1String("created"))
        return SortKey::Created;
    if (k == QLatin1String("extension"))
        return SortKey::Extension;
    if (k == QLatin1String("attributes"))
        return SortKey::Attributes;
    if (k == QLatin1String("size"))
        return SortKey::Size;
    if (k == QLatin1String("modified"))
        return SortKey::Modified;
    if (k == QLatin1String("type"))
        return SortKey::Type;
    return SortKey::Name;
}

// the type texts the Type column shows, by store index: Arke sorts by the shown text (sort.rs:889-953 type_text,
// TypeKeys), natural order, taken once per sort
using TypeKeys = std::shared_ptr<const std::vector<QString>>;
TypeKeys typeKeysFor(const Store &store, SortKey key)
{
    if (key != SortKey::Type && key != SortKey::Extension)
        return nullptr;
    auto keys = std::make_shared<std::vector<QString>>(store.items.size());
    QHash<QString, QString> byExt;
    for (size_t i = 0; i < store.items.size(); ++i) {
        const Entry &e = store.items[i];
        const QString ext = listtext::extensionKey(e.name, e.isDir);
        if (key == SortKey::Extension) {
            (*keys)[i] = ext;
            continue;
        }
        if (e.isDir) {
            (*keys)[i] = naturalSortKey(listtext::typeLabel(e.name, true, e.isLink));
            continue;
        }
        auto it = byExt.constFind(ext);
        if (it == byExt.cend() || ext.isEmpty())
            it = byExt.insert(ext, naturalSortKey(listtext::typeLabel(e.name, false, false)));
        (*keys)[i] = *it;
    }
    return keys;
}

struct Less
{
    const std::vector<Entry> &items;
    const std::vector<QString> *mimes;
    SortKey key;
    bool asc;
    TypeKeys types;
    const QHash<QString, qint64> *dirSizes = nullptr;
    bool nameGroups = false;

    bool operator()(quint32 a, quint32 b) const
    {
        const Entry &x = items[a];
        const Entry &y = items[b];
        // Arke's folders_lead (crates/core/src/sort.rs:429-437): the folder block leads an ascending sort and trails
        // a descending one; by type it leads either way
        if (x.isDir != y.isDir)
            return (asc || key == SortKey::Type) ? x.isDir : y.isDir;
        int c = 0;
        switch (key) {
        case SortKey::Size: {
            // folders by the sizes walked for them (sort.rs:700-705), files by their own
            const qint64 sx = x.isDir && dirSizes ? dirSizes->value(x.name) : x.size;
            const qint64 sy = y.isDir && dirSizes ? dirSizes->value(y.name) : y.size;
            c = sx < sy ? -1 : sx > sy ? 1 : 0;
            break;
        }
        case SortKey::Modified: c = x.mtime < y.mtime ? -1 : x.mtime > y.mtime ? 1 : 0; break;
        case SortKey::Created: c = x.btime < y.btime ? -1 : x.btime > y.btime ? 1 : 0; break;
        case SortKey::Type:
        case SortKey::Extension:
            c = types ? (*types)[a].compare((*types)[b]) : (*mimes)[a].compare((*mimes)[b]);
            break;
        case SortKey::Attributes: c = x.mode < y.mode ? -1 : x.mode > y.mode ? 1 : 0; break;
        case SortKey::Name:
            if (nameGroups)
                c = listtext::nameRank(x.name) - listtext::nameRank(y.name);
            break;
        }
        if (c == 0)
            c = x.key.compare(y.key);
        if (c == 0)
            c = x.name.compare(y.name);
        if (c == 0) // recent:/// can list two files of one name
            return asc ? a < b : a > b;
        return asc ? c < 0 : c > 0;
    }
};

class Filter
{
public:
    Filter(const ViewParams &p, const std::vector<QString> *mimes)
        : m_p(p), m_type(p.type), m_mimes(mimes), m_allTypes(m_type.acceptsAll()),
          m_query(p.text.isEmpty() ? SearchQuery() : SearchQuery::parse(p.text))
    {
    }
    // 1 shown, 0 rejected, -1 rejected and counted as hidden
    int test(const Entry &e, quint32 i) const
    {
        if (e.hidden && !m_p.showHidden)
            return -1;
        if (e.noise && !m_p.showNoise)
            return -1;
        if (m_p.dirsOnly && !e.isDir)
            return 0;
        if (!e.isDir && !m_allTypes
            && !m_type.matches(e.name, m_mimes && i < m_mimes->size() ? (*m_mimes)[i] : QString()))
            return 0;
        // the search box's "This folder" filter as Arke reads it (core/src/index_query.rs): every name term, and
        // ext: / size: / dm: / type: / file: / folder: / *.x
        if (!m_query.isEmpty()
            && !m_query.matches(e.name, e.isDir, e.size, e.mtime == kUnknownTime ? 0 : e.mtime / 1000))
            return 0;
        return 1;
    }

private:
    const ViewParams &m_p;
    FilterMatcher m_type;
    const std::vector<QString> *m_mimes;
    bool m_allTypes;
    SearchQuery m_query;
};

std::vector<quint32> filtered(const Store &store, const Filter &f, quint32 from, int *hidden)
{
    std::vector<quint32> rows;
    rows.reserve(store.items.size() - from);
    for (quint32 i = from; i < store.items.size(); ++i) {
        const int t = f.test(store.items[i], i);
        if (t > 0)
            rows.push_back(i);
        else if (t < 0)
            ++*hidden;
    }
    return rows;
}

} // namespace

ViewPtr buildView(const std::shared_ptr<const Store> &store, const ViewParams &params, std::vector<QString> &mimes)
{
    const bool wantMime = needsMime(params);
    if (wantMime)
        fillMimes(*store, mimes);
    auto v = std::make_shared<View>();
    v->store = store;
    const Filter f(params, wantMime ? &mimes : nullptr);
    v->rows = filtered(*store, f, 0, &v->hidden);
    const SortKey key = sortKeyOf(params.sortKey);
    std::sort(v->rows.begin(), v->rows.end(), Less{store->items, &mimes, key, params.ascending, typeKeysFor(*store, key), params.dirSizes.get(),
                                                    key == SortKey::Name && params.nameGroups});
    return v;
}

ViewPtr extendView(const ViewPtr &prev, const std::shared_ptr<const Store> &store, quint32 firstNew,
                   const ViewParams &params, std::vector<QString> &mimes)
{
    if (!prev)
        return buildView(store, params, mimes);
    const bool wantMime = needsMime(params);
    if (wantMime)
        fillMimes(*store, mimes, firstNew);
    const Filter f(params, wantMime ? &mimes : nullptr);
    auto v = std::make_shared<View>();
    v->store = store;
    v->hidden = prev->hidden;
    std::vector<quint32> fresh = filtered(*store, f, firstNew, &v->hidden);
    const SortKey key = sortKeyOf(params.sortKey);
    const Less less{store->items, &mimes, key, params.ascending, typeKeysFor(*store, key), params.dirSizes.get(),
                    key == SortKey::Name && params.nameGroups};
    std::sort(fresh.begin(), fresh.end(), less);
    v->rows.resize(prev->rows.size() + fresh.size());
    std::merge(prev->rows.cbegin(), prev->rows.cend(), fresh.cbegin(), fresh.cend(), v->rows.begin(), less);
    return v;
}

namespace {

constexpr int kMaxPreciseRuns = 32;
// and rows: a listing batch inserts thousands in a few runs. Each run makes a view create and move its visible
// delegates again, where one layout change rebinds them once (100k in a grid: 26 runs took 16.8 ms of one frame, a
// layout change 4.6 ms). A diff from the disk (a few files) stays precise
constexpr int kMaxPreciseRows = 256;

int rowsIn(const std::vector<std::pair<int, int>> &runs)
{
    int n = 0;
    for (const auto &[a, b] : runs)
        n += b - a + 1;
    return n;
}

ViewPtr makeView(const std::shared_ptr<const Store> &store, std::vector<quint32> rows, int hidden)
{
    auto v = std::make_shared<View>();
    v->store = store;
    v->rows = std::move(rows);
    v->hidden = hidden;
    return v;
}

// [first, last] runs of the indices where pred holds
template<typename Pred>
std::vector<std::pair<int, int>> runs(int n, Pred pred)
{
    std::vector<std::pair<int, int>> out;
    for (int i = 0; i < n;) {
        if (!pred(i)) {
            ++i;
            continue;
        }
        int j = i;
        while (j + 1 < n && pred(j + 1))
            ++j;
        out.emplace_back(i, j);
        i = j + 1;
    }
    return out;
}

} // namespace

std::vector<Step> planSteps(const ViewPtr &old, const ViewPtr &next, const std::vector<qint32> &remap)
{
    std::vector<Step> out;
    const int n0 = old ? old->size() : 0;
    const int n1 = next->size();
    if (n0 == 0) {
        out.push_back({n1 ? Step::Reset : Step::Swap, 0, n1 - 1, next});
        return out;
    }
    if (n1 == 0) {
        out.push_back({Step::Remove, 0, n0 - 1, next});
        return out;
    }

    const auto &oldItems = old->store->items;
    const auto &newItems = next->store->items;
    std::vector<qint32> posNew(newItems.size(), -1);
    for (int r = 0; r < n1; ++r)
        posNew[next->rows[size_t(r)]] = r;
    std::vector<qint32> target(size_t(n0), -1);
    std::vector<char> hit(size_t(n1), 0);
    bool monotonic = true;
    int last = -1;
    for (int r = 0; r < n0; ++r) {
        const quint32 si = old->rows[size_t(r)];
        const qint64 ni = remap.empty() ? (si < newItems.size() ? qint64(si) : -1) : qint64(remap[si]);
        const int t = ni >= 0 ? posNew[size_t(ni)] : -1;
        target[size_t(r)] = t;
        if (t < 0)
            continue;
        hit[size_t(t)] = 1;
        if (t < last)
            monotonic = false;
        last = t;
    }

    if (monotonic) {
        const auto removed = runs(n0, [&](int r) { return target[size_t(r)] < 0; });
        const auto inserted = runs(n1, [&](int r) { return !hit[size_t(r)]; });
        if (int(removed.size() + inserted.size()) <= kMaxPreciseRuns && rowsIn(removed) + rowsIn(inserted) <= kMaxPreciseRows) {
            // removals, last run first, on the old store
            std::vector<quint32> cur = old->rows;
            for (auto it = removed.crbegin(); it != removed.crend(); ++it) {
                cur.erase(cur.begin() + it->first, cur.begin() + it->second + 1);
                out.push_back({Step::Remove, it->first, it->second, makeView(old->store, cur, next->hidden)});
            }
            // the survivors, now on the new store, and which of them changed on disk
            std::vector<quint32> surv;
            std::vector<char> changed;
            bool statOnly = true; // no changed entry turned from a file into a folder or back
            surv.reserve(size_t(n1));
            for (int r = 0; r < n0; ++r) {
                const int t = target[size_t(r)];
                if (t < 0)
                    continue;
                const quint32 ni = next->rows[size_t(t)];
                surv.push_back(ni);
                const Entry &was = oldItems[old->rows[size_t(r)]];
                changed.push_back(old->store != next->store && !was.sameData(newItems[ni]));
                statOnly = statOnly && (!changed.back() || was.isDir == newItems[ni].isDir);
            }
            const int ns = int(surv.size());
            const auto changedRuns = runs(ns, [&](int i) { return changed[size_t(i)] != 0; });
            if (old->store != next->store || !removed.empty()) {
                ViewPtr sv = makeView(next->store, surv, next->hidden);
                if (changedRuns.empty()) {
                    out.push_back({Step::Swap, 0, -1, sv});
                } else if (int(changedRuns.size()) > kMaxPreciseRuns) {
                    out.push_back({Step::Changed, 0, ns - 1, sv, statOnly});
                } else {
                    for (const auto &[a, b] : changedRuns)
                        out.push_back({Step::Changed, a, b, sv, statOnly});
                }
            }
            // insertions, first run first; rows of later runs are not in yet
            for (const auto &[a, b] : inserted) {
                std::vector<quint32> rows;
                rows.reserve(size_t(n1));
                for (int r = 0; r < n1; ++r) {
                    if (hit[size_t(r)] || r <= b)
                        rows.push_back(next->rows[size_t(r)]);
                }
                out.push_back({Step::Insert, a, b, makeView(next->store, std::move(rows), next->hidden)});
            }
            if (out.empty())
                out.push_back({Step::Swap, 0, -1, next});
            out.back().after = next; // same rows; the GUI must end on this exact View (the next update's base)
            return out;
        }
    }

    // many scattered changes (a batch of a big listing, a new sort or filter): resize at the tail, then one
    // sort-hint layout change. QML's DelegateModel answers VerticalSortHint by rebinding the delegates it has,
    // so the view keeps its scroll position and does O(visible) work instead of a reset's O(rebuild)
    // The resize must leave every row it does not add or remove as it was (views and QAbstractItemModelTester rely
    // on it); only the layout change may reorder them.
    if (n1 < n0) {
        // drop the tail of the old rows, still on the old store
        out.push_back({Step::Remove, n1, n0 - 1,
                       makeView(old->store, std::vector<quint32>(old->rows.cbegin(), old->rows.cbegin() + n1), next->hidden)});
    } else if (n1 > n0) {
        // the old rows in their old places, on the new store; a row whose entry is gone takes a new entry (one
        // dataChanged), then the rest of the new entries go at the tail
        std::vector<quint32> rows;
        rows.reserve(size_t(n1));
        int nextFree = 0;
        auto takeFree = [&] {
            while (hit[size_t(nextFree)])
                ++nextFree;
            hit[size_t(nextFree)] = 1;
            return next->rows[size_t(nextFree++)];
        };
        bool filled = false;
        for (int r = 0; r < n0; ++r) {
            const int t = target[size_t(r)];
            filled = filled || t < 0;
            rows.push_back(t >= 0 ? next->rows[size_t(t)] : takeFree());
        }
        if (filled)
            out.push_back({Step::Changed, 0, n0 - 1, makeView(next->store, rows, next->hidden)});
        while (int(rows.size()) < n1)
            rows.push_back(takeFree());
        out.push_back({Step::Insert, n0, n1 - 1, makeView(next->store, std::move(rows), next->hidden)});
    }
    out.push_back({Step::Layout, 0, n1 - 1, next});
    return out;
}

std::vector<Entry> listFolder(const QString &folder, const HideRules &rules, QString *error, std::vector<QString> *paths)
{
    std::vector<Entry> out;
    if (folder == QLatin1String(kRecentFolder)) {
        for (const RecentFile &r : readRecent(recentFile())) {
            const QByteArray native = QFile::encodeName(r.path);
            Entry e = makeEntry(QFileInfo(r.path).fileName(), false, rules);
            if (!statEntry(e, native.constData()))
                continue;
            out.push_back(std::move(e));
            if (paths)
                paths->push_back(r.path);
        }
        return out;
    }
    const QByteArray dirPath = QFile::encodeName(folder);
    DIR *d = opendir(dirPath.constData());
    if (!d) {
        if (error)
            *error = errno == EACCES || errno == EPERM ? QStringLiteral("denied") : QStringLiteral("not-found");
        return out;
    }
    while (const dirent *de = readdir(d)) {
        const char *n = de->d_name;
        if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)))
            continue;
        Entry e = makeEntry(QFile::decodeName(n), de->d_type == DT_DIR, rules);
        e.isLink = de->d_type == DT_LNK;
        statEntry(e, n, dirfd(d));
        out.push_back(std::move(e));
    }
    closedir(d);
    return out;
}

} // namespace erabu
