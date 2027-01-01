// The path bar's logic without any UI, as Arke has it (docs/arke-parity/pathbar-toolbar.md, section P):
// the breadcrumbs of a folder (core/src/path.rs:229 `breadcrumbs`), which levels fold into "…" when they do not fit
// (app/src/explorer/layout.rs:435 `collapse_crumbs`, :487 `fit_crumbs`), what a typed path means (core/src/path.rs:17
// `resolve_input`, platform/src/linux/env.rs:9 `expand`), the folders offered while typing (path_bar.rs:440
// `split_input`, :468 `matching`), the recent locations shown (path_bar.rs:142 `recent_locations`) and whether the
// box holds a command rather than a path (path_edit.rs:311 `command_in_path_bar`)
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <utility>

namespace erabu {

struct Crumb
{
    QString label;
    QString path;
    bool operator==(const Crumb &o) const { return label == o.label && path == o.path; }
};

// "/" then each folder down to `path` (an absolute, clean path); empty for anything else
QList<Crumb> breadcrumbs(const QString &path);

// the levels [first, last) to fold into "…" so crumbs of `widths` (each with its leading ›) fit `avail` with the "…"
// piece `more` wide; none when everything fits or there are fewer than two. The middle level goes first (rounding
// towards the root), then alternately towards the root and the current folder; the root and the current folder stay
// unless even that does not fit (then the root goes too)
std::optional<std::pair<int, int>> collapseCrumbs(const QList<double> &widths, double avail, double more);
struct CrumbFit
{
    std::optional<std::pair<int, int>> hide;
    bool tight = false; // the bar's blank end gave its `spare` room
};
// collapseCrumbs, and when the current folder would be left narrower than `nameMin`, again with the blank end's spare
CrumbFit fitCrumbs(const QList<double> &widths, double avail, double more, double spare, double nameMin = 100);

// `~` at the start and $NAME / ${NAME} as a shell expands them; a variable that is not set stays as typed
QString expandTyped(const QString &input, const QString &home, const std::function<std::optional<QString>(const QString &)> &var);
QString expandTyped(const QString &input); // with the process environment and the home folder

// the absolute, clean path `text` names from the folder `base` (relative to it unless it starts with "/");
// empty for empty text. Quotes around it are dropped
QString resolveInput(const QString &base, const QString &text);

// the folder to list for what is typed and the start of the name after its last "/": "/home/hx/Pi" gives
// ("/home/hx", "Pi"), "Pi" gives (base, "Pi"); none for empty text
std::optional<std::pair<QString, QString>> splitInput(const QString &base, const QString &text);

struct NamedFolder
{
    QString name;
    bool hidden = false; // the list would hide it (a dot name while hidden items are off)
};
inline constexpr int maxSuggestions = 8; // path_bar.rs:84 MAX_SUGGESTIONS
// the folder names offered for `prefix`: those starting with it, then those containing it, the one typed whole left
// out, at most maxSuggestions; a hidden one only when the prefix starts with "." or "$" and its name with the prefix
QStringList matchFolders(const QList<NamedFolder> &folders, const QString &prefix);

inline constexpr int recentShown = 20; // path_bar.rs:138 RECENT_SHOWN
// `recent` (newest first) with each place once, at most recentShown
QStringList recentToShow(const QStringList &recent);

// the command the path box holds when its first word does not look like a path (no / \ : % ~, no leading ".") and no
// folder here is named as the whole text; empty when it is a path. `folderHere` says whether such a folder exists
QString commandInPathBar(const QString &text, const std::function<bool(const QString &)> &folderHere);

} // namespace erabu
