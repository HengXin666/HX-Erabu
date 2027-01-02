#include "SettingsRegistry.h"

#include <QSet>

namespace erabu {

namespace {

// Rows whose setting another area reads already. The registry names each row's area (owner); when that area's code
// reads the setting, it adds the row's key here and the row stops being marked as not yet in effect
const QSet<QString> &inEffectElsewhere()
{
    static const QSet<QString> keys{
        QStringLiteral("show-hidden"),         // Picker.showHidden (Ctrl+H) follows Prefs.show_hidden
        QStringLiteral("preview"),             // the preview pane (F3) follows Prefs.preview_pane
        // src/app/SettingsLinks.cpp (#69)
        QStringLiteral("archives-as-folders"), // Picker.archivesAsFolders
        QStringLiteral("folder-sizes"),        // each side's FolderModel.folderSizes
        QStringLiteral("confirm-recycle"),     // FileActions.confirmRecycle
        QStringLiteral("warn-extension"),      // FileActions.warnExtensionChange
        // qml/Main.qml (#69)
        QStringLiteral("status-chip"),         // SideView.statusShown
        QStringLiteral("new-tab"),             // newTabAsSet (Ctrl+T, the tab bar's "+")
        QStringLiteral("new-tab-folder"),
    };
    return keys;
}

QString fold(const QString &s)
{
    // to_lowercase plus width folding, so a full-width letter typed with an IME matches
    return s.normalized(QString::NormalizationForm_KC).toCaseFolded();
}

} // namespace

QList<const SettingsRowDef *> SettingsRegistry::rowsOf(const QString &page)
{
    QList<const SettingsRowDef *> out;
    for (const SettingsRowDef &r : rows())
        if (r.page == page && shown(r))
            out.append(&r);
    return out;
}

const SettingsRowDef *SettingsRegistry::row(const QString &key)
{
    for (const SettingsRowDef &r : rows())
        if (r.key == key)
            return &r;
    return nullptr;
}

QList<const SettingsRowDef *> SettingsRegistry::search(const QString &query)
{
    const QStringList words = fold(query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<const SettingsRowDef *> out;
    if (words.isEmpty())
        return out;
    for (const SettingsRowDef &r : rows()) {
        if (!shown(r))
            continue;
        QString all = r.title + u' ' + r.desc + u' ' + r.keywords.join(u' ');
        for (const auto &c : r.choices)
            all += u' ' + c.second;
        all = fold(all);
        if (std::all_of(words.begin(), words.end(), [&](const QString &w) { return all.contains(w); }))
            out.append(&r);
    }
    return out;
}

QStringList SettingsRegistry::settingsOf(const QString &page)
{
    QStringList out;
    for (const SettingsRowDef *r : rowsOf(page))
        if (!r->setting.isEmpty() && !out.contains(r->setting))
            out.append(r->setting);
    if (page == QLatin1String("Appearance") && !out.contains(QStringLiteral("background_opacity")))
        out.append(QStringLiteral("background_opacity")); // the background row holds the image and its opacity
    return out;
}

bool SettingsRegistry::inEffect(const SettingsRowDef &row)
{
    return row.owner.isEmpty() || inEffectElsewhere().contains(row.key);
}

bool SettingsRegistry::shown(const SettingsRowDef &row)
{
    // a row whose setting nothing reads yet is not drawn (#69: a switch that does nothing made the page look broken);
    // docs/arke-parity/home-settings.md lists them, each comes back once its area reads it (inEffectElsewhere)
    return row.notOnLinux.isEmpty() && inEffect(row);
}

QList<SettingsPageDef> SettingsRegistry::shownPages()
{
    QList<SettingsPageDef> out;
    for (const SettingsPageDef &p : pages())
        if (!rowsOf(p.id).isEmpty())
            out.append(p);
    return out;
}

} // namespace erabu
