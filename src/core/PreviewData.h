// What the preview pane, Quick Look and the Properties dialog show of an item, read without any UI: Arke's
// crates/app/src/explorer/preview/load.rs (what is read for each kind of file), preview.rs (the limits),
// pane.rs (the Info rows), quick_look.rs (the details line), properties/*.rs (facts, space, checksum) and the Linux
// tools it asks (crates/platform/src/linux/{pdf,ffprobe,thumbnailer,file_details}.rs), ported line by line where the
// parity table docs/arke-parity/preview.md points. Everything here is synchronous and runs on a worker
// (PreviewController, PropertiesController); the functions that only parse are unit tested in tests/tst_preview.cpp.
#pragma once

#include "OfficePreview.h"
#include <QDateTime>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <optional>

class QIODevice;

namespace erabu::preview {

// crates/app/src/explorer/preview.rs:105-119
inline constexpr int kPreviewDelayMs = 80;      // PREVIEW_DELAY: the cursor rests this long before a read
inline constexpr int kLoadingGraceMs = 250;     // LOADING_GRACE: the skeleton only after this long
inline constexpr int kImageSide = 1600;         // IMAGE_SIDE: long side of image previews
inline constexpr qint64 kTextHead = 64 * 1024;  // TEXT_HEAD: bytes read for text previews
inline constexpr int kFolderItems = 500;        // FOLDER_ITEMS
inline constexpr int kArchiveItems = 300;       // ARCHIVE_ITEMS
inline constexpr int kKindsShown = 6;           // preview.rs:1265-1266 KINDS_SHOWN (multi-selection summary)
inline constexpr qint64 kMaxImageSource = 256ll << 20; // arke_core::filetype::MAX_THUMBNAIL_SOURCE (load.rs:780)
inline constexpr int kToolTimeoutMs = 8000;     // platform/src/linux/thumbnailer.rs:37 TIMEOUT

// ---- text: crates/formats/src/text.rs --------------------------------------------------------------------------
enum class Encoding { Utf8, Utf16Le, Utf16Be, Legacy };
QString encodingLabel(Encoding e); // text.rs:26-33; Legacy reads as preview.encoding_legacy
struct Decoded {
    QString text;
    Encoding encoding = Encoding::Utf8;
};
// BOM, UTF-16 without BOM, NUL = binary (nullopt), UTF-8 (a cut tail, a few broken bytes), else the legacy
// code page. Arke's legacy decoder is the system ANSI page; on Linux that is UTF-8 already, so the legacy guess is
// the one HX-Erabu's archive names use (CP932 / GB18030 / BIG5, archive/Codec.cpp guessEncoding)
std::optional<Decoded> decodeText(const QByteArray &bytes);
int bomLength(const QByteArray &bytes);
bool isMarkdown(const QString &path); // load.rs:190-194

// ---- photos: crates/formats/src/exif.rs ------------------------------------------------------------------------
struct PhotoInfo {
    QString taken, camera, lens, exposure;
    bool empty() const { return taken.isEmpty() && camera.isEmpty() && lens.isEmpty() && exposure.isEmpty(); }
};
std::optional<PhotoInfo> parseExif(const QByteArray &tiff); // exif.rs:293 parse: a TIFF block ("II*\0" / "MM\0*")
std::optional<PhotoInfo> photoInfo(const QString &path);    // the EXIF block of a JPEG (APP1) or a TIFF file

// ---- video and audio: platform/src/linux/ffprobe.rs, core/src/media_info.rs ----------------------------------
struct MediaDetails {
    int width = 0, height = 0;
    qint64 durationMs = -1;
    qint64 bitrate = 0;        // bits per second
    quint32 frameRate = 0;     // frames per 1000 s
    bool empty() const { return width <= 0 && durationMs < 0 && bitrate <= 0 && frameRate == 0; }
};
std::optional<MediaDetails> parseFfprobe(const QByteArray &json); // ffprobe.rs:77-124
std::optional<MediaDetails> mediaDetails(const QString &path);    // ffprobe.rs:24 (nullopt without ffprobe)
QString formatDuration(qint64 ms);       // media_info.rs:79
QString formatBitrate(qint64 bitsPerSecond); // media_info.rs:91
QString formatFrameRate(quint32 per1000s);   // media_info.rs:98

// ---- PDF: platform/src/linux/pdf.rs ---------------------------------------------------------------------------
struct PdfInfo {
    int pages = 0;
    QSizeF size; // points, turned as shown
};
PdfInfo parsePdfInfo(const QString &pdfinfoOutput); // pdf.rs:50
QSize fitPage(double w, double h, QSize max);       // pdf.rs:28
bool canRenderPdf();                                 // pdf.rs:107
// page (0-based, past the end = the last) rendered into `pngOut` within `max` device pixels; pages in the document,
// 0 when it cannot be read (damaged, protected) or poppler's tools are missing
int renderPdfPage(const QString &path, int page, QSize max, const QString &pngOut);

// Quick Look's page keys (preview.rs:355-367 turned)
enum class Turn { Prev, Next, First, Last };
int turned(int page, int pages, Turn turn); // -1 at the ends

// ---- .gz: load.rs:373-424, arke_core::gzip::inspect -----------------------------------------------------------
struct GzipInner {
    QString name;        // stored name, else the file's own name without .gz
    qint64 size = -1;    // ISIZE, -1 unknown
    QByteArray head;     // at most kTextHead of the content
};
std::optional<GzipInner> inspectGzip(const QString &path);
QString gzipSummary(const GzipInner &g); // load.rs:419

// ---- what an item is ------------------------------------------------------------------------------------------
struct Facts {
    QString path, name, folder;
    bool exists = false, isDir = false, isLink = false;
    QString linkTarget;
    QString mime, mimeComment, iconName;
    qint64 size = 0;
    qint64 onDisk = -1;     // blocks * 512 (file_details.rs), -1 unknown
    QDateTime created, modified, accessed;
    bool readOnly = false;  // no write bit (file_details.rs:96-118)
    bool hidden = false;    // a dot name
};
Facts facts(const QString &path);
// the MIME type by content first ("无视后缀": a renamed video is a video), the name only when the bytes say nothing
QString sniffMime(const QString &path);
QString typeLabel(const Facts &f); // arke_core::format::type_label: the type's name
QString formatSize(qint64 bytes);
QString formatTime(const QDateTime &t);     // the list's short form
QString formatTimeLong(const QDateTime &t); // shell.format_time_long

// ---- folder and archive listings ------------------------------------------------------------------------------
struct Item {
    QString name;   // archive rows: the path inside the archive
    bool isDir = false;
    qint64 size = -1;
    QString mime;
    int depth = 0;  // archive rows, tree order
};
struct FolderList {
    QList<Item> entries;
    int total = 0;
    bool readable = true;
};
// load.rs:198-215: folders first, natural name order, without what the listing would hide, at most `limit`
FolderList listFolder(const QString &path, bool showHidden, int limit = kFolderItems);

struct ArchiveList {
    QList<Item> rows;
    int files = 0, dirs = 0;
    qint64 size = 0;
    bool complete = true;
    bool locked = false;   // PreviewBody::Locked: names or data need a password not given yet
    QString error;         // PreviewBody::Unreadable
    QString disguise;      // HX-Erabu's own: how the archive hides (a video with a 7z after it, Apate, renamed ...)
};
ArchiveList listArchive(const QString &path, int limit, const std::atomic_bool *cancel = nullptr);
QString archiveSummary(const ArchiveList &a); // pane.rs:2052

// ---- one read -------------------------------------------------------------------------------------------------
enum class Kind { Loading, Image, Text, Markdown, Gzip, Archive, Folder, Pdf, Video, Audio, Document, Workbook, Slides, Nothing, Unreadable, Locked };
QString kindName(Kind k);

struct Options {
    bool showHidden = false;
    QSize pdfTarget{1200, 1600}; // device pixels
    QString scratch;             // where rendered PDF pages and video frames go
    int sheet = 0;               // which sheet of a workbook (office.rs: a click on a sheet tab)
    const std::atomic_bool *cancel = nullptr;
    bool probeMedia = true;      // ffprobe / thumbnailers (tests turn the external programs off)
    // whether Qt decodes the picture at path, and its size as shown (EXIF-turned); given by the app (Qt Gui): this
    // library is Qt Core only. Unset: no picture is decoded (pictures preview as Nothing)
    std::function<bool(const QString &path, QSize *shown)> imageProbe;
};

struct Loaded {
    Kind kind = Kind::Nothing;
    Facts facts;
    QString imageFile;       // what the stage draws: the file itself, a rendered page, a video's frame
    QSize pixelSize;         // the picture's own size, EXIF-turned
    bool showsPixelSize = false; // load.rs:573: not for a video's frame or a drawing
    std::optional<PhotoInfo> photo;
    QString text;            // Text / Markdown / a .gz's small text
    Encoding encoding = Encoding::Utf8;
    bool textGoesOn = false; // only the head was read
    QString lang;            // the file's extension, for the code view
    std::optional<GzipInner> gzip;
    ArchiveList archive;
    FolderList folder;
    int pages = 0, page = 0;
    std::optional<MediaDetails> media;
    QString reason;          // Unreadable
    office::Document document; // Document (office.rs)
    office::Workbook workbook; // Workbook: the sheet `workbook.index`
    office::Presentation deck; // Slides; imageFile is its thumbnail when one decodes
};
Loaded load(const QString &path, const Options &opt);

// ---- what is said of it ---------------------------------------------------------------------------------------
struct Row {
    QString key;   // Arke's locale key ("col.type", "preview.dimensions"), which also picks the row's icon
    QString label; // zh-CN as Arke's crates/app/locales/*.yml has it
    QString value;
};
QString label(const QString &key);
QString detailIcon(const QString &key); // pane.rs:1997-2030 as HX-UI icon names

enum class FolderTotal { None, Ask, Calculating, Known, Unknown };
// pane.rs:898-981 preview_details; `total` is the folder's size once known
QList<Row> detailRows(const Loaded &l, FolderTotal state, qint64 total);
// quick_look.rs:551-605 look_meta
QString lookMeta(const Loaded &l, FolderTotal state, qint64 total);

// preview.rs:1155-1262: a multiple selection's summary
struct Summary {
    int count = 0, files = 0, dirs = 0;
    qint64 size = 0;         // the files' (folders are counted once walked: uncountedDirs)
    int uncountedDirs = 0;
    QDateTime oldest, newest;
    struct Kind {
        QString label, mime;
        int count = 0;
    };
    QList<Kind> kinds;       // most first, at most kKindsShown
    int otherKinds = 0;      // items of the types left out
};
Summary summarize(const QStringList &paths);
QString modifiedRange(const Summary &s); // preview.rs:1155

// ---- space and checksum (Properties; folder_total.rs) -------------------------------------------------------
enum class Category { Code, Video, Images, Documents, Audio, Archives, Other };
inline constexpr int kCategories = 7;
Category categoryOf(const QString &name);  // core/src/dirsize.rs:284-323
QString categoryName(Category c);          // properties/cards.rs:252-262
struct Usage {
    qint64 bytes = 0, onDisk = 0, files = 0, folders = 0;
    bool partial = false;                  // something could not be read
    qint64 categories[kCategories] = {};
    QList<QPair<QString, qint64>> children; // what each item directly inside holds
    QList<QPair<QString, qint64>> largest(int n) const; // dirsize.rs:344
};
// every item under the paths; `report` every ~100 ms of work with the usage so far; stops early on cancel
Usage walk(const QStringList &paths, const std::atomic_bool &cancel, const std::function<void(const Usage &)> &report = {});
// properties/hash.rs: SHA-256 in lowercase hex; nullopt when cancelled; `percent` whenever it changes
std::optional<QString> sha256(const QString &path, const std::atomic_bool &cancel, const std::function<void(int)> &percent,
                              QString *error = nullptr);
// file_details.rs:96-118: read-only takes every write bit away, clearing it gives the owner its back
bool setReadOnly(const QStringList &paths, bool on, bool inside, QString *error);

} // namespace erabu::preview
