// Batch rename of several items in one go: a rule (find / replace, numbering or letter case) turns each old name
// into a new one; the plan checks every new name (empty or with "/", the same name twice, a name already taken by
// a file that is not in the batch) before anything is renamed, so the dialog can preview it and the job never asks
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace erabu {

struct RenameRule
{
    enum class Mode { Replace, Number, Case };
    enum class Case { Lower, Upper, Title };

    Mode mode = Mode::Replace;
    // Replace: every match of find (plain text, or a regular expression with \1 / \2 ... in replace)
    QString find;
    QString replace;
    bool regex = false;
    bool matchCase = false;
    // Number: the pattern with {name} (the old name without its extension) and runs of "#" (the number,
    // zero-padded to the run's length); the extension is kept
    QString pattern = QStringLiteral("{name} ##");
    int start = 1;
    int step = 1;
    // Case
    Case letterCase = Case::Lower;
    // Replace and Case also change the extension (Number always keeps it); folders have no extension
    bool includeExtension = false;
};

struct RenameRow
{
    enum class Status { Unchanged, Ok, Invalid, Duplicate, Exists };
    QString path;          // the item now
    QString oldName;
    QString newName;
    Status status = Status::Unchanged;
};

struct RenamePlan
{
    QList<RenameRow> rows; // in the order given
    QString error;         // the rule itself is wrong (a bad regular expression)
    int changed = 0;       // rows with status Ok
    bool blocked = false;  // some row is Invalid, Duplicate or Exists: nothing runs until the rule is fixed

    bool runnable() const { return error.isEmpty() && !blocked && changed > 0; }
    QStringList sources() const; // the Ok rows: old paths
    QStringList targets() const; // the Ok rows: new paths
};

// name -> base + extension; ".tar.gz" and other double extensions stay whole, a leading dot is not an extension
void splitName(const QString &name, bool isDir, QString *base, QString *ext);
// the new name of item `index` (0-based, in the order of the batch) under this rule; error set for a bad regex
QString renamed(const QString &name, bool isDir, int index, const RenameRule &rule, QString *error = nullptr);
// the plan for these paths (each checked against the disk)
RenamePlan planRenames(const QStringList &paths, const RenameRule &rule);

// Arke's rename of several items to one typed name (crates/app/src/explorer/ops/batch_names.rs, as File Explorer,
// #1173): all of them the typed name when no two share an extension; else every one numbered "x (1).ext" from 1 within
// each extension (ignoring case; folders and files without one together). A number something else in the folder has
// is passed over; where nothing is numbered, an item whose name is taken gets the first free number. `stem` is the
// typed name without its extension; `items` are (name, isDir) in the order shown; `others` the other names in the
// folder. The names, in order
QStringList arkeBatchNames(const QString &stem, const QList<QPair<QString, bool>> &items, const QStringList &others);

} // namespace erabu
