#include "PaletteModel.h"

#include "Commands.h"
#include "FuzzyRank.h"
#include "Prefs.h"

#include <QDir>
#include <QQmlEngine>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStandardPaths>

namespace erabu {

namespace {
PaletteModel *g_PaletteModel = nullptr;
}

PaletteModel *PaletteModel::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(g_PaletteModel, QJSEngine::CppOwnership);
    return g_PaletteModel;
}

void PaletteModel::setInstance(PaletteModel *m) { g_PaletteModel = m; }

namespace {
constexpr int kMaxRows = 8;      // MAX_ROWS, palette.rs:38-39
constexpr int kCommandRows = 10; // COMMAND_ROWS, palette.rs:40-41
constexpr int kRecentMax = 50;   // RECENT_MAX, settings.rs:49-50

// marks inside [from, to), rebased to from (clip, palette.rs:490-502)
QVariantList clip(const QList<QPair<int, int>> &marks, int from, int to)
{
    QVariantList out;
    for (const auto &[a, b] : marks) {
        const int s = std::max(a, from), e = std::min(b, to);
        if (s < e)
            out.append(QVariantList{s - from, e - from});
    }
    return out;
}

// what a path is shown as (arke_core::path::shown_text): the home folder as ~
QString shown(const QString &path)
{
    return path;
}
} // namespace

PaletteModel::PaletteModel(Prefs *prefs, Commands *commands, const QString &sessionFile, QObject *parent)
    : QAbstractListModel(parent)
    , m_prefs(prefs)
    , m_commands(commands)
    , m_session(sessionFile, 1, {QStringLiteral("recent")}, QStringLiteral("version"))
{
    const auto loaded = m_session.load();
    for (const QJsonValue &v : loaded.data.value(QStringLiteral("recent")).toArray())
        if (v.isString() && !m_recent.contains(v.toString()))
            m_recent.append(v.toString());
    connect(m_commands, &Commands::keysChanged, this, [this] { if (commandMode()) rebuild(); });
    connect(m_commands, &Commands::availableChanged, this, [this] { if (commandMode()) rebuild(); });
    rebuild();
}

QString PaletteModel::defaultSessionFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/hx-erabu/session.json");
}

bool PaletteModel::looksLikePath(const QString &query)
{
    // not the search box's filters (index_query.rs has_filter_syntax: ext: size: dm: type: file: folder: content:)
    static const QRegularExpression filter(QStringLiteral("(^|\\s)(ext|size|dm|datemodified|type|file|folder|content):"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (filter.match(query).hasMatch())
        return false;
    return query.contains(u':') || query.contains(u'\\') || query.contains(u'/') || query.startsWith(u'%')
        || query.startsWith(u'~') || query.startsWith(u'.');
}

bool PaletteModel::webAddress(const QString &query)
{
    // web_address (core/remote.rs:123-133): http(s):// without a user name
    static const QRegularExpression web(QStringLiteral("^https?://[^@/\\s]+(/|$)"), QRegularExpression::CaseInsensitiveOption);
    return web.match(query.trimmed()).hasMatch();
}

QPair<int, int> PaletteModel::splitLabel(const QString &label)
{
    QString trimmed = label;
    while (trimmed.endsWith(u'/') || trimmed.endsWith(u'\\'))
        trimmed.chop(1);
    const int i = std::max(int(trimmed.lastIndexOf(u'/')), int(trimmed.lastIndexOf(u'\\')));
    if (i >= 0 && i + 1 < trimmed.size())
        return {i + 1, i};
    return {0, 0};
}

int PaletteModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant PaletteModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    const bool command = r.source == QLatin1String("command");
    const auto [nameAt, parentEnd] = command ? QPair<int, int>{0, 0} : splitLabel(r.label);
    switch (role) {
    case LabelRole: return r.label;
    case NameRole: return r.label.mid(nameAt);
    case ParentRole: // the parent folder, dimmer, truncated first (row_text, palette.rs:454-476)
        return parentEnd > 0 ? r.label.left(parentEnd) : QString();
    case NameMarksRole: return clip(r.marks, nameAt, int(r.label.size()));
    case ParentMarksRole: return clip(r.marks, 0, parentEnd);
    case SourceRole: return r.source;
    case TagRole: {
        // commands show their key where the others show what kind of place they are (render_row, palette.rs:300-310)
        if (command)
            return r.key;
        if (r.source == QLatin1String("current")) return tr("在当前文件夹打开新标签页"); // palette.current
        if (r.source == QLatin1String("typed")) return tr("前往此路径");               // palette.typed
        if (r.source == QLatin1String("tab")) return tr("切换到标签页");                // palette.tab
        if (r.source == QLatin1String("recent")) return tr("最近");                     // palette.recent
        if (r.source == QLatin1String("place")) return tr("常用位置");                  // palette.place
        if (r.source == QLatin1String("workspace")) return tr("工作区");                // palette.workspace
        return QString();
    }
    case IconRole: {
        if (!r.icon.isEmpty())
            return r.icon;
        // Icon::Plus, ArrowRight, ViewList, Refresh, Drive, Workspaces, Menu (palette.rs:295-303)
        static const QHash<QString, QString> icons{{QStringLiteral("current"), QStringLiteral("plus")},
                                                   {QStringLiteral("typed"), QStringLiteral("arrow-right")},
                                                   {QStringLiteral("tab"), QStringLiteral("list")},
                                                   {QStringLiteral("recent"), QStringLiteral("refresh-cw")},
                                                   {QStringLiteral("place"), QStringLiteral("hard-drive")},
                                                   {QStringLiteral("workspace"), QStringLiteral("layers")},
                                                   {QStringLiteral("command"), QStringLiteral("list")}};
        return icons.value(r.source);
    }
    case TargetRole: return r.target;
    case CommandIdRole: return r.command;
    }
    return {};
}

QHash<int, QByteArray> PaletteModel::roleNames() const
{
    return {{LabelRole, "label"},   {NameRole, "name"},     {ParentRole, "parentText"}, {NameMarksRole, "nameMarks"},
            {ParentMarksRole, "parentMarks"}, {SourceRole, "source"}, {TagRole, "tag"}, {IconRole, "icon"},
            {TargetRole, "target"}, {CommandIdRole, "commandId"}};
}

void PaletteModel::setQuery(const QString &q)
{
    if (q == m_query)
        return;
    m_query = q;
    emit queryChanged();
    rebuild();
}

void PaletteModel::setHighlighted(int i)
{
    i = std::clamp(i, 0, std::max(0, int(m_rows.size()) - 1));
    if (i == m_highlighted)
        return;
    m_highlighted = i;
    emit highlightedChanged();
}

void PaletteModel::setCurrent(const QString &c)
{
    if (c == m_current)
        return;
    m_current = c;
    emit currentChanged();
    rebuild();
}

void PaletteModel::setPlaces(const QVariantList &p)
{
    if (p == m_places)
        return;
    m_places = p;
    emit placesChanged();
    rebuild();
}

void PaletteModel::setTabs(const QVariantList &t)
{
    if (t == m_tabs)
        return;
    m_tabs = t;
    emit tabsChanged();
    rebuild();
}

void PaletteModel::visited(const QString &folder)
{
    if (folder.isEmpty() || !folder.startsWith(u'/') || !m_prefs->get(QStringLiteral("remember_folders")).toBool())
        return;
    if (!m_recent.isEmpty() && m_recent.first() == folder)
        return;
    m_recent.removeAll(folder);
    m_recent.prepend(folder);
    while (m_recent.size() > kRecentMax)
        m_recent.removeLast();
    saveRecent();
    emit recentChanged();
}

void PaletteModel::forgetRecent()
{
    m_recent.clear();
    saveRecent();
    emit recentChanged();
    rebuild();
}

void PaletteModel::saveRecent()
{
    m_session.save(QJsonObject{{QStringLiteral("recent"), QJsonArray::fromStringList(m_recent)}});
}

void PaletteModel::up() { setHighlighted(m_highlighted - 1); }
void PaletteModel::down() { setHighlighted(m_highlighted + 1); }

QVariantMap PaletteModel::choose(bool split)
{
    if (m_highlighted < 0 || m_highlighted >= m_rows.size())
        return {};
    const Row &r = m_rows.at(m_highlighted);
    if (r.source == QLatin1String("command")) {
        emit chosen(r.source, r.command, split);
        m_commands->run(r.command);
    } else {
        emit chosen(r.source, r.target, split);
    }
    return {{QStringLiteral("source"), r.source}, {QStringLiteral("target"), r.target}, {QStringLiteral("command"), r.command}};
}

void PaletteModel::rebuild()
{
    beginResetModel();
    m_rows.clear();
    const QString q = m_query.trimmed();
    if (q.startsWith(u'>')) {
        // refresh_commands (palette.rs:183-211): the commands matching the rest, the recently run first
        const QVariantList commands = m_commands->paletteCommands();
        QStringList labels;
        for (const QVariant &c : commands)
            labels.append(c.toMap().value(QStringLiteral("name")).toString());
        const auto ranked = rankPaths(labels, q.mid(1).trimmed());
        for (const RankedMatch &m : ranked) {
            if (m_rows.size() >= kCommandRows)
                break;
            const QVariantMap c = commands.at(m.index).toMap();
            m_rows.append({labels.at(m.index), QStringLiteral("command"), {}, {}, c.value(QStringLiteral("id")).toString(),
                           c.value(QStringLiteral("key")).toString(), m.highlights});
        }
    } else {
        // refresh (palette.rs:213-270)
        if (q.isEmpty()) {
            if (!m_current.isEmpty())
                m_rows.append({shown(m_current), QStringLiteral("current"), {}, m_current, {}, {}, {}});
        } else if (webAddress(q)) {
            m_rows.append({q, QStringLiteral("typed"), QStringLiteral("globe"), q, {}, {}, {}});
        } else if (looksLikePath(q)) {
            // resolve_input: ~ is the home folder, a relative path is under the current folder
            QString p = q;
            if (p == QLatin1String("~") || p.startsWith(QLatin1String("~/")))
                p = QDir::homePath() + p.mid(1);
            else if (!p.startsWith(u'/') && !m_current.isEmpty())
                p = QDir(m_current).filePath(p);
            p = QDir::cleanPath(p);
            m_rows.append({shown(p), QStringLiteral("typed"), {}, p, {}, {}, {}});
        }
        // the candidates: other tabs, recent folders (not the current one), places; each label once
        struct Cand { QString label, source, icon, target; };
        QList<Cand> cands;
        const auto push = [&](const QString &label, const QString &source, const QString &icon, const QString &target) {
            for (const Cand &c : cands)
                if (c.label == label)
                    return;
            cands.append({label, source, icon, target});
        };
        for (const QVariant &t : m_tabs) {
            const QVariantMap m = t.toMap();
            push(shown(m.value(QStringLiteral("path")).toString()), QStringLiteral("tab"), {},
                 m.value(QStringLiteral("index")).toString());
        }
        for (const QString &r : m_recent)
            if (r != m_current)
                push(shown(r), QStringLiteral("recent"), {}, r);
        for (const QVariant &v : m_places) {
            const QVariantMap m = v.toMap();
            const QString path = m.value(QStringLiteral("path")).toString();
            push(path, QStringLiteral("place"), m.value(QStringLiteral("icon")).toString(), path);
        }
        QStringList labels;
        for (const Cand &c : cands)
            labels.append(c.label);
        for (const RankedMatch &m : rankPaths(labels, q)) {
            if (m_rows.size() >= kMaxRows)
                break;
            const Cand &c = cands.at(m.index);
            m_rows.append({c.label, c.source, c.icon, c.target, {}, {}, m.highlights});
        }
    }
    endResetModel();
    emit rowsChanged();
    m_highlighted = 0;
    emit highlightedChanged();
}

} // namespace erabu
