#include "ListText.h"

#include "Mounts.h"

#include <QCoreApplication>
#include <QHash>
#include <QMimeDatabase>
#include <QMutex>

#include <sys/stat.h>

namespace erabu::listtext {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("ListText", s);
}

qint64 dayNumber(const QDate &d)
{
    return d.toJulianDay();
}

} // namespace

QString shortTime(const QDateTime &then, const QDateTime &now)
{
    if (!then.isValid())
        return {};
    const QDateTime t = then.toLocalTime(), n = now.toLocalTime();
    const qint64 days = dayNumber(n.date()) - dayNumber(t.date());
    const QString m = QString::number(t.date().month()), d = QString::number(t.date().day());
    // shell.rs:85-103: another day this year (also one ahead of today) by month and day
    if (days != 0 && days != 1 && t.date().year() == n.date().year())
        return tr("%1月%2日").arg(m, d); // time.this_year
    const QString clock = t.time().toString(QStringLiteral("HH:mm"));
    if (days == 0)
        return tr("今天 %1").arg(clock); // time.today
    if (days == 1)
        return tr("昨天 %1").arg(clock); // time.yesterday
    return tr("%1/%2/%3").arg(QString::number(t.date().year()), m, d); // time.date
}

QString fullTime(const QDateTime &t)
{
    return t.isValid() ? t.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

QString size(qint64 bytes)
{
    return formatSize(bytes < 0 ? 0 : bytes);
}

QString count(qint64 n)
{
    const QString s = QString::number(n < 0 ? 0 : n);
    QString out;
    out.reserve(s.size() + s.size() / 3);
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (i > 0 && (s.size() - i) % 3 == 0)
            out += u',';
        out += s[i];
    }
    return out;
}

QString extensionKey(const QString &name, bool isDir)
{
    if (isDir)
        return {};
    const qsizetype dot = name.lastIndexOf(u'.');
    return dot <= 0 ? QString() : name.mid(dot + 1).toLower();
}

QString extension(const QString &name, bool isDir)
{
    if (extensionKey(name, isDir).isEmpty())
        return {};
    return name.mid(name.lastIndexOf(u'.'));
}

namespace {

// format.rs:329-372 known_type, with core.yml's zh-CN names
QString knownType(const QString &ext)
{
    static const QHash<QString, const char *> names = {
        {QStringLiteral("txt"), "文本文档"}, {QStringLiteral("log"), "文本文档"}, {QStringLiteral("md"), "Markdown 文档"},
        {QStringLiteral("exe"), "应用程序"}, {QStringLiteral("msi"), "Windows Installer 程序包"},
        {QStringLiteral("dll"), "应用程序扩展"}, {QStringLiteral("lnk"), "快捷方式"}, {QStringLiteral("url"), "Internet 快捷方式"},
        {QStringLiteral("bat"), "批处理文件"}, {QStringLiteral("cmd"), "批处理文件"}, {QStringLiteral("ps1"), "PowerShell 脚本"},
        {QStringLiteral("zip"), "ZIP 压缩文件"}, {QStringLiteral("7z"), "7-Zip 压缩文件"}, {QStringLiteral("rar"), "RAR 压缩文件"},
        {QStringLiteral("jpg"), "JPEG 图像"}, {QStringLiteral("jpeg"), "JPEG 图像"}, {QStringLiteral("png"), "PNG 图像"},
        {QStringLiteral("gif"), "GIF 图像"}, {QStringLiteral("webp"), "WebP 图像"}, {QStringLiteral("svg"), "SVG 图像"},
        {QStringLiteral("ico"), "图标"}, {QStringLiteral("mp3"), "MP3 音频"}, {QStringLiteral("wav"), "WAV 音频"},
        {QStringLiteral("flac"), "FLAC 音频"}, {QStringLiteral("mp4"), "MP4 视频"}, {QStringLiteral("mkv"), "MKV 视频"},
        {QStringLiteral("mov"), "QuickTime 视频"}, {QStringLiteral("pdf"), "PDF 文档"}, {QStringLiteral("doc"), "Word 文档"},
        {QStringLiteral("docx"), "Word 文档"}, {QStringLiteral("xls"), "Excel 工作表"}, {QStringLiteral("xlsx"), "Excel 工作表"},
        {QStringLiteral("ppt"), "PowerPoint 演示文稿"}, {QStringLiteral("pptx"), "PowerPoint 演示文稿"},
        {QStringLiteral("csv"), "CSV 文件"}, {QStringLiteral("json"), "JSON 文件"}, {QStringLiteral("xml"), "XML 文件"},
        {QStringLiteral("html"), "HTML 文档"}, {QStringLiteral("htm"), "HTML 文档"}, {QStringLiteral("rs"), "Rust 源文件"},
        {QStringLiteral("py"), "Python 源文件"}, {QStringLiteral("js"), "JavaScript 文件"},
        {QStringLiteral("ts"), "TypeScript 文件"}, {QStringLiteral("toml"), "TOML 文件"}, {QStringLiteral("yaml"), "YAML 文件"},
        {QStringLiteral("yml"), "YAML 文件"}, {QStringLiteral("iso"), "光盘映像文件"},
    };
    const auto it = names.constFind(ext);
    return it == names.cend() ? QString() : tr(*it);
}

// platform/linux/icons.rs:176-179 registered_type_name: the shared-mime-info comment of the extension's type, in the
// UI language; friendly_type_name (format.rs:280-285) drops names that are the extension itself. Kept per extension
QString systemType(const QString &ext)
{
    static QMutex lock;
    static QHash<QString, QString> known;
    QMutexLocker hold(&lock);
    if (const auto it = known.constFind(ext); it != known.cend())
        return *it;
    static const QMimeDatabase db;
    const QMimeType t = db.mimeTypeForFile(QStringLiteral("x.") + ext, QMimeDatabase::MatchExtension);
    QString name;
    if (t.isValid() && !t.isDefault()) {
        name = t.comment().trimmed();
        const bool progidLike = !name.contains(u' ') && name.contains(u'.');
        if (name.compare(ext, Qt::CaseInsensitive) == 0 || name.compare(u'.' + ext, Qt::CaseInsensitive) == 0 || progidLike)
            name.clear();
    }
    known.insert(ext, name);
    return name;
}

} // namespace

QString typeLabel(const QString &name, bool isDir, bool isLink)
{
    if (isDir)
        return isLink ? tr("文件夹快捷方式") : tr("文件夹");
    // Go's text files (format.rs:144-147, crates/core/src/filetype.rs:84-88)
    static const QStringList goFiles = {QStringLiteral("go.mod"), QStringLiteral("go.sum"), QStringLiteral("go.work"),
                                        QStringLiteral("go.work.sum")};
    if (goFiles.contains(name, Qt::CaseInsensitive))
        return tr("文本文档");
    const QString ext = extensionKey(name, false);
    if (ext.isEmpty())
        return tr("文件");
    // Arke's own name first: the system's replace it only in Windows' own language (format.rs:151-160, names_apply)
    const QString known = knownType(ext);
    if (!known.isEmpty())
        return known;
    const QString sys = systemType(ext);
    if (!sys.isEmpty())
        return sys;
    return tr("%1 文件").arg(ext.toUpper());
}

QString permissions(uint mode)
{
    if (mode == 0)
        return {};
    static const char rwx[] = "rwxrwxrwx";
    QString out(9, u'-');
    for (int i = 0; i < 9; ++i)
        if (mode & (0400u >> i))
            out[i] = QLatin1Char(rwx[i]);
    // setuid / setgid / sticky as ls writes them
    if (mode & S_ISUID)
        out[2] = (mode & S_IXUSR) ? u's' : u'S';
    if (mode & S_ISGID)
        out[5] = (mode & S_IXGRP) ? u's' : u'S';
    if (mode & S_ISVTX)
        out[8] = (mode & S_IXOTH) ? u't' : u'T';
    return out;
}

Group dateGroup(const QDateTime &t, const QDateTime &now)
{
    // ranks in time order, oldest first (sort.rs:247-269)
    enum { Unknown = 0, Year = 1, ThisYear = 100000, LastMonth, ThisMonth, LastWeek, ThisWeek, Yesterday, Today, Future };
    if (!t.isValid())
        return {Unknown, tr("未知")};
    const QDate day = t.toLocalTime().date(), today = now.toLocalTime().date();
    const qint64 dn = dayNumber(day), nn = dayNumber(today);
    const qint64 weekStart = nn - (today.dayOfWeek() - 1); // Monday
    if (dn > nn)
        return {Future, tr("未来")};
    if (dn == nn)
        return {Today, tr("今天")};
    if (dn == nn - 1)
        return {Yesterday, tr("昨天")};
    if (dn >= weekStart)
        return {ThisWeek, tr("本周早些时候")};
    if (dn >= weekStart - 7)
        return {LastWeek, tr("上周")};
    if (day.year() == today.year() && day.month() == today.month())
        return {ThisMonth, tr("本月早些时候")};
    if (day.year() * 12 + day.month() == today.year() * 12 + today.month() - 1)
        return {LastMonth, tr("上个月")};
    if (day.year() == today.year())
        return {ThisYear, tr("今年早些时候")};
    return {Year + qBound(0, day.year(), 99990), tr("%1年").arg(day.year())};
}

Group sizeGroup(qint64 s)
{
    constexpr qint64 KB = 1024, MB = 1024 * KB, GB = 1024 * MB;
    if (s <= 0)
        return {0, tr("空（0 KB）")};
    if (s < 16 * KB)
        return {1, tr("微小（0 – 16 KB）")};
    if (s < MB)
        return {2, tr("小（16 KB – 1 MB）")};
    if (s < 128 * MB)
        return {3, tr("中（1 – 128 MB）")};
    if (s < GB)
        return {4, tr("大（128 MB – 1 GB）")};
    if (s < 4 * GB)
        return {5, tr("特大（1 – 4 GB）")};
    return {6, tr("巨大（超过 4 GB）")};
}

namespace {
// the first letter of each character's most likely reading, U+4E00-U+9FFF ('?': none): Arke's pinyin table
// (crates/core/src/pinyin.rs, data/pinyin.txt + pinyin-more.txt) cut to what grouping reads of it
constexpr char kPinyinInitials[] =
#include "PinyinTable.inc"
    ;
static_assert(sizeof(kPinyinInitials) == 0x9FFF - 0x4E00 + 2);
} // namespace

char pinyinInitial(char32_t c)
{
    // pinyin.rs:129-136 initial: none for anything but a Han character
    if (c < 0x4E00 || c > 0x9FFF)
        return 0;
    const char l = kPinyinInitials[c - 0x4E00];
    return l == '?' ? 0 : l;
}

int nameRank(const QString &name)
{
    if (name.isEmpty())
        return 27;
    char32_t c = name.at(0).isHighSurrogate() && name.size() > 1 ? QChar::surrogateToUcs4(name[0], name[1]) : name[0].unicode();
    // full-width digits and letters as their ASCII forms (sort.rs:193-198)
    if ((c >= 0xFF10 && c <= 0xFF19) || (c >= 0xFF21 && c <= 0xFF3A) || (c >= 0xFF41 && c <= 0xFF5A))
        c -= 0xFEE0;
    if (c >= '0' && c <= '9')
        return 0;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
        return (c & ~0x20) - 'A' + 1;
    // a Chinese name by its pinyin initial, Simplified and Traditional alike (groups.rs:1268, #1403: 报 and 報 are B)
    if (const char up = pinyinInitial(c))
        return up - 'A' + 1;
    return 27;
}

Group nameGroup(const QString &name)
{
    const int r = nameRank(name);
    if (r == 0)
        return {0, QStringLiteral("0–9")};
    if (r <= 26)
        return {r, QString(QLatin1Char(char('A' + r - 1)))};
    return {27, tr("其他")};
}

QString folderInfo(const FolderInfo &f)
{
    // context_bar.rs:1077-1099: nothing while the list says it is loading
    if (f.loading && f.shown == 0)
        return {};
    QStringList parts;
    parts << (f.filtering ? tr("匹配 %1 个，共 %2 个项目").arg(count(f.shown), count(f.listed)) // info.filtered
                          : tr("%1 个项目").arg(count(f.listed)));                           // info.items
    if (f.hidden > 0)
        parts << (f.hiddenKey.isEmpty() ? tr("%1 个隐藏项").arg(count(f.hidden))           // info.hidden_short
                                        : tr("另有 %1 个隐藏项（%2 显示）").arg(count(f.hidden), f.hiddenKey)); // info.hidden
    if (f.totalShown) {
        parts << tr("文件共 %1").arg(size(f.totalFiles)); // info.size_files
        if (f.hasFolders) {
            if (f.totalState == 1)
                parts << tr("正在计算…"); // props.calculating
            else if (f.totalState == 2)
                parts << tr("含子文件夹共 %1").arg(size(f.total)); // info.size_total
        }
    }
    return parts.join(QStringLiteral(" · "));
}

QString selectionInfo(const SelectionInfo &s, const QDateTime &now)
{
    if (s.count <= 0)
        return {};
    QString text = tr("已选择 %1 个").arg(count(s.count)); // sel.count
    if (s.sized) {
        text += QStringLiteral(" · ") + size(s.bytes);
        if (s.unsized == 1)
            text += tr("（不含 1 个文件夹）"); // sel.left_out_one
        else if (s.unsized > 1)
            text += tr("（不含 %1 个文件夹）").arg(count(s.unsized)); // sel.left_out_other
    }
    if (s.sized && s.computing > 0)
        text += QStringLiteral(" · ") + tr("正在计算…");
    if (s.count == 1) {
        if (s.modified.isValid())
            text += QStringLiteral(" · ") + tr("修改于 %1").arg(shortTime(s.modified, now)); // sel.modified
        if (s.created.isValid())
            text += QStringLiteral(" · ") + tr("创建于 %1").arg(shortTime(s.created, now)); // sel.created
    }
    return text;
}

} // namespace erabu::listtext
