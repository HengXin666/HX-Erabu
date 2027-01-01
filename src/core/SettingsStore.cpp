#include "SettingsStore.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>

namespace erabu {

namespace {

using K = SettingSpec::Kind;

SettingSpec b(const char *key, bool def, int line) { return {QString::fromLatin1(key), K::Bool, def, {}, 0, 0, line}; }
SettingSpec i(const char *key, int def, int lo, int hi, int line)
{
    return {QString::fromLatin1(key), K::Int, def, {}, lo, hi, line};
}
SettingSpec e(const char *key, QStringList choices, int line)
{
    return {QString::fromLatin1(key), K::Enum, choices.first(), choices, 0, 0, line};
}
// an enum whose default is not its first choice (HX-Erabu's own default where the owner asked for one)
SettingSpec ed(const char *key, QStringList choices, const char *def, int line)
{
    return {QString::fromLatin1(key), K::Enum, QString::fromLatin1(def), choices, 0, 0, line};
}
SettingSpec s(const char *key, int line) { return {QString::fromLatin1(key), K::String, QString(), {}, 0, 0, line}; }
SettingSpec os(const char *key, int line) { return {QString::fromLatin1(key), K::OptString, QJsonValue(), {}, 0, 0, line}; }
SettingSpec list(const char *key, int line, bool user = false)
{
    SettingSpec r{QString::fromLatin1(key), K::List, QJsonArray(), {}, 0, 0, line};
    r.userData = user;
    return r;
}
SettingSpec map(const char *key, int line, bool user = false)
{
    SettingSpec r{QString::fromLatin1(key), K::Map, QJsonObject(), {}, 0, 0, line};
    r.userData = user;
    return r;
}
SettingSpec sys(SettingSpec r)
{
    r.system = true;
    return r;
}

QStringList l(std::initializer_list<const char *> v)
{
    QStringList out;
    for (const char *x : v)
        out.append(QString::fromLatin1(x));
    return out;
}

// Settings::default (crates/app/src/settings.rs:1498-1678), the fields HX-Erabu has a use or a Linux meaning for, in
// Arke's order. The sidebar's own arrangement (pinned, place_order, sidebar_order ...), the session (tabs, windows) and
// Windows-only fields (taskbar pins, mft_list, redirection guard, Win+E, the Start menu, fast_copy / fast_recycle) are
// not settings of HX-Erabu (docs/arke-parity/home-settings.md says where each went)
QList<SettingSpec> makeSpecs()
{
    QList<SettingSpec> v{
        b("recycle_pinned", true, 1506),
        e("tab_layout", l({"vertical", "horizontal"}), 1507),
        // Arke's default is own_row; HX-Erabu puts the tabs in the title bar so the files have the room (#69)
        ed("tab_strip_place", l({"own_row", "title_bar"}), "title_bar", 1508),
        b("one_tab_per_folder", true, 1509),
        b("double_click_closes_tab", false, 1510),
        // the owner's own default (#69, over Arke's go_to_folder): a new tab opens a folder, new_tab_folder, and with none
        // chosen the home folder; Home itself stays one click away in the sidebar
        {QStringLiteral("new_tab"), K::Enum, QStringLiteral("folder"), l({"go_to_folder", "home", "current_folder", "folder"}), 0, 0, 1511},
        os("new_tab_folder", 1512),
        e("last_tab", l({"close_window", "home"}), 1513),
        e("density", l({"standard", "compact", "comfortable"}), 1514),
        b("preview_pane", false, 1515),
        s("external_preview", 1516),
        e("search_default", l({"here", "subfolders", "computer"}), 1518),
        b("global_search", false, 1519),
        b("search_network_auto", true, 1521),
        list("search_excluded", 1524, true),
        b("search_skip_build_dirs", false, 1526),
        b("search_history", true, 1527),
        b("remember_folders", true, 1528),
        b("remember_commands", true, 1529),
        b("home_recent_files", true, 1530),
        list("home_hidden", 1531),  // "favorites" | "drives" | "network" (HomePart::key, settings.rs:139-148)
        list("home_folded", 1532),  // the parts folded to their heading (home.rs:11-14)
        e("theme", l({"system", "light", "dark"}), 1542),
        {QStringLiteral("accent"), K::Color, QStringLiteral("arke"), l({"arke", "windows"}), 0, 0, 1543},
        {QStringLiteral("tint"), K::Color, QStringLiteral("none"), l({"none", "accent", "paper", "white"}), 0, 0, 1544},
        e("dark_shade", l({"black", "gray", "pure"}), 1546),
        e("file_icons", l({"arke", "system"}), 1547),
        b("sidebar_collapsed", false, 1548),
        b("sidebar_peek", false, 1549),
        b("sidebar_peek_edge", false, 1550),
        b("sidebar_follow", false, 1551),
        s("font", 1564),
        i("font_weight", 400, 100, 600, 1565),
        {QStringLiteral("text_size"), K::OptInt, QJsonValue(), {}, 90, 225, 1566},
        os("background_image", 1567),
        i("background_opacity", 20, 5, 100, 1568),
        i("ui_scale", 100, 80, 150, 1569),
        b("show_hidden", false, 1572),
        e("start_location", l({"home", "last_folder", "last_session", "home_page", "folder"}), 1573),
        os("start_folder", 1574),
        b("show_extensions", true, 1576),
        b("show_thumbnails", true, 1577),
        b("network_thumbnails", true, 1578),
        b("status_marks", true, 1579),
        b("tags_on", true, 1581),
        e("sort_by", l({"name", "modified", "type", "size", "created"}), 1583),
        b("sort_descending", false, 1584),
        e("folders", l({"first", "always_first", "mixed"}), 1585),
        e("default_view", l({"details", "icons", "columns", "photos", "list"}), 1586),
        i("default_icon_size", 88, 48, 256, 1587), // IconSize(u16), the edge of a tile's picture (explorer/icons.rs:29-31)
        b("remember_folder_views", true, 1588),
        sys(b("keep_running", true, 1589)),
        sys(b("open_folders_in_arke", false, 1590)),
        b("single_window", true, 1592),
        e("nav_scope", l({"across_tabs", "within_tab"}), 1593),
        b("swipe_nav", true, 1594),
        e("drag_default", l({"explorer", "copy"}), 1598),
        b("confirm_recycle", false, 1599),
        b("warn_extension_change", true, 1600),
        b("queue_same_drive", true, 1601),
        b("verify_copies", false, 1602),
        s("external_copy", 1603),
        b("double_click_up", false, 1604),
        b("folder_sizes", true, 1605),
        b("hide_dotfiles", true, 1607), // cfg!(unix)
        b("show_protected", false, 1608),
        b("single_click", false, 1609),
        b("point_to_select", true, 1610),
        b("archives_as_folders", false, 1611),
        b("full_dates", false, 1612),
        b("decimal_sizes", false, 1634),
        b("kb_sizes", false, 1635),
        sys(b("tray_icon", true, 1636)),
        list("menu_hidden", 1637, true),
        list("menu_order", 1638, true),
        list("menu_layout", 1639, true),    // Settings › Context menu order (menu_layout.rs tokens); menu-ops reads it
        list("commands", 1641, true),
        b("expand_more_options", false, 1647),
        e("copy_path_style", l({"quoted", "plain", "slash"}), 1648),
        map("shortcuts", 1651, true),        // command id -> its keys, only the changed ones (commands.rs:13-16)
        list("recent_commands", 1652),       // the palette's recently run commands, newest first (commands.rs:79-80)
        b("whats_new_auto", true, 1660),
        list("open_with_extra", 1663, true),
        b("show_checkboxes", false, 1664),
        b("status_chip", true, 1665),
        b("group_rows", false, 1666),
        b("details_tree", false, 1669),
        sys(b("autostart", false, 1670)),
        b("onboarding_done", false, 1673),
        b("onboarding_offered", false, 1674),
    };
    return v;
}

} // namespace

const QList<SettingSpec> &SettingsStore::specs()
{
    static const QList<SettingSpec> all = makeSpecs();
    return all;
}

const SettingSpec *SettingsStore::spec(const QString &key)
{
    for (const SettingSpec &s : specs())
        if (s.key == key)
            return &s;
    return nullptr;
}

QJsonValue SettingsStore::normalize(const SettingSpec &s, const QJsonValue &v)
{
    switch (s.kind) {
    case K::Bool:
        return v.isBool() ? v : QJsonValue(QJsonValue::Undefined);
    case K::Int:
        if (!v.isDouble())
            return QJsonValue::Undefined;
        return std::clamp(v.toInt(), s.min, s.max);
    case K::OptInt:
        if (v.isNull())
            return QJsonValue::Null;
        if (!v.isDouble())
            return QJsonValue::Undefined;
        return std::clamp(v.toInt(), s.min, s.max);
    case K::String:
        return v.isString() ? v : QJsonValue(QJsonValue::Undefined);
    case K::OptString:
        if (v.isNull() || (v.isString() && v.toString().isEmpty()))
            return QJsonValue::Null;
        return v.isString() ? v : QJsonValue(QJsonValue::Undefined);
    case K::Enum: {
        const QString t = v.toString();
        return s.choices.contains(t) ? QJsonValue(t) : QJsonValue(QJsonValue::Undefined);
    }
    case K::Color: {
        // "arke" | "windows" | "#rrggbb" (Accent::from, settings.rs:337-344); anything else reads as the default
        const QString t = v.toString().trimmed().toLower();
        if (s.choices.contains(t))
            return t;
        static const QRegularExpression hex(QStringLiteral("^#?([0-9a-f]{6}|[0-9a-f]{3})$"));
        const auto m = hex.match(t);
        if (!m.hasMatch())
            return QJsonValue::Undefined;
        QString d = m.captured(1);
        if (d.size() == 3)
            d = QString(d[0]) + d[0] + d[1] + d[1] + d[2] + d[2];
        return u'#' + d;
    }
    case K::List:
        return v.isArray() ? v : QJsonValue(QJsonValue::Undefined);
    case K::Map:
        return v.isObject() ? v : QJsonValue(QJsonValue::Undefined);
    }
    return QJsonValue::Undefined;
}

SettingsStore::SettingsStore(QString file)
    : m_file(std::move(file), schema,
             [] {
                 QStringList keys;
                 for (const SettingSpec &s : specs())
                     keys.append(s.key);
                 return keys;
             }(),
             QStringLiteral("version"))
{
    const auto loaded = m_file.load();
    m_readOnly = loaded.status == hxui::update::StateFile::Status::Newer;
    m_firstRun = loaded.status == hxui::update::StateFile::Status::Missing;
    if (m_readOnly)
        qWarning("hx-erabu: %s is from a newer HX-Erabu (version %d); settings are not saved", qPrintable(m_file.path()),
                 loaded.version);
    for (const SettingSpec &s : specs()) {
        if (!loaded.data.contains(s.key))
            continue;
        const QJsonValue v = normalize(s, loaded.data.value(s.key));
        if (v.isUndefined())
            qWarning("hx-erabu: settings: %s has a value this version doesn't know; using the default", qPrintable(s.key));
        else if (v != s.def)
            m_values.insert(s.key, v);
    }
}

QString SettingsStore::defaultFile()
{
    // HX_ERABU_SETTINGS: another file (the shots and --self-test keep the user's settings out of them)
    if (const QString f = qEnvironmentVariable("HX_ERABU_SETTINGS"); !f.isEmpty())
        return f;
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/hx-erabu/settings.json");
}

QJsonValue SettingsStore::json(const QString &key) const
{
    if (m_values.contains(key))
        return m_values.value(key);
    const SettingSpec *s = spec(key);
    return s ? s->def : QJsonValue();
}

QVariant SettingsStore::value(const QString &key) const
{
    return json(key).toVariant();
}

bool SettingsStore::set(const QString &key, const QVariant &value)
{
    const SettingSpec *s = spec(key);
    if (!s)
        return false;
    QJsonValue v = normalize(*s, QJsonValue::fromVariant(value));
    if (v.isUndefined())
        return false;
    if (v == json(key))
        return false;
    if (v == s->def)
        m_values.remove(key);
    else
        m_values.insert(key, v);
    return true;
}

bool SettingsStore::isDefault(const QString &key) const
{
    return !m_values.contains(key);
}

bool SettingsStore::reset(const QString &key)
{
    if (!m_values.contains(key))
        return false;
    m_values.remove(key);
    return true;
}

QStringList SettingsStore::changedKeys() const
{
    return m_values.keys();
}

QStringList SettingsStore::resetAll()
{
    QStringList changed;
    for (const SettingSpec &s : specs()) {
        if (s.userData || s.system || !m_values.contains(s.key))
            continue;
        m_values.remove(s.key);
        changed.append(s.key);
    }
    return changed;
}

QJsonObject SettingsStore::exportJson() const
{
    QJsonObject o = m_values;
    o.insert(QLatin1String(exportMark), true);
    o.insert(QStringLiteral("version"), schema);
    return o;
}

QStringList SettingsStore::importJson(const QJsonObject &o, QString *error)
{
    if (!o.value(QLatin1String(exportMark)).toBool() && !o.value(QLatin1String(arkeExportMark)).toBool()) {
        if (error)
            *error = QStringLiteral("这不是 HX-Erabu 的设置备份"); // backup.not_arke
        return {};
    }
    QStringList changed;
    for (const SettingSpec &s : specs()) {
        // a key the backup leaves out is at its default there
        const QJsonValue v = o.contains(s.key) ? normalize(s, o.value(s.key)) : s.def;
        if (v.isUndefined() || v == json(s.key))
            continue;
        if (v == s.def)
            m_values.remove(s.key);
        else
            m_values.insert(s.key, v);
        changed.append(s.key);
    }
    return changed;
}

bool SettingsStore::save()
{
    if (m_readOnly)
        return false;
    return m_file.save(m_values);
}

} // namespace erabu
