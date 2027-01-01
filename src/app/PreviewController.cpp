#include "PreviewController.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>

namespace p = erabu::preview;

namespace {

QString iconUrl(const QString &name)
{
    return QStringLiteral("image://erabu-icon/") + name;
}

QString mimeIcon(const QString &mime)
{
    static const QMimeDatabase db;
    if (mime == QLatin1String("inode/directory"))
        return QStringLiteral("folder");
    const QMimeType t = db.mimeTypeForName(mime);
    return t.isValid() ? t.iconName() : QStringLiteral("unknown");
}

// the picture as shown (EXIF-turned) and whether Qt decodes it at all
bool probeImage(const QString &path, QSize *shown)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (!reader.canRead())
        return false;
    QSize s = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        s.transpose();
    if (shown)
        *shown = s;
    return true;
}

} // namespace

PreviewController::PreviewController(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(p::kPreviewDelayMs);
    connect(&m_timer, &QTimer::timeout, this, &PreviewController::start);
    m_grace.setSingleShot(true);
    m_grace.setInterval(p::kLoadingGraceMs);
    connect(&m_grace, &QTimer::timeout, this, [this] {
        if (m_loaded.kind == p::Kind::Loading) {
            m_skeleton = true;
            emit changed();
        }
    });
}

PreviewController::~PreviewController()
{
    stopWork();
}

void PreviewController::setPath(const QString &path)
{
    if (path == m_path) {
        // the same name, saved again (preview.rs:379-387 saved_since, load.rs:980-1000 show): size or last write moved on
        if (!path.isEmpty() && m_active && path == m_shownPath && m_loaded.kind != p::Kind::Loading) {
            const QFileInfo fi(path);
            if (fi.lastModified() != m_shownModified || (!fi.isDir() && fi.size() != m_shownSize))
                schedule();
        }
        return;
    }
    m_path = path;
    emit pathChanged();
    schedule();
}

void PreviewController::setSelection(const QStringList &paths)
{
    if (paths == m_selection)
        return;
    m_selection = paths;
    emit selectionChanged();
    if (summaryMode()) {
        const p::Summary s = p::summarize(m_selection);
        QVariantList kinds;
        for (const auto &k : s.kinds)
            kinds.append(QVariantMap{{"label", k.label}, {"icon", iconUrl(mimeIcon(k.mime))}, {"count", k.count}});
        QString parts;
        // preview.rs:1209-1218: no "0 files" with only files or only folders
        const QString files = QStringLiteral("%1 个文件").arg(s.files), dirs = QStringLiteral("%1 个文件夹").arg(s.dirs);
        parts = s.dirs == 0 ? files : s.files == 0 ? dirs : QStringLiteral("%1、%2").arg(files, dirs);
        QVariantList rows;
        QString size = p::formatSize(s.size);
        if (s.uncountedDirs > 0)
            size += QStringLiteral("（不含 %1 个文件夹）").arg(s.uncountedDirs); // sel.left_out
        rows.append(QVariantMap{{"key", "preview.total_size"}, {"label", p::label(QStringLiteral("preview.total_size"))}, {"value", size}});
        const QString range = p::modifiedRange(s);
        if (!range.isEmpty())
            rows.append(QVariantMap{{"key", "preview.modified_range"}, {"label", p::label(QStringLiteral("preview.modified_range"))}, {"value", range}});
        m_summary = {{"title", QStringLiteral("已选择 %1 项").arg(s.count)},
                     {"parts", parts},
                     {"rows", rows},
                     {"kinds", kinds},
                     {"other", s.otherKinds > 0 ? QStringLiteral("其他类型 %1 项").arg(s.otherKinds) : QString()}};
    } else {
        m_summary.clear();
    }
    emit changed();
}

void PreviewController::setFallback(const QVariantMap &f)
{
    if (f == m_fallback)
        return;
    m_fallback = f;
    emit changed();
}

void PreviewController::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    if (on) {
        schedule();
    } else {
        // the pane went: its reads stop, and the pictures leave (pane.rs:239-256 clear / forget)
        stopWork();
        m_timer.stop();
        resetTo(p::Kind::Nothing);
        m_shownPath.clear();
        emit changed();
    }
}

void PreviewController::setShowHidden(bool on)
{
    if (on == m_showHidden)
        return;
    m_showHidden = on;
    emit changed();
    if (m_loaded.kind == p::Kind::Folder)
        reload();
}

void PreviewController::setTotalsOnRequest(bool on)
{
    if (on == m_totalsOnRequest)
        return;
    m_totalsOnRequest = on;
    emit changed();
}

void PreviewController::setPageTarget(QSize s)
{
    if (s == m_pageTarget || !s.isValid())
        return;
    m_pageTarget = s;
    emit changed();
}

void PreviewController::setDelay(int ms)
{
    if (ms == m_timer.interval())
        return;
    m_timer.setInterval(std::max(0, ms));
    emit changed();
}

bool PreviewController::summaryMode() const
{
    return m_selection.size() > 1;
}

QString PreviewController::kind() const
{
    if (summaryMode())
        return QStringLiteral("summary");
    if (m_path.isEmpty())
        return QStringLiteral("none");
    return p::kindName(m_loaded.kind);
}

QString PreviewController::name() const
{
    if (!m_loaded.facts.exists && !m_fallback.value(QStringLiteral("name")).toString().isEmpty())
        return m_fallback.value(QStringLiteral("name")).toString();
    if (!m_loaded.facts.name.isEmpty())
        return m_loaded.facts.name;
    return QFileInfo(m_path).fileName();
}

QString PreviewController::mime() const
{
    if (!m_loaded.facts.exists)
        return m_fallback.value(QStringLiteral("mime")).toString();
    return m_loaded.facts.mime;
}

QString PreviewController::iconName() const
{
    const QString m = mime();
    return m.isEmpty() ? QString() : iconUrl(mimeIcon(m));
}

QUrl PreviewController::imageSource() const
{
    return m_loaded.imageFile.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_loaded.imageFile);
}

QUrl PreviewController::baseUrl() const
{
    return m_loaded.facts.folder.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_loaded.facts.folder + u'/');
}

int PreviewController::total() const
{
    return m_loaded.kind == p::Kind::Folder ? m_loaded.folder.total : int(m_loaded.archive.rows.size());
}

int PreviewController::more() const
{
    if (m_loaded.kind == p::Kind::Folder)
        return std::max(0, m_loaded.folder.total - int(m_loaded.folder.entries.size()));
    return 0;
}

QString PreviewController::listSummary() const
{
    if (m_loaded.kind == p::Kind::Archive)
        return p::archiveSummary(m_loaded.archive);
    if (m_loaded.gzip)
        return p::gzipSummary(*m_loaded.gzip);
    return {};
}

QVariantList PreviewController::details() const
{
    QVariantList out;
    if (m_path.isEmpty() || summaryMode())
        return out;
    if (!m_loaded.facts.exists) {
        // an item that is not on the disk (inside an archive): what its row says
        static const QMimeDatabase db;
        const QString m = m_fallback.value(QStringLiteral("mime")).toString();
        const QString type = m_fallback.value(QStringLiteral("isDir")).toBool() ? QStringLiteral("文件夹") : db.mimeTypeForName(m).comment();
        auto add = [&](const QString &key, const QString &value) {
            if (!value.isEmpty())
                out.append(QVariantMap{{"key", key}, {"label", p::label(key)}, {"value", value}, {"icon", p::detailIcon(key)}});
        };
        add(QStringLiteral("col.type"), type);
        add(QStringLiteral("col.size"), m_fallback.value(QStringLiteral("sizeText")).toString());
        add(QStringLiteral("col.modified"), m_fallback.value(QStringLiteral("modifiedText")).toString());
        return out;
    }
    for (const p::Row &r : p::detailRows(m_loaded, m_total, m_totalBytes)) {
        out.append(QVariantMap{{"key", r.key},
                               {"label", r.label},
                               {"value", r.value},
                               {"icon", p::detailIcon(r.key)},
                               {"calculate", r.key == QLatin1String("col.size") && m_total == p::FolderTotal::Ask}});
    }
    return out;
}

QString PreviewController::meta() const
{
    if (!m_loaded.facts.exists)
        return {};
    return p::lookMeta(m_loaded, m_total, m_totalBytes);
}

QString PreviewController::folderTotal() const
{
    switch (m_total) {
    case p::FolderTotal::Ask: return QStringLiteral("ask");
    case p::FolderTotal::Calculating: return QStringLiteral("calculating");
    case p::FolderTotal::Known: return QStringLiteral("known");
    case p::FolderTotal::Unknown: return QStringLiteral("unknown");
    case p::FolderTotal::None: break;
    }
    return QStringLiteral("none");
}

void PreviewController::stopWork()
{
    if (m_cancel)
        m_cancel->store(true);
    m_cancel.reset();
    if (m_totalCancel)
        m_totalCancel->store(true);
    m_totalCancel.reset();
}

void PreviewController::resetTo(p::Kind kind)
{
    m_loaded = p::Loaded{};
    m_loaded.kind = kind;
    m_entries.clear();
    m_office.clear();
    m_total = p::FolderTotal::None;
    m_totalBytes = 0;
    m_skeleton = false;
    m_grace.stop();
}

void PreviewController::schedule()
{
    if (!m_active)
        return;
    if (m_path.isEmpty() || summaryMode()) {
        m_timer.stop();
        stopWork();
        resetTo(p::Kind::Nothing);
        m_shownPath.clear();
        emit changed();
        return;
    }
    // fast cursor movement is debounced (preview.rs:105); the item shown stays until the new one is read
    m_timer.start();
}

void PreviewController::reload()
{
    m_shownPath.clear();
    schedule();
}

QString PreviewController::scratchFor(quint64 generation)
{
    if (!m_scratch) {
        m_scratch = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/hx-erabu-preview-XXXXXX"));
        if (!m_scratch->isValid())
            return {};
    }
    // one folder per read, so a picture QML cached under an older name never stands for a newer one; the folder of
    // the read before the last goes (the one on screen stays until its successor lands)
    const QString dir = m_scratch->path() + QStringLiteral("/g%1").arg(generation);
    QDir().mkpath(dir);
    if (generation > 1)
        QDir(m_scratch->path() + QStringLiteral("/g%1").arg(generation - 2)).removeRecursively();
    return dir;
}

void PreviewController::start()
{
    if (!m_active || m_path.isEmpty() || summaryMode())
        return;
    stopWork();
    const quint64 gen = ++m_generation;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_shownPath = m_path;
    const QFileInfo fi(m_path);
    m_shownModified = fi.lastModified();
    m_shownSize = fi.isDir() ? -1 : fi.size();
    // Loading: nothing drawn for the first moment, then the skeleton (preview.rs:109)
    resetTo(p::Kind::Loading);
    m_loaded.facts.path = m_path;
    m_loaded.facts.name = fi.fileName();
    m_loaded.facts.isDir = fi.isDir();
    m_grace.start();
    emit changed();

    p::Options opt;
    opt.showHidden = m_showHidden;
    opt.pdfTarget = m_pageTarget;
    opt.scratch = scratchFor(gen);
    opt.imageProbe = probeImage;
    const QString path = m_path;
    auto cancel = m_cancel;
    QPointer<PreviewController> self(this);
    QFuture<p::Loaded> f = QtConcurrent::run([path, opt, cancel] {
        p::Options o = opt;
        o.cancel = cancel.get();
        return p::load(path, o);
    });
    f.then(this, [self, gen](p::Loaded l) {
        if (self)
            self->land(gen, std::move(l));
    });
}

void PreviewController::land(quint64 generation, p::Loaded result)
{
    if (generation != m_generation) // stale: another item is previewed by now
        return;
    m_grace.stop();
    m_skeleton = false;
    m_loaded = std::move(result);
    if (m_loaded.kind == p::Kind::Slides) { // Quick Look pages through the slides like a PDF's pages
        m_loaded.pages = int(m_loaded.deck.slides.size());
        m_loaded.page = 0;
    }
    fillOffice();
    m_entries.clear();
    static const QMimeDatabase db;
    if (m_loaded.kind == p::Kind::Folder) {
        for (const p::Item &i : std::as_const(m_loaded.folder.entries))
            m_entries.append(QVariantMap{{"name", i.name},
                                         {"isDir", i.isDir},
                                         {"icon", iconUrl(mimeIcon(i.mime))},
                                         {"sizeText", i.isDir ? QString() : p::formatSize(i.size)},
                                         {"path", m_loaded.facts.path + u'/' + i.name},
                                         {"depth", 0}});
    } else if (m_loaded.kind == p::Kind::Archive) {
        for (const p::Item &i : std::as_const(m_loaded.archive.rows)) {
            const QString leaf = i.name.mid(i.name.lastIndexOf(u'/') + 1);
            const QString mime = i.isDir ? QStringLiteral("inode/directory") : db.mimeTypeForFile(leaf, QMimeDatabase::MatchExtension).name();
            m_entries.append(QVariantMap{{"name", i.isDir ? leaf + u'/' : leaf},
                                         {"isDir", i.isDir},
                                         {"icon", iconUrl(mimeIcon(mime))},
                                         {"sizeText", i.isDir || i.size < 0 ? QString() : p::formatSize(i.size)},
                                         {"depth", i.depth}});
        }
    }
    // folder_total.rs:39-65: the folder's size, walked now or on a click
    m_total = p::FolderTotal::None;
    if (m_loaded.kind == p::Kind::Folder) {
        if (m_totalsOnRequest)
            m_total = p::FolderTotal::Ask;
        else
            startTotal();
    }
    emit changed();
    emit loaded();
}

void PreviewController::calculateSize()
{
    if (m_total == p::FolderTotal::Ask)
        startTotal();
}

void PreviewController::startTotal()
{
    if (m_loaded.kind != p::Kind::Folder)
        return;
    if (m_totalCancel)
        m_totalCancel->store(true);
    m_totalCancel = std::make_shared<std::atomic_bool>(false);
    m_total = p::FolderTotal::Calculating;
    emit changed();
    const quint64 gen = m_generation;
    const QString path = m_loaded.facts.path;
    auto cancel = m_totalCancel;
    QPointer<PreviewController> self(this);
    QtConcurrent::run([path, cancel] { return p::walk({path}, *cancel); }).then(this, [self, gen, cancel](p::Usage u) {
        if (!self || gen != self->m_generation || cancel->load())
            return;
        self->m_total = p::FolderTotal::Known;
        self->m_totalBytes = u.bytes;
        emit self->changed();
    });
}

bool PreviewController::turnPage(const QString &turn)
{
    if ((m_loaded.kind != p::Kind::Pdf && m_loaded.kind != p::Kind::Slides) || m_loaded.pages <= 1)
        return false;
    const p::Turn t = turn == QLatin1String("prev") ? p::Turn::Prev : turn == QLatin1String("next") ? p::Turn::Next
                    : turn == QLatin1String("first") ? p::Turn::First : p::Turn::Last;
    const int next = p::turned(m_loaded.page, m_loaded.pages, t);
    if (next < 0)
        return false;
    if (m_loaded.kind == p::Kind::Slides) { // office.rs:285: the slide is already read
        m_loaded.page = next;
        emit changed();
        return true;
    }
    const quint64 gen = ++m_generation;
    const QString dir = scratchFor(gen);
    const QString path = m_loaded.facts.path;
    const QSize target = m_pageTarget;
    m_loaded.page = next; // the page being turned to shows in the pill at once (PdfView::turning_to)
    emit changed();
    QPointer<PreviewController> self(this);
    QtConcurrent::run([path, next, target, dir] {
        const QString out = dir + QStringLiteral("/page.png");
        return p::renderPdfPage(path, next, target, out) > 0 ? out : QString();
    }).then(this, [self, gen, next](const QString &out) {
        if (!self || gen != self->m_generation || out.isEmpty())
            return;
        self->m_loaded.imageFile = out;
        self->m_loaded.page = next;
        probeImage(out, &self->m_loaded.pixelSize);
        emit self->changed();
    });
    return true;
}

void PreviewController::readMore(int bytes)
{
    if (m_loaded.kind != p::Kind::Text || !m_loaded.textGoesOn || m_loaded.gzip || m_readingMore)
        return;
    m_readingMore = true;
    const quint64 gen = m_generation;
    const QString path = m_loaded.facts.path;
    const qint64 limit = std::max<qint64>(p::kTextHead, qint64(m_loaded.text.toUtf8().size())) + bytes;
    QPointer<PreviewController> self(this);
    QtConcurrent::run([path, limit] {
        QFile f(path);
        QByteArray b;
        if (f.open(QIODevice::ReadOnly))
            b = f.read(limit);
        auto d = p::decodeText(b);
        return QPair<QString, bool>(d ? d->text : QString(), f.size() > b.size());
    }).then(this, [self, gen](QPair<QString, bool> r) {
        if (!self)
            return;
        self->m_readingMore = false;
        if (gen != self->m_generation || r.first.isEmpty())
            return;
        self->m_loaded.text = r.first;
        self->m_loaded.textGoesOn = r.second;
        emit self->changed();
    });
}

void PreviewController::fillOffice()
{
    namespace o = p::office;
    m_office.clear();
    const QString truncated = QStringLiteral("预览内容已截断"); // preview.office_truncated
    if (m_loaded.kind == p::Kind::Document) {
        static const char *types[] = {"heading", "paragraph", "list", "table", "pagebreak", "image"};
        QVariantList blocks;
        for (const o::Block &b : std::as_const(m_loaded.document.blocks)) {
            QVariantList spans, rows;
            for (const o::Span &sp : b.spans)
                spans << QVariantMap{{"text", sp.text}, {"bold", sp.bold}, {"italic", sp.italic}};
            for (const QStringList &r : b.rows)
                rows << QVariant(r);
            blocks << QVariantMap{{"type", QString::fromLatin1(types[b.type])}, {"level", b.level}, {"spans", spans},
                                  {"text", b.text()}, {"rows", rows}};
        }
        m_office = {{"blocks", blocks}, {"note", m_loaded.document.truncated ? truncated : QString()}};
    } else if (m_loaded.kind == p::Kind::Workbook) {
        const o::Workbook &w = m_loaded.workbook;
        QVariantList rows, columns;
        int cols = 0;
        for (const QStringList &r : w.rows) {
            rows << QVariant(r);
            cols = std::max(cols, int(r.size()));
        }
        for (int c = 0; c < cols; ++c)
            columns << o::columnName(c);
        m_office = {{"sheets", QVariant(w.names)}, {"sheet", w.index}, {"columns", columns}, {"rows", rows},
                    {"note", o::sheetNote(w)}, {"empty", rows.isEmpty()}};
    } else if (m_loaded.kind == p::Kind::Slides) {
        QVariantList slides;
        for (const o::Slide &sl : std::as_const(m_loaded.deck.slides)) {
            QVariantList lines;
            for (const auto &l : sl.lines)
                lines << QVariantMap{{"level", l.first}, {"text", l.second}};
            slides << QVariantMap{{"title", sl.title}, {"lines", lines}};
        }
        m_office = {{"slides", slides}, {"count", m_loaded.deck.count}, {"note", m_loaded.deck.truncated ? truncated : QString()}};
    }
}

void PreviewController::showSheet(int index)
{
    if (m_loaded.kind != p::Kind::Workbook || index == m_loaded.workbook.index || index < 0
        || index >= m_loaded.workbook.names.size())
        return;
    const quint64 gen = m_generation;
    const QString path = m_loaded.facts.path;
    QPointer<PreviewController> self(this);
    QtConcurrent::run([path, index] {
        p::office::Workbook w;
        p::office::readWorkbook(path, index, &w);
        return w;
    }).then(this, [self, gen](const p::office::Workbook &w) {
        if (!self || gen != self->m_generation || self->m_loaded.kind != p::Kind::Workbook || w.names.isEmpty())
            return;
        self->m_loaded.workbook = w;
        self->fillOffice();
        emit self->changed();
    });
}
