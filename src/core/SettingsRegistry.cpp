#include "SettingsRegistry.h"

#include <QSet>

namespace erabu {

namespace {

// Rows whose setting another area reads already. The registry names each row's area (owner); when that area's code
// reads the setting, it adds the row's key here and the row stops being marked as not yet in effect
const QSet<QString> &inEffectElsewhere()
{
    static const QSet<QString> keys{
        QStringLiteral("show-hidden"), // Picker.showHidden (Ctrl+H) follows Prefs.show_hidden
        QStringLiteral("preview"),     // the preview pane (F3) follows Prefs.preview_pane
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
        if (r.page == page && r.notOnLinux.isEmpty())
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
        if (!r.notOnLinux.isEmpty())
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

} // namespace erabu
