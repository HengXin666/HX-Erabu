// Noise that the picker hides unless asked: build caches and dependency folders, matched by name
#pragma once

#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

namespace erabu {

class HideRules
{
public:
    HideRules();
    explicit HideRules(QStringList globs);
    bool hides(const QString &name) const;
    const QStringList &globs() const { return m_globs; }
    static QStringList defaults();

private:
    QStringList m_globs;
    QSet<QString> m_names;
    QList<QRegularExpression> m_patterns;
    void compile();
};

} // namespace erabu
