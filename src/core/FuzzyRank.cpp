#include "FuzzyRank.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace erabu {

namespace {

// fzf's / nucleo's constants (nucleo-matcher src/score.rs)
constexpr int kMatch = 16;
constexpr int kGapStart = -3;
constexpr int kGapExtension = -1;
constexpr int kBoundary = kMatch / 2;            // after a space, '-', '_', '.' ...
constexpr int kBoundaryPath = kMatch / 2 + 1;    // after '/' in path mode (Config::match_paths)
constexpr int kCamel = kBoundary + kGapExtension;
constexpr int kConsecutive = -(kGapStart + kGapExtension);
constexpr int kFirstMultiplier = 2;
constexpr int kNone = std::numeric_limits<int>::min() / 4;

int bonusAt(const QString &t, int i)
{
    if (i == 0)
        return kBoundary;
    const QChar prev = t.at(i - 1), c = t.at(i);
    if (prev == u'/' || prev == u'\\')
        return kBoundaryPath;
    if (prev.isSpace() || prev == u'-' || prev == u'_' || prev == u'.' || prev == u',' || prev == u':' || prev == u';' || prev == u'|')
        return kBoundary;
    if (prev.isLower() && c.isUpper())
        return kCamel;
    if (!prev.isDigit() && c.isDigit())
        return kCamel;
    return 0;
}

} // namespace

int fuzzyScore(const QString &text, const QString &word, QList<int> *positions)
{
    const int n = int(text.size()), m = int(word.size());
    if (m == 0)
        return 0;
    if (m > n)
        return -1;
    const QString t = text.toCaseFolded(), w = word.toCaseFolded();
    // quick reject: the letters in order at all
    for (int i = 0, j = 0; j < m; ++i) {
        if (i >= n)
            return -1;
        if (t.at(i) == w.at(j))
            ++j;
    }
    std::vector<int> bonus(n);
    for (int i = 0; i < n; ++i)
        bonus[i] = bonusAt(text, i);
    // H[j][i]: best score with word[0..j] matched and word[j] at text[i]; C: consecutive run length there
    std::vector<std::vector<int>> H(m, std::vector<int>(n, kNone)), C(m, std::vector<int>(n, 0));
    for (int j = 0; j < m; ++j) {
        int bestPrev = kNone; // best H[j-1][k] - gaps for k < i, carried along the row
        int gapRun = 0;
        for (int i = j; i < n; ++i) {
            if (j > 0 && i > 0) {
                const int cand = H[j - 1][i - 1];
                // carry the best earlier match with a gap up to i - 1
                if (bestPrev != kNone)
                    bestPrev += (gapRun == 0 ? kGapStart : kGapExtension), ++gapRun;
                if (cand != kNone && (bestPrev == kNone || cand > bestPrev)) {
                    bestPrev = cand;
                    gapRun = 0;
                }
            }
            if (t.at(i) != w.at(j))
                continue;
            if (j == 0) {
                H[j][i] = kMatch + bonus[i] * kFirstMultiplier + (i > 0 ? kGapStart + kGapExtension * (i - 1) : 0) / 4;
                C[j][i] = 1;
                continue;
            }
            int best = kNone;
            int run = 0;
            // consecutive with the previous letter
            if (i > 0 && H[j - 1][i - 1] != kNone) {
                const int c = C[j - 1][i - 1];
                const int b = std::max({bonus[i], kConsecutive, c > 0 ? bonus[i - c] : 0});
                best = H[j - 1][i - 1] + kMatch + b;
                run = c + 1;
            }
            // after a gap: the best earlier position, gap already charged
            if (bestPrev != kNone && gapRun > 0) {
                const int s = bestPrev + kMatch + bonus[i];
                if (s > best) {
                    best = s;
                    run = 1;
                }
            }
            H[j][i] = best;
            C[j][i] = run;
        }
    }
    int end = -1, score = kNone;
    for (int i = m - 1; i < n; ++i)
        if (H[m - 1][i] > score) {
            score = H[m - 1][i];
            end = i;
        }
    if (end < 0 || score == kNone)
        return -1;
    if (positions) {
        // walk back: each letter at the latest place that still leads to the score (good enough for highlights)
        positions->clear();
        int i = end;
        for (int j = m - 1; j >= 0; --j) {
            positions->prepend(i);
            if (j == 0)
                break;
            int k = i - 1;
            if (C[j][i] > 1 && H[j - 1][i - 1] != kNone) {
                i = i - 1;
                continue;
            }
            int bestK = -1, bestS = kNone;
            for (; k >= j - 1; --k)
                if (H[j - 1][k] != kNone && H[j - 1][k] > bestS) {
                    bestS = H[j - 1][k];
                    bestK = k;
                }
            i = bestK;
        }
    }
    return std::max(0, score);
}

QList<RankedMatch> rankPaths(const QStringList &candidates, const QString &query)
{
    QList<RankedMatch> out;
    const QStringList words = query.split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        for (int i = 0; i < candidates.size(); ++i)
            out.append({i, 0, {}});
        return out;
    }
    for (int i = 0; i < candidates.size(); ++i) {
        int total = 0;
        QList<int> all;
        bool ok = true;
        for (const QString &w : words) {
            QList<int> pos;
            const int s = fuzzyScore(candidates.at(i), w, &pos);
            if (s < 0) {
                ok = false;
                break;
            }
            total += s;
            all += pos;
        }
        if (!ok)
            continue;
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        QList<QPair<int, int>> ranges;
        for (int p : all) {
            if (!ranges.isEmpty() && ranges.last().second == p)
                ranges.last().second = p + 1;
            else
                ranges.append({p, p + 1});
        }
        out.append({i, total, ranges});
    }
    std::stable_sort(out.begin(), out.end(), [](const RankedMatch &a, const RankedMatch &b) { return a.score > b.score; });
    return out;
}

} // namespace erabu
