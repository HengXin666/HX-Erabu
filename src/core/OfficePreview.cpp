// Port of Arke crates/formats/src/office.rs (rev df73254): see OfficePreview.h for what is left out.
#include "OfficePreview.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QSet>
#include <QXmlStreamReader>

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <functional>
#include <optional>

namespace erabu::preview::office {

namespace {

constexpr qint64 kMaxPart = 4 * 1024 * 1024;         // MAX_PART
constexpr qint64 kMaxMeta = 1024 * 1024;             // MAX_META
constexpr qint64 kMaxStyles = 2 * 1024 * 1024;       // MAX_STYLES
constexpr qint64 kMaxSlide = 1024 * 1024;            // MAX_SLIDE
constexpr qint64 kMaxSlidesTotal = 16 * 1024 * 1024; // MAX_SLIDES_TOTAL
constexpr qint64 kMaxThumbnail = 4 * 1024 * 1024;     // MAX_THUMBNAIL
constexpr int kMaxParts = 50000;                     // MAX_PARTS
constexpr int kMaxText = 200000;                     // MAX_TEXT
constexpr int kMaxTableRows = 300;                   // MAX_TABLE_ROWS
constexpr int kMaxCell = 500;                        // MAX_CELL
constexpr int kMaxSlideLines = 60;                   // MAX_SLIDE_LINES
const QByteArray kOleMagic("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8);

struct Part {
    QByteArray bytes;
    bool truncated = false;
};

// The package's parts wanted by `cap` (0: not wanted), read in one pass over the zip. Part names are kept as the
// zip has them, looked up without regard to case (Package::find).
class Package {
public:
    Error open(const QString &path)
    {
        const QFileInfo fi(path);
        if (fi.size() > kMaxFile)
            return Error::TooLarge;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return Error::Malformed;
        const QByteArray head = f.read(8);
        if (head == kOleMagic) // an encrypted package is an OLE compound file wrapping it
            return Error::Protected;
        if (!head.startsWith("PK"))
            return Error::Malformed;
        m_path = path;
        return Error::None;
    }
    // reads every part `cap` gives a size to, at most `total` bytes in all; false when the zip is broken
    bool read(const std::function<qint64(const QString &lower)> &cap, qint64 total = -1)
    {
        archive *a = archive_read_new();
        archive_read_support_format_zip(a);
        const QByteArray native = QFile::encodeName(m_path);
        if (archive_read_open_filename(a, native.constData(), 64 * 1024) != ARCHIVE_OK) {
            archive_read_free(a);
            return false;
        }
        archive_entry *e = nullptr;
        int seen = 0;
        bool ok = true;
        qint64 used = 0;
        for (;;) {
            const int r = archive_read_next_header(a, &e);
            if (r == ARCHIVE_EOF)
                break;
            if (r < ARCHIVE_WARN) {
                ok = seen > 0; // a damaged tail: what was read still shows
                break;
            }
            if (++seen > kMaxParts)
                break;
            const char *raw = archive_entry_pathname_utf8(e);
            if (!raw)
                raw = archive_entry_pathname(e);
            if (!raw)
                continue;
            const QString name = QString::fromUtf8(raw);
            const QString lower = name.toLower();
            qint64 want = cap(lower);
            if (want <= 0 || m_parts.contains(lower))
                continue;
            if (total >= 0)
                want = std::min(want, total - used);
            Part p;
            char buf[16384];
            for (;;) {
                const la_ssize_t n = archive_read_data(a, buf, sizeof buf);
                if (n < 0) {
                    p.truncated = true;
                    break;
                }
                if (n == 0)
                    break;
                const qint64 room = want - p.bytes.size();
                if (n > room) {
                    p.bytes.append(buf, int(room));
                    p.truncated = true;
                    break;
                }
                p.bytes.append(buf, int(n));
            }
            used += p.bytes.size();
            m_parts.insert(lower, p);
            if (total >= 0 && used >= total)
                break;
        }
        archive_read_free(a);
        return ok;
    }
    const Part *find(const QString &name) const
    {
        auto it = m_parts.constFind(name.toLower());
        return it == m_parts.cend() ? nullptr : &*it;
    }

private:
    QString m_path;
    QHash<QString, Part> m_parts;
};

struct Rel {
    QString id, type, target;
};

QString dirOf(const QString &part)
{
    const int slash = part.lastIndexOf(u'/');
    return slash < 0 ? QString() : part.left(slash + 1);
}

// "word/_rels/document.xml.rels" for "word/document.xml", "_rels/.rels" for the package
QString relsName(const QString &part)
{
    if (part.isEmpty())
        return QStringLiteral("_rels/.rels");
    const int slash = part.lastIndexOf(u'/');
    return part.left(slash + 1) + QStringLiteral("_rels/") + part.mid(slash + 1) + QStringLiteral(".rels");
}

// a target relative to `base`'s folder, ".." resolved; "/x" is from the package's root
QString resolve(const QString &base, QString target)
{
    QString full = target.startsWith(u'/') ? target.mid(1) : dirOf(base) + target;
    QStringList out;
    for (const QString &seg : full.split(u'/')) {
        if (seg == QLatin1String(".."))
            out.isEmpty() ? void() : out.removeLast();
        else if (!seg.isEmpty() && seg != QLatin1String("."))
            out << seg;
    }
    return out.join(u'/');
}

QList<Rel> parseRels(const Part *p, const QString &owner)
{
    QList<Rel> out;
    if (!p)
        return out;
    QXmlStreamReader x(p->bytes);
    while (!x.atEnd()) {
        if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("Relationship")) {
            const auto at = x.attributes();
            if (at.value(QLatin1String("TargetMode")) == QLatin1String("External"))
                continue;
            out.append({at.value(QLatin1String("Id")).toString(), at.value(QLatin1String("Type")).toString(),
                        resolve(owner, at.value(QLatin1String("Target")).toString())});
        }
    }
    return out;
}

QString relOf(const QList<Rel> &rels, QLatin1String suffix) // rel_of: the first relationship whose type ends so
{
    for (const Rel &r : rels)
        if (r.type.endsWith(suffix))
            return r.target;
    return {};
}

QString relById(const QList<Rel> &rels, const QString &id)
{
    for (const Rel &r : rels)
        if (r.id == id)
            return r.target;
    return {};
}

bool toggle(const QXmlStreamAttributes &at) // a w:b / w:i without val, or val other than 0 / false / off
{
    const auto v = at.value(QLatin1String("val"));
    return v.isEmpty() || !(v == QLatin1String("0") || v == QLatin1String("false") || v == QLatin1String("off"));
}

QString attr(const QXmlStreamReader &x, QLatin1String local) // w:val and friends, whatever the prefix
{
    const QXmlStreamAttributes all = x.attributes();
    for (const QXmlStreamAttribute &a : all)
        if (a.name() == local)
            return a.value().toString();
    return {};
}

// r:id: the relationship id, not a plain `id` beside it (p:sldId has both)
QString relId(const QXmlStreamReader &x)
{
    const QXmlStreamAttributes all = x.attributes();
    for (const QXmlStreamAttribute &a : all)
        if (a.name() == QLatin1String("id") && !a.namespaceUri().isEmpty())
            return a.value().toString();
    return {};
}

void pushCapped(QString &out, QStringView text, int max)
{
    if (out.size() >= max)
        return;
    out.append(text.left(max - out.size()));
}

// ---- documents ----------------------------------------------------------------------------------------------

std::optional<int> headingFromName(QString name) // heading_from_name
{
    name = name.trimmed().toLower();
    if (name == QLatin1String("title"))
        return 1;
    if (!name.startsWith(QLatin1String("heading")))
        return std::nullopt;
    bool ok = false;
    const int l = name.mid(7).trimmed().toInt(&ok);
    return ok && l >= 1 && l <= 9 ? std::optional<int>(l) : std::nullopt;
}

struct ParaStyle {
    std::optional<int> heading;
    bool list = false;
    QString basedOn;
};

QHash<QString, ParaStyle> parseStyles(const Part *p)
{
    QHash<QString, ParaStyle> out;
    if (!p)
        return out;
    QXmlStreamReader x(p->bytes);
    QString id;
    ParaStyle cur;
    bool para = false;
    while (!x.atEnd()) {
        const auto t = x.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const auto n = x.name();
            if (n == QLatin1String("style")) {
                para = attr(x, QLatin1String("type")) == QLatin1String("paragraph");
                id = attr(x, QLatin1String("styleId"));
                cur = {};
            } else if (para && n == QLatin1String("name")) {
                cur.heading = headingFromName(attr(x, QLatin1String("val")));
            } else if (para && n == QLatin1String("basedOn")) {
                cur.basedOn = attr(x, QLatin1String("val"));
            } else if (para && n == QLatin1String("outlineLvl") && !cur.heading) {
                bool ok = false;
                const int l = attr(x, QLatin1String("val")).toInt(&ok);
                if (ok && l < 9)
                    cur.heading = l + 1;
            } else if (para && n == QLatin1String("numPr")) {
                cur.list = true;
            }
        } else if (t == QXmlStreamReader::EndElement && x.name() == QLatin1String("style")) {
            if (para && !id.isEmpty())
                out.insert(id, cur);
            para = false;
        }
    }
    return out;
}

// style_info: the heading level and list-ness a style gives, through its basedOn chain
std::pair<std::optional<int>, bool> styleInfo(const QHash<QString, ParaStyle> &styles, QString id)
{
    std::optional<int> heading;
    bool list = false;
    for (int hop = 0; hop < 16 && !id.isEmpty(); ++hop) {
        auto it = styles.constFind(id);
        if (it == styles.cend())
            break;
        if (!heading)
            heading = it->heading;
        list = list || it->list;
        id = it->basedOn;
    }
    return {heading, list};
}

class DocParser {
public:
    explicit DocParser(const QHash<QString, ParaStyle> &styles) : m_styles(styles) {}
    Document doc;

    void run(const Part &p)
    {
        QXmlStreamReader x(p.bytes);
        while (!x.atEnd() && !full()) {
            const auto t = x.readNext();
            if (m_skip > 0) {
                if (t == QXmlStreamReader::StartElement) ++m_skip;
                else if (t == QXmlStreamReader::EndElement) --m_skip;
                continue;
            }
            if (t == QXmlStreamReader::StartElement)
                start(x);
            else if (t == QXmlStreamReader::EndElement)
                end(x.name());
            else if ((t == QXmlStreamReader::Characters || t == QXmlStreamReader::EntityReference) && m_inT)
                pushText(x.text());
        }
        if (x.hasError() && x.error() != QXmlStreamReader::PrematureEndOfDocumentError && doc.blocks.isEmpty())
            m_broken = true;
        if (p.truncated || full())
            doc.truncated = true;
    }
    bool broken() const { return m_broken; }

private:
    struct Para {
        QString style;
        std::optional<int> outline, ilvl;
        bool numbered = false, noNumber = false, pageBreakBefore = false, image = false;
        QList<Span> spans;
    };
    struct TableBuild {
        QList<QStringList> rows;
        QString cell;
        bool inCell = false;
    };

    bool full() const { return doc.blocks.size() >= kMaxBlocks || m_text >= kMaxText; }

    void start(QXmlStreamReader &x)
    {
        const auto n = x.name();
        if (n == QLatin1String("p")) {
            m_para = Para{};
        } else if (n == QLatin1String("pPr")) {
            m_inPPr = true;
        } else if (n == QLatin1String("pStyle") && m_inPPr && m_para) {
            m_para->style = attr(x, QLatin1String("val"));
        } else if (n == QLatin1String("outlineLvl") && m_inPPr && m_para) {
            bool ok = false;
            const int l = attr(x, QLatin1String("val")).toInt(&ok);
            if (ok) m_para->outline = l;
        } else if (n == QLatin1String("numPr") && m_inPPr) {
            m_inNumPr = true;
            if (m_para) m_para->numbered = true;
        } else if (n == QLatin1String("ilvl") && m_inNumPr && m_para) {
            bool ok = false;
            const int l = attr(x, QLatin1String("val")).toInt(&ok);
            if (ok) m_para->ilvl = std::min(l, 8);
        } else if (n == QLatin1String("numId") && m_inNumPr && m_para) {
            if (attr(x, QLatin1String("val")) == QLatin1String("0")) m_para->noNumber = true; // numbering taken off
        } else if (n == QLatin1String("pageBreakBefore") && m_inPPr && m_para) {
            m_para->pageBreakBefore = toggle(x.attributes());
        } else if (n == QLatin1String("rPr")) {
            m_inRPr = true;
        } else if (n == QLatin1String("r")) {
            m_bold = m_italic = false;
        } else if (n == QLatin1String("b") && m_inRPr && !m_inPPr) {
            m_bold = toggle(x.attributes());
        } else if (n == QLatin1String("i") && m_inRPr && !m_inPPr) {
            m_italic = toggle(x.attributes());
        } else if (n == QLatin1String("t") && !m_inPPr) {
            m_inT = true;
        } else if ((n == QLatin1String("tab") || n == QLatin1String("ptab")) && !m_inPPr && !m_inRPr) {
            pushText(u"    ");
        } else if (n == QLatin1String("br") && !m_inPPr) {
            if (attr(x, QLatin1String("type")) == QLatin1String("page"))
                pageBreak();
            else
                pushText(u"\n");
        } else if (n == QLatin1String("cr") && !m_inPPr) {
            pushText(u"\n");
        } else if (n == QLatin1String("noBreakHyphen")) {
            pushText(u"-");
        } else if (n == QLatin1String("drawing") || n == QLatin1String("pict") || n == QLatin1String("object")) {
            if (m_para) m_para->image = true;
            m_skip = 1;
        } else if (n == QLatin1String("Fallback") || n == QLatin1String("sectPr") || n == QLatin1String("txbxContent")) {
            m_skip = 1;
        } else if (n == QLatin1String("tbl")) {
            m_tables.append(TableBuild{});
        } else if (n == QLatin1String("tr") && !m_tables.isEmpty()) {
            if (m_tables.last().rows.size() < kMaxTableRows) m_tables.last().rows.append(QStringList());
            else doc.truncated = true;
        } else if (n == QLatin1String("tc") && !m_tables.isEmpty()) {
            m_tables.last().cell.clear();
            m_tables.last().inCell = true;
        }
    }

    void end(QStringView n)
    {
        if (n == QLatin1String("t")) m_inT = false;
        else if (n == QLatin1String("pPr")) m_inPPr = false;
        else if (n == QLatin1String("numPr")) m_inNumPr = false;
        else if (n == QLatin1String("rPr")) m_inRPr = false;
        else if (n == QLatin1String("p")) finishPara();
        else if (n == QLatin1String("tc") && !m_tables.isEmpty()) {
            TableBuild &t = m_tables.last();
            if (!t.rows.isEmpty() && t.rows.size() <= kMaxTableRows)
                t.rows.last().append(t.cell.trimmed().left(kMaxCell));
            t.cell.clear();
            t.inCell = false;
        } else if (n == QLatin1String("tbl") && !m_tables.isEmpty()) {
            TableBuild t = m_tables.takeLast();
            if (!m_tables.isEmpty()) { // a table in a cell: its text joins the cell
                QStringList lines;
                for (const QStringList &r : t.rows)
                    lines << r.join(u' ');
                cellAppend(lines.join(u'\n'));
            } else if (!t.rows.isEmpty()) {
                Block b;
                b.type = Block::Table;
                b.rows = t.rows;
                push(b);
            }
        }
    }

    void cellAppend(const QString &text)
    {
        TableBuild &t = m_tables.last();
        if (!t.cell.isEmpty() && !text.isEmpty())
            t.cell += u'\n';
        pushCapped(t.cell, text, kMaxCell);
    }

    void push(const Block &b)
    {
        if (full()) { doc.truncated = true; return; }
        doc.blocks.append(b);
    }

    void pushText(QStringView text)
    {
        if (!m_para || text.isEmpty())
            return;
        m_text += int(text.size());
        QList<Span> &s = m_para->spans;
        if (!s.isEmpty() && s.last().bold == m_bold && s.last().italic == m_italic)
            s.last().text += text;
        else
            s.append(Span{text.toString(), m_bold, m_italic});
    }

    void pageBreak()
    {
        if (!m_tables.isEmpty())
            return;
        if (m_para && !m_para->spans.isEmpty()) { // the text before the break is its own paragraph
            Para rest = *m_para;
            rest.spans.clear();
            finishPara();
            m_para = rest;
        }
        Block b;
        b.type = Block::PageBreak;
        push(b);
    }

    void finishPara()
    {
        if (!m_para)
            return;
        Para p = *m_para;
        m_para.reset();
        QString text;
        for (const Span &s : p.spans) text += s.text;
        if (!m_tables.isEmpty()) {
            cellAppend(text);
            return;
        }
        if (p.pageBreakBefore && !doc.blocks.isEmpty())
            pageBreak();
        const auto [styleHeading, styleList] = styleInfo(m_styles, p.style);
        Block b;
        if (p.outline && *p.outline < 9) {
            b.type = Block::Heading;
            b.level = *p.outline + 1;
        } else if (styleHeading) {
            b.type = Block::Heading;
            b.level = *styleHeading;
        } else if ((p.numbered || styleList) && !p.noNumber) {
            b.type = Block::ListItem;
            b.level = p.ilvl.value_or(0);
        }
        b.spans = p.spans;
        if (text.trimmed().isEmpty()) {
            b = Block{}; // a blank line; a run of them is one
            if (!doc.blocks.isEmpty() && ((doc.blocks.last().type == Block::Paragraph && doc.blocks.last().spans.isEmpty()) || doc.blocks.last().type == Block::PageBreak)) {
                if (p.image) { Block i; i.type = Block::Image; push(i); }
                return;
            }
        }
        if (!(text.trimmed().isEmpty() && p.image))
            push(b);
        if (p.image) {
            Block i;
            i.type = Block::Image;
            push(i);
        }
    }

    QHash<QString, ParaStyle> m_styles;
    std::optional<Para> m_para;
    QList<TableBuild> m_tables;
    bool m_inPPr = false, m_inRPr = false, m_inNumPr = false, m_inT = false, m_bold = false, m_italic = false;
    bool m_broken = false;
    int m_skip = 0, m_text = 0;
};

// ---- workbooks ----------------------------------------------------------------------------------------------

// "BC12" → (11, 54); nullopt when it isn't a cell reference
std::optional<std::pair<int, int>> cellRef(QStringView ref)
{
    int col = 0, i = 0;
    while (i < ref.size() && ref[i].isLetter()) {
        col = col * 26 + (ref[i].toUpper().unicode() - 'A' + 1);
        if (col > 16384) return std::nullopt;
        ++i;
    }
    bool ok = false;
    const int row = ref.mid(i).toInt(&ok);
    if (i == 0 || !ok || row < 1)
        return std::nullopt;
    return std::pair{row - 1, col - 1};
}

QString numberText(const QString &raw) // Excel's General: up to 15 significant digits, no trailing zeros
{
    bool ok = false;
    const double d = raw.toDouble(&ok);
    return ok ? QString::number(d, 'g', 15) : raw;
}

QStringList parseSharedStrings(const Part *p, bool *truncated)
{
    QStringList out;
    if (!p)
        return out;
    if (p->truncated) *truncated = true;
    QXmlStreamReader x(p->bytes);
    QString cur;
    bool inT = false, inSi = false;
    int phonetic = 0;
    while (!x.atEnd()) {
        const auto t = x.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const auto n = x.name();
            if (n == QLatin1String("si")) { inSi = true; cur.clear(); }
            else if (n == QLatin1String("rPh")) ++phonetic; // furigana isn't the cell's text
            else if (n == QLatin1String("t")) inT = inSi && phonetic == 0;
        } else if (t == QXmlStreamReader::EndElement) {
            const auto n = x.name();
            if (n == QLatin1String("t")) inT = false;
            else if (n == QLatin1String("rPh")) --phonetic;
            else if (n == QLatin1String("si")) { out << cur; inSi = false; }
        } else if (t == QXmlStreamReader::Characters && inT) {
            pushCapped(cur, x.text(), kMaxCell);
        }
    }
    return out;
}

void parseSheet(const Part &p, const QStringList &shared, Workbook *w)
{
    if (p.truncated) w->truncated = true;
    QXmlStreamReader x(p.bytes);
    int row = -1, nextCol = 0, col = 0;
    QString type, value;
    bool inV = false, inIs = false, inT = false, inCell = false;
    int lastRow = -1, lastCol = -1;
    QHash<int, QHash<int, QString>> cells;
    while (!x.atEnd()) {
        const auto t = x.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const auto n = x.name();
            if (n == QLatin1String("row")) {
                bool ok = false;
                const int r = attr(x, QLatin1String("r")).toInt(&ok);
                row = ok && r > 0 ? r - 1 : row + 1;
                nextCol = 0;
            } else if (n == QLatin1String("c")) {
                inCell = true;
                type = attr(x, QLatin1String("t"));
                value.clear();
                if (auto ref = cellRef(attr(x, QLatin1String("r")))) {
                    row = ref->first;
                    col = ref->second;
                } else {
                    col = nextCol;
                }
                nextCol = col + 1;
            } else if (inCell && n == QLatin1String("v")) {
                inV = true;
            } else if (inCell && n == QLatin1String("is")) {
                inIs = true;
            } else if (inIs && n == QLatin1String("t")) {
                inT = true;
            } else if (inIs && n == QLatin1String("rPh")) {
                x.skipCurrentElement();
            }
        } else if (t == QXmlStreamReader::EndElement) {
            const auto n = x.name();
            if (n == QLatin1String("v")) inV = false;
            else if (n == QLatin1String("t")) inT = false;
            else if (n == QLatin1String("is")) inIs = false;
            else if (n == QLatin1String("c")) {
                inCell = false;
                QString text;
                if (type == QLatin1String("s")) {
                    bool ok = false;
                    const int i = value.toInt(&ok);
                    text = ok && i >= 0 && i < shared.size() ? shared.at(i) : QString();
                } else if (type == QLatin1String("b")) {
                    text = value == QLatin1String("1") ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
                } else if (type == QLatin1String("inlineStr") || type == QLatin1String("str") || type == QLatin1String("e")) {
                    text = value;
                } else {
                    text = numberText(value);
                }
                if (text.isEmpty() || row < 0)
                    continue;
                if (row >= kSheetRows) { w->moreRows = true; continue; }
                if (col >= kSheetCols) { w->moreCols = true; continue; }
                cells[row][col] = text.left(kMaxCell);
                lastRow = std::max(lastRow, row);
                lastCol = std::max(lastCol, col);
            }
        } else if (t == QXmlStreamReader::Characters && (inV || inT)) {
            pushCapped(value, x.text(), kMaxCell);
        }
    }
    for (int r = 0; r <= lastRow; ++r) {
        QStringList line;
        const auto rc = cells.value(r);
        for (int c = 0; c <= lastCol; ++c)
            line << rc.value(c);
        w->rows << line;
    }
}

// ---- presentations --------------------------------------------------------------------------------------------

// parse_slide: the title placeholder's text, and the other paragraphs with their level
std::pair<Slide, bool> parseSlide(const Part &p)
{
    Slide slide;
    bool full = false;
    struct Shape {
        bool title = false;
        QList<QPair<int, QString>> paras;
    };
    std::optional<Shape> shape;
    std::optional<QPair<int, QString>> para;
    bool inT = false;
    int skip = 0;
    auto add = [&](const QList<QPair<int, QString>> &lines, bool title) {
        if (title && slide.title.isEmpty()) {
            QStringList texts;
            for (const auto &l : lines) texts << l.second;
            slide.title = texts.join(u' ').replace(u'\n', u' ');
            return;
        }
        for (const auto &l : lines) {
            if (slide.lines.size() >= kMaxSlideLines) { full = true; return; }
            slide.lines << l;
        }
    };
    QXmlStreamReader x(p.bytes);
    while (!x.atEnd()) {
        const auto t = x.readNext();
        if (skip > 0) {
            if (t == QXmlStreamReader::StartElement) ++skip;
            else if (t == QXmlStreamReader::EndElement) --skip;
            continue;
        }
        if (t == QXmlStreamReader::StartElement) {
            const auto n = x.name();
            if (n == QLatin1String("sp")) shape = Shape{};
            else if (n == QLatin1String("ph") && shape) {
                const auto ty = attr(x, QLatin1String("type"));
                shape->title = ty == QLatin1String("title") || ty == QLatin1String("ctrTitle");
            } else if (n == QLatin1String("p")) para = QPair<int, QString>(0, QString());
            else if (n == QLatin1String("pPr") && para) {
                bool ok = false;
                const int l = attr(x, QLatin1String("lvl")).toInt(&ok);
                para->first = ok ? std::clamp(l, 0, 8) : 0;
            } else if (n == QLatin1String("t")) inT = para.has_value();
            else if (n == QLatin1String("br") && para) para->second += u'\n';
            else if (n == QLatin1String("Fallback")) skip = 1;
        } else if (t == QXmlStreamReader::EndElement) {
            const auto n = x.name();
            if (n == QLatin1String("t")) inT = false;
            else if (n == QLatin1String("p") && para) {
                const QString text = para->second.trimmed();
                const int level = para->first;
                para.reset();
                if (!text.isEmpty()) {
                    if (shape) shape->paras << QPair<int, QString>(level, text);
                    else add({{level, text}}, false);
                }
            } else if (n == QLatin1String("sp") && shape) {
                const Shape s = *shape;
                shape.reset();
                add(s.paras, s.title);
            }
        } else if (t == QXmlStreamReader::Characters && inT && para) {
            pushCapped(para->second, x.text(), kMaxCell * 4);
        }
    }
    return {slide, full};
}

} // namespace

Kind kindOf(const QString &name)
{
    const QString ext = QFileInfo(name).suffix().toLower();
    static const QSet<QString> doc{"docx", "docm", "dotx", "dotm"}, book{"xlsx", "xlsm", "xltx", "xltm"},
        deck{"pptx", "pptm", "ppsx", "ppsm", "potx", "potm"};
    if (doc.contains(ext)) return Kind::Document;
    if (book.contains(ext)) return Kind::Workbook;
    if (deck.contains(ext)) return Kind::Presentation;
    return Kind::None;
}

QString errorText(Error e)
{
    switch (e) {
    case Error::TooLarge: return QStringLiteral("文件太大，无法预览");       // preview.office_too_large
    case Error::Protected: return QStringLiteral("这个文件受密码保护");     // preview.office_protected
    case Error::Malformed: return QStringLiteral("无法预览这个文件");       // preview.office_unreadable
    case Error::None: break;
    }
    return {};
}

QString Block::text() const
{
    QString t;
    for (const Span &s : spans) t += s.text;
    return t;
}

QString columnName(int index)
{
    QString out;
    for (int n = index + 1; n > 0; n = (n - 1) / 26)
        out.prepend(QChar(u'A' + (n - 1) % 26));
    return out;
}

QString sheetNote(const Workbook &w) // office.rs (app) 1238-1247
{
    const QLocale loc;
    const QString rows = loc.toString(kSheetRows), cols = loc.toString(kSheetCols);
    if (w.moreRows && w.moreCols) return QStringLiteral("只显示前 %1 行、%2 列").arg(rows, cols);
    if (w.moreRows) return QStringLiteral("只显示前 %1 行").arg(rows);
    if (w.moreCols) return QStringLiteral("只显示前 %1 列").arg(cols);
    return w.truncated ? QStringLiteral("预览内容已截断") : QString();
}

Error readDocument(const QString &path, Document *out)
{
    Package pkg;
    if (Error e = pkg.open(path); e != Error::None)
        return e;
    // rels and content types first, then the main part and its styles
    if (!pkg.read([](const QString &n) { return n.endsWith(QLatin1String(".rels")) ? kMaxMeta : 0; }))
        return Error::Malformed;
    const QList<Rel> root = parseRels(pkg.find(relsName({})), {});
    QString main = relOf(root, QLatin1String("/officeDocument"));
    if (main.isEmpty()) main = QStringLiteral("word/document.xml");
    const QList<Rel> mainRels = parseRels(pkg.find(relsName(main)), main);
    QString styles = relOf(mainRels, QLatin1String("/styles"));
    if (styles.isEmpty()) styles = dirOf(main) + QStringLiteral("styles.xml");
    const QString mainL = main.toLower(), stylesL = styles.toLower();
    pkg.read([&](const QString &n) { return n == mainL ? kMaxPart : n == stylesL ? kMaxStyles : 0; });
    const Part *body = pkg.find(main);
    if (!body)
        return Error::Malformed;
    DocParser parser(parseStyles(pkg.find(styles)));
    parser.run(*body);
    if (parser.broken())
        return Error::Malformed;
    *out = parser.doc;
    return Error::None;
}

Error readWorkbook(const QString &path, int sheet, Workbook *out)
{
    Package pkg;
    if (Error e = pkg.open(path); e != Error::None)
        return e;
    if (!pkg.read([](const QString &n) { return n.endsWith(QLatin1String(".rels")) ? kMaxMeta : 0; }))
        return Error::Malformed;
    const QList<Rel> root = parseRels(pkg.find(relsName({})), {});
    QString main = relOf(root, QLatin1String("/officeDocument"));
    if (main.isEmpty()) main = QStringLiteral("xl/workbook.xml");
    const QList<Rel> rels = parseRels(pkg.find(relsName(main)), main);
    QString shared = relOf(rels, QLatin1String("/sharedStrings"));
    if (shared.isEmpty()) shared = dirOf(main) + QStringLiteral("sharedStrings.xml");
    const QString mainL = main.toLower(), sharedL = shared.toLower();
    pkg.read([&](const QString &n) { return n == mainL ? kMaxMeta : n == sharedL ? kMaxPart : 0; });
    const Part *book = pkg.find(main);
    if (!book)
        return Error::Malformed;
    Workbook w;
    QStringList targets;
    QXmlStreamReader x(book->bytes);
    while (!x.atEnd())
        if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("sheet")) {
            const auto state = attr(x, QLatin1String("state"));
            if (state == QLatin1String("hidden") || state == QLatin1String("veryHidden"))
                continue;
            w.names << attr(x, QLatin1String("name"));
            targets << relById(rels, relId(x));
        }
    if (w.names.isEmpty())
        return Error::Malformed;
    w.index = std::clamp(sheet, 0, int(w.names.size()) - 1);
    const QString target = targets.at(w.index).toLower();
    if (!target.isEmpty())
        pkg.read([&](const QString &n) { return n == target ? kMaxPart : 0; });
    const QStringList strings = parseSharedStrings(pkg.find(shared), &w.truncated);
    if (const Part *s = target.isEmpty() ? nullptr : pkg.find(target))
        parseSheet(*s, strings, &w);
    *out = w;
    return Error::None;
}

Error readPresentation(const QString &path, Presentation *out)
{
    Package pkg;
    if (Error e = pkg.open(path); e != Error::None)
        return e;
    if (!pkg.read([](const QString &n) { return n.endsWith(QLatin1String(".rels")) ? kMaxMeta : 0; }))
        return Error::Malformed;
    const QList<Rel> root = parseRels(pkg.find(relsName({})), {});
    QString main = relOf(root, QLatin1String("/officeDocument"));
    if (main.isEmpty()) main = QStringLiteral("ppt/presentation.xml");
    const QList<Rel> rels = parseRels(pkg.find(relsName(main)), main);
    QString thumb = relOf(root, QLatin1String("/thumbnail"));
    if (thumb.isEmpty()) thumb = QStringLiteral("docProps/thumbnail.jpeg");
    const QString mainL = main.toLower(), thumbL = thumb.toLower();
    pkg.read([&](const QString &n) { return n == mainL ? kMaxMeta : n == thumbL ? kMaxThumbnail : 0; });
    const Part *pres = pkg.find(main);
    if (!pres)
        return Error::Malformed;
    Presentation deck;
    QStringList slides;
    QXmlStreamReader x(pres->bytes);
    while (!x.atEnd())
        if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("sldId")) {
            ++deck.count;
            if (slides.size() < kMaxSlides)
                slides << relById(rels, relId(x)).toLower();
        }
    deck.truncated = deck.count > kMaxSlides;
    if (const Part *t = pkg.find(thumb); t && !t->truncated)
        deck.thumbnail = t->bytes;
    const QSet<QString> wanted(slides.cbegin(), slides.cend());
    pkg.read([&](const QString &n) { return wanted.contains(n) ? kMaxSlide : 0; }, kMaxSlidesTotal);
    for (const QString &s : slides) {
        const Part *p = s.isEmpty() ? nullptr : pkg.find(s);
        if (!p) {
            deck.truncated = deck.truncated || !s.isEmpty();
            deck.slides << Slide{};
            continue;
        }
        auto [slide, full] = parseSlide(*p);
        deck.truncated = deck.truncated || full || p->truncated;
        deck.slides << slide;
    }
    *out = deck;
    return Error::None;
}

} // namespace erabu::preview::office
