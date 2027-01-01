// What the file list writes in its cells, its group headings and its status row, as Arke words it (pure functions,
// unit tested in tst_listtext). Each one names the Arke source it follows; the texts are Arke's zh-CN locale strings
// (crates/app/locales/*.yml, crates/core/locales/core.yml).
#pragma once

#include <QDateTime>
#include <QString>

namespace erabu::listtext {

// Arke's short date (crates/app/src/shell.rs:74-116 short_time_text, Linux: platform/linux/shell.rs:522-527): "今天 17:40"
// and "昨天 17:40" for today and yesterday, "4月12日" for another day this year, "2025/4/12" before; 24-hour time
QString shortTime(const QDateTime &then, const QDateTime &now);
// the full form (platform/linux/shell.rs:512-520 format_time): "2026-04-12 17:40"
QString fullTime(const QDateTime &t);

// crates/core/src/format.rs:69-86 format_size_base (1024): "0 B", "431 B", "1.8 KB", "17 KB", "5.0 MB"
QString size(qint64 bytes);
// crates/core/src/format.rs:89-102 format_count: "12,345"
QString count(qint64 n);

// the Type column (crates/core/src/format.rs:138-162 type_label, Linux system names from platform/linux/icons.rs:176-179):
// 文件夹 / 文件夹快捷方式, 文件 without an extension, Arke's own name for the extensions it knows
// (format.rs:329-372 known_type), else the system's (shared-mime-info comment), else "PDF 文件"
QString typeLabel(const QString &name, bool isDir, bool isLink);
// the extension as the Extension column writes it (crates/app/src/explorer/details.rs:963-973 shown_extension):
// with its dot and its case (".JPG"); empty for folders and names without one (".gitignore" has none)
QString extension(const QString &name, bool isDir);
// the lowercase extension without the dot, as Arke sorts and groups by it (crates/core/src/entry.rs:443-452)
QString extensionKey(const QString &name, bool isDir);
// the Permissions column on Unix (crates/core/src/entry.rs:428-434 attributes_shown): "rwxr-xr-x"
QString permissions(uint mode);

// The group a row is in when the list is grouped (crates/app/src/explorer/groups.rs, crates/core/src/sort.rs:186-303):
// a key that sorts and tells groups apart, and the heading Arke writes for it
struct Group
{
    int rank = 0;       // order of the groups (by the sort's direction the caller decides)
    QString label;
};
// by a date (sort.rs:247-303 DayBuckets::section): 今天, 昨天, 本周早些时候, 上周, 本月早些时候, 上个月, 今年早些时候,
// then years ("2024年"), 未来, 未知; weeks start on Monday
Group dateGroup(const QDateTime &t, const QDateTime &now);
// by size (sort.rs:219-232 size_bucket): 空（0 KB） ... 巨大（超过 4 GB）; folders are a group of their own (文件夹)
Group sizeGroup(qint64 bytes);
// by name (sort.rs:186-213 name_bucket): 0-9, A-Z (full-width forms count as theirs), 其他
Group nameGroup(const QString &name);
// nameGroup's rank alone (0-9: 0, A-Z: 1-26, 其他: 27), for sorting
int nameRank(const QString &name);
// the uppercase first letter of a Han character's most likely pinyin reading (crates/core/src/pinyin.rs initial); 0 for
// anything else
char pinyinInitial(char32_t c);

// The status row (crates/app/src/explorer/status_chip.rs, view/context_bar.rs:1036-1110 info_parts, status_total.rs)
struct FolderInfo
{
    qint64 listed = 0;   // every item listed
    qint64 shown = 0;    // the rows shown
    bool filtering = false;
    qint64 hidden = 0;   // hidden by the hidden-files switch
    QString hiddenKey;   // the key that shows them ("Ctrl+H"); empty: no hint
    bool loading = false;
    // the folder's own size once asked (status_total.rs:144-160): files directly in it, then with subfolders
    bool totalShown = false;
    qint64 totalFiles = 0;
    bool hasFolders = false;
    int totalState = 0;  // 0 unknown, 1 calculating, 2 known
    qint64 total = 0;
};
// "16 个项目", "匹配 3 个，共 16 个项目", "另有 2 个隐藏项（Ctrl+H 显示）", "文件共 17 KB", "含子文件夹共 3.4 GB", joined by " · "
QString folderInfo(const FolderInfo &f);

struct SelectionInfo
{
    qint64 count = 0;
    bool sized = true;     // the size is shown (not in search results)
    qint64 bytes = 0;      // files, and folders whose size is known
    qint64 unsized = 0;    // selected folders the total leaves out
    qint64 computing = 0;  // selected folders being worked out
    QDateTime modified;    // one item selected: its dates
    QDateTime created;
};
// status_chip.rs:57-111: "已选择 1 个 · 17 KB · 修改于 昨天 10:37 · 创建于 今天 17:54"; empty with nothing selected
QString selectionInfo(const SelectionInfo &s, const QDateTime &now);

} // namespace erabu::listtext
