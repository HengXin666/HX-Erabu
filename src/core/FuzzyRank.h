// Fuzzy ranking of a short list (Arke's rank_paths, crates/core/src/filter.rs:200-234, on nucleo in path mode): the
// query is words split on spaces, each matched as letters in order, case ignored; a candidate matches when every word
// does. Scored as nucleo / fzf score (points per letter, more for a letter at the start of a word or after a path
// separator and for letters next to each other, less for gaps), best first, ties in input order; a blank query keeps
// every candidate in order. Highlights are the matched letters, as char indexes merged into ranges.
#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace erabu {

struct RankedMatch
{
    int index;
    int score;
    QList<QPair<int, int>> highlights; // [start, end) in QChar units
};

QList<RankedMatch> rankPaths(const QStringList &candidates, const QString &query);
// one word against one text: the score and the matched positions, or -1
int fuzzyScore(const QString &text, const QString &word, QList<int> *positions);

} // namespace erabu
