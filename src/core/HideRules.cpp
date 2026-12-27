#include "HideRules.h"

#include <algorithm>

namespace erabu {

QStringList HideRules::defaults()
{
    return {QStringLiteral("node_modules"), QStringLiteral("__pycache__"), QStringLiteral(".cache"),
            QStringLiteral(".venv"),        QStringLiteral(".mypy_cache"),  QStringLiteral(".pytest_cache"),
            QStringLiteral(".ruff_cache"),  QStringLiteral(".gradle"),      QStringLiteral(".tox"),
            QStringLiteral("*.pyc"),        QStringLiteral("*.o"),          QStringLiteral(".DS_Store"),
            QStringLiteral("Thumbs.db")};
}

HideRules::HideRules() : m_globs(defaults()) { compile(); }

HideRules::HideRules(QStringList globs) : m_globs(std::move(globs)) { compile(); }

void HideRules::compile()
{
    for (const QString &g : m_globs) {
        if (g.contains(QLatin1Char('*')) || g.contains(QLatin1Char('?')))
            m_patterns.append(QRegularExpression(
                QRegularExpression::wildcardToRegularExpression(g, QRegularExpression::NonPathWildcardConversion)));
        else
            m_names.insert(g);
    }
}

bool HideRules::hides(const QString &name) const
{
    if (m_names.contains(name))
        return true;
    return std::any_of(m_patterns.cbegin(), m_patterns.cend(),
                       [&](const QRegularExpression &re) { return re.match(name).hasMatch(); });
}

} // namespace erabu
