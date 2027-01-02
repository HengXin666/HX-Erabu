#include "Prefs.h"

#include "SettingsRegistry.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlEngine>
#include <QSaveFile>

namespace erabu {

namespace {
Prefs *g_instance = nullptr;
}

Prefs::Prefs(const QString &file, QObject *parent)
    : QQmlPropertyMap(this, parent)
    , m_store(file)
{
    // once: a settings.json the welcome page's old Windows/Finder presets wrote new_tab = "home" into (they no longer
    // do, Prefs.cpp presetTable) opens new tabs on the home folder instead, the owner's default (user's own, #69). The
    // file cannot say whether the preset or the owner chose it, so it is moved either way; Settings can set it again.
    if (m_store.value(QStringLiteral("new_tab")).toString() == QLatin1String("home")) {
        m_store.set(QStringLiteral("new_tab"), QStringLiteral("folder"));
        m_store.set(QStringLiteral("new_tab_folder"), QString());
        m_migrated = true;
    }
    for (const SettingSpec &s : SettingsStore::specs())
        insert(s.key, m_store.value(s.key));
    m_save.setSingleShot(true);
    m_save.setInterval(500); // SAVE_DELAY
    connect(&m_save, &QTimer::timeout, this, [this] {
        if (!m_store.save() && !m_store.readOnly())
            qWarning("hx-erabu: could not write %s", qPrintable(m_store.path()));
    });
    if (m_migrated)
        m_save.start();
}

Prefs::~Prefs()
{
    flush();
    if (g_instance == this)
        g_instance = nullptr;
}

Prefs *Prefs::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(g_instance, QJSEngine::CppOwnership);
    return g_instance;
}

void Prefs::setInstance(Prefs *p) { g_instance = p; }
Prefs *Prefs::instance() { return g_instance; }

void Prefs::flush()
{
    if (m_save.isActive()) {
        m_save.stop();
        m_store.save();
    }
}

void Prefs::publish(const QStringList &keys)
{
    if (keys.isEmpty())
        return;
    for (const QString &k : keys) {
        insert(k, m_store.value(k));
        emit valueChanged(k, m_store.value(k));
        emit changed(k);
    }
    emit anyChanged();
    m_save.start();
}

QVariant Prefs::updateValue(const QString &key, const QVariant &input)
{
    // QML wrote the property: keep what the store takes, refuse the rest (the property snaps back)
    if (!m_store.set(key, input))
        return m_store.value(key);
    const QVariant v = m_store.value(key);
    QMetaObject::invokeMethod(this, [this, key] {
        emit changed(key);
        emit anyChanged();
    }, Qt::QueuedConnection);
    m_save.start();
    return v;
}

bool Prefs::set(const QString &key, const QVariant &value)
{
    if (!m_store.set(key, value))
        return false;
    publish({key});
    return true;
}

QVariant Prefs::defaultOf(const QString &key) const
{
    const SettingSpec *s = SettingsStore::spec(key);
    return s ? s->def.toVariant() : QVariant();
}

void Prefs::reset(const QString &key)
{
    if (m_store.reset(key))
        publish({key});
}

QStringList Prefs::resetPage(const QString &page)
{
    QStringList changed;
    for (const QString &k : SettingsRegistry::settingsOf(page)) {
        const SettingSpec *s = SettingsStore::spec(k);
        if (s && !s->userData && !s->system && m_store.reset(k))
            changed.append(k);
    }
    publish(changed);
    return changed;
}

int Prefs::changedOn(const QString &page) const
{
    int n = 0;
    for (const QString &k : SettingsRegistry::settingsOf(page)) {
        const SettingSpec *s = SettingsStore::spec(k);
        n += s && !s->userData && !s->system && !m_store.isDefault(k);
    }
    return n;
}

QStringList Prefs::resetAll()
{
    const QStringList changed = m_store.resetAll();
    publish(changed);
    return changed;
}

QVariant Prefs::snapshot() const
{
    return m_store.exportJson().toVariantMap();
}

void Prefs::restore(const QVariant &snapshot)
{
    publish(m_store.importJson(QJsonObject::fromVariantMap(snapshot.toMap()), nullptr));
}

void Prefs::setInList(const QString &key, const QString &item, bool in)
{
    QStringList l = m_store.value(key).toStringList();
    if (in == l.contains(item))
        return;
    if (in)
        l.append(item);
    else
        l.removeAll(item);
    set(key, l);
}

bool Prefs::inList(const QString &key, const QString &item) const
{
    return m_store.value(key).toStringList().contains(item);
}

QString Prefs::exportTo(const QString &dir)
{
    // backup.file_stem_dated: "HX-Erabu 设置 2027-01-01.json", a number added while one is there
    const QString stem = QStringLiteral("HX-Erabu 设置 ") + QDate::currentDate().toString(Qt::ISODate);
    QString path = QDir(dir).filePath(stem + QStringLiteral(".json"));
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = QDir(dir).filePath(stem + QStringLiteral(" (%1).json").arg(n));
    QSaveFile f(path);
    if (!QDir().mkpath(dir) || !f.open(QIODevice::WriteOnly))
        return {};
    f.write(QJsonDocument(m_store.exportJson()).toJson());
    return f.commit() ? path : QString();
}

QVariantMap Prefs::importFrom(const QString &file)
{
    QFile f(file);
    if (!f.exists())
        return {{QStringLiteral("error"), QStringLiteral("文件不存在")}}; // backup.missing
    if (!f.open(QIODevice::ReadOnly))
        return {{QStringLiteral("error"), f.errorString()}};
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (!doc.isObject())
        return {{QStringLiteral("error"), QStringLiteral("这不是 JSON 文件")}}; // backup.not_json
    const QVariant before = snapshot();
    QString error;
    const QStringList changed = m_store.importJson(doc.object(), &error);
    if (!error.isEmpty())
        return {{QStringLiteral("error"), error}};
    publish(changed);
    return {{QStringLiteral("changed"), changed}, {QStringLiteral("undo"), before}};
}

namespace {

struct PresetItem
{
    const char *key;
    QVariant value;
};

// onboarding.rs EXPLORER :81-97, COMMANDER :100-116, OPUS :118-126, FINDER :129-145. Sort(Name, false) is sort_by +
// sort_descending; ExtensionColumn / TypeColumn / AttributesColumn (show_extension, show_type, show_attributes) are the
// file list's columns, not in settings.json here, so they are left out. Explorer's and Finder's new_tab = Home and
// start_location = Home page are left out too: the owner's HX-Erabu opens folders, never the Home page (#69)
const QList<QPair<QString, QList<PresetItem>>> &presetTable()
{
    using I = QList<PresetItem>;
    static const QList<QPair<QString, I>> t{
        {QStringLiteral("explorer"),
         I{{"single_click", false}, {"folders", QStringLiteral("first")}, {"sort_by", QStringLiteral("name")},
           {"sort_descending", false}, {"default_view", QStringLiteral("details")}, {"show_hidden", false},
           {"show_extensions", true}, {"full_dates", true}, {"decimal_sizes", false},
           {"tab_layout", QStringLiteral("horizontal")}, {"nav_scope", QStringLiteral("within_tab")},
           {"sidebar_follow", false}, {"show_checkboxes", false}, {"confirm_recycle", false}}},
        {QStringLiteral("commander"),
         I{{"single_click", false}, {"folders", QStringLiteral("always_first")}, {"sort_by", QStringLiteral("name")},
           {"sort_descending", false}, {"default_view", QStringLiteral("details")}, {"show_hidden", false},
           {"show_extensions", false}, {"full_dates", true}, {"decimal_sizes", false},
           {"tab_layout", QStringLiteral("horizontal")}, {"new_tab", QStringLiteral("current_folder")},
           {"confirm_recycle", true}, {"drag_default", QStringLiteral("copy")}}},
        {QStringLiteral("opus"),
         I{{"single_click", false}, {"folders", QStringLiteral("always_first")}, {"sort_by", QStringLiteral("name")},
           {"sort_descending", false}, {"default_view", QStringLiteral("details")}, {"show_extensions", true},
           {"full_dates", true}, {"tab_layout", QStringLiteral("horizontal")}}},
        {QStringLiteral("finder"),
         I{{"single_click", false}, {"folders", QStringLiteral("mixed")}, {"sort_by", QStringLiteral("name")},
           {"sort_descending", false}, {"default_view", QStringLiteral("icons")}, {"show_hidden", false},
           {"hide_dotfiles", true}, {"show_extensions", false}, {"full_dates", false}, {"decimal_sizes", true},
           {"folder_sizes", false}, {"tab_layout", QStringLiteral("horizontal")}, {"confirm_recycle", false}}},
    };
    return t;
}

} // namespace

QVariantList Prefs::presets()
{
    // Source::label (onboarding.rs:43-52): product names stay as they are
    static const QHash<QString, QString> labels{{QStringLiteral("explorer"), QStringLiteral("Windows 文件资源管理器")},
                                                {QStringLiteral("commander"), QStringLiteral("Total / Double Commander")},
                                                {QStringLiteral("opus"), QStringLiteral("Directory Opus / XYplorer")},
                                                {QStringLiteral("finder"), QStringLiteral("macOS Finder")}};
    QVariantList out;
    for (const auto &[id, items] : presetTable()) {
        QVariantMap values;
        for (const PresetItem &i : items)
            values.insert(QString::fromLatin1(i.key), i.value);
        out.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("label"), labels.value(id)},
                               {QStringLiteral("values"), values}});
    }
    return out;
}

QStringList Prefs::applyPreset(const QString &id)
{
    QStringList changed;
    for (const auto &[pid, items] : presetTable()) {
        if (pid != id)
            continue;
        for (const PresetItem &i : items) {
            const QString key = QString::fromLatin1(i.key);
            if (get(key) == i.value)
                continue;
            if (set(key, i.value))
                changed.append(key);
        }
    }
    return changed;
}

} // namespace erabu

