#include "SettingsLinks.h"

#include "Prefs.h"

namespace erabu {

void linkSettings(Prefs *prefs, const QList<SettingLink> &links)
{
    if (!prefs)
        return;
    const auto apply = [prefs, links](const QString &key) {
        for (const SettingLink &l : links)
            if (l.target && (key.isEmpty() || key == l.setting))
                l.target->setProperty(l.property.constData(), prefs->get(l.setting));
    };
    apply(QString());
    QObject::connect(prefs, &Prefs::changed, prefs, apply);
}

} // namespace erabu
