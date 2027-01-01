// Office Open XML text previews: a .docx's blocks, an .xlsx sheet's cells, a .pptx's slide text. A port of Arke's
// crates/formats/src/office.rs (rev df73254) cut to what the preview shows as text: the package is a zip read with
// libarchive, every part is read up to a cap (a zip bomb ends in a truncated preview), XML with QXmlStreamReader.
// Left out (docs/arke-parity/preview.md 3.23): cell looks (fills, borders, fonts, number formats), column widths,
// merges and the embedded slide thumbnail.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace erabu::preview::office {

inline constexpr qint64 kMaxFile = 50 * 1024 * 1024; // MAX_FILE
inline constexpr int kMaxBlocks = 800;                // MAX_BLOCKS
inline constexpr int kSheetRows = 200;                // SHEET_ROWS
inline constexpr int kSheetCols = 40;                 // SHEET_COLS
inline constexpr int kMaxSlides = 300;                // MAX_SLIDES

enum class Kind { None, Document, Workbook, Presentation };
Kind kindOf(const QString &name); // office_kind: by extension; .doc / .xls / .ppt are not read

enum class Error { None, TooLarge, Protected, Malformed };
QString errorText(Error e); // preview.office_too_large / office_protected / office_unreadable

struct Span {
    QString text;
    bool bold = false, italic = false;
    bool operator==(const Span &) const = default;
};
struct Block {
    enum Type { Heading, Paragraph, ListItem, Table, PageBreak, Image } type = Paragraph;
    int level = 0;            // Heading: 1-based; ListItem: depth from 0
    QList<Span> spans;        // Heading / Paragraph / ListItem
    QList<QStringList> rows;  // Table
    QString text() const;     // the spans' text
};
struct Document {
    QList<Block> blocks;
    bool truncated = false;
};

struct Workbook {
    QStringList names;        // visible sheets, tab order
    int index = 0;            // which of them `rows` is
    QList<QStringList> rows;  // from row 1 / column A, to the last used row and column, at most kSheetRows × kSheetCols
    bool moreRows = false, moreCols = false, truncated = false;
};
QString columnName(int index); // 0 → A, 26 → AA
QString sheetNote(const Workbook &w); // preview.sheet_partial / sheet_more_rows / sheet_more_cols / office_truncated

struct Slide {
    QString title;
    QList<QPair<int, QString>> lines; // indent level, text
};
struct Presentation {
    QList<Slide> slides; // show order, at most kMaxSlides
    int count = 0;
    bool truncated = false;
    QByteArray thumbnail; // docProps/thumbnail.jpeg, usually the first slide (empty when missing or over the cap)
};

Error readDocument(const QString &path, Document *out);
Error readWorkbook(const QString &path, int sheet, Workbook *out);
Error readPresentation(const QString &path, Presentation *out);

} // namespace erabu::preview::office
