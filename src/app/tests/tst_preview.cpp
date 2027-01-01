// The preview (docs/arke-parity/preview.md): the reads of erabu::preview (PreviewData.cpp) against Arke's own test
// expectations, PreviewController and PropertiesController on real files, and qml/components/preview on them:
// PreviewPane, QuickLookWindow (Space, arrows, Esc) and PropertiesDialog instantiate offscreen and show what the
// controllers say. ERABU_SHOT_DIR set: the pane, Quick Look and Properties are saved there in light and dark.
#include "PreviewController.h"
#include "PreviewData.h"
#include "PropertiesController.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <array>

#include <zlib.h>

namespace p = erabu::preview;

namespace {

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

// an item by objectName: findChild, then the visual tree (Repeater delegates have no QObject parent)
QQuickItem *itemNamed(QObject *root, const QString &name)
{
    if (auto *hit = root->findChild<QQuickItem *>(name))
        return hit;
    QQuickItem *top = qobject_cast<QQuickItem *>(root);
    if (auto *w = qobject_cast<QQuickWindow *>(root))
        top = w->contentItem();
    if (!top)
        return nullptr;
    QList<QQuickItem *> todo{top};
    while (!todo.isEmpty()) {
        QQuickItem *i = todo.takeFirst();
        if (i->objectName() == name)
            return i;
        todo += i->childItems();
    }
    return nullptr;
}

QByteArray utf16(const QString &s, bool le)
{
    QByteArray out;
    for (QChar c : s) {
        const char16_t u = c.unicode();
        if (le) { out.append(char(u & 0xFF)); out.append(char(u >> 8)); }
        else { out.append(char(u >> 8)); out.append(char(u & 0xFF)); }
    }
    return out;
}

// a zip with every part stored (no compression), as the Office fixtures need
QByteArray storedZip(const QList<QPair<QByteArray, QByteArray>> &parts)
{
    QByteArray out, central;
    auto le16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); };
    auto le32 = [&](QByteArray &b, quint32 v) { le16(b, quint16(v & 0xFFFF)); le16(b, quint16(v >> 16)); };
    for (const auto &[name, data] : parts) {
        const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())));
        const quint32 offset = quint32(out.size());
        le32(out, 0x04034b50); le16(out, 20); le16(out, 0x0800); le16(out, 0); le16(out, 0); le16(out, 0);
        le32(out, crc); le32(out, quint32(data.size())); le32(out, quint32(data.size()));
        le16(out, quint16(name.size())); le16(out, 0);
        out += name;
        out += data;
        le32(central, 0x02014b50); le16(central, 20); le16(central, 20); le16(central, 0x0800); le16(central, 0);
        le16(central, 0); le16(central, 0); le32(central, crc); le32(central, quint32(data.size()));
        le32(central, quint32(data.size())); le16(central, quint16(name.size())); le16(central, 0); le16(central, 0);
        le16(central, 0); le16(central, 0); le32(central, 0); le32(central, offset);
        central += name;
    }
    const quint32 at = quint32(out.size());
    out += central;
    le32(out, 0x06054b50); le16(out, 0); le16(out, 0); le16(out, quint16(parts.size())); le16(out, quint16(parts.size()));
    le32(out, quint32(central.size())); le32(out, at); le16(out, 0);
    return out;
}

QByteArray rels(const QList<std::array<const char *, 3>> &list)
{
    QByteArray out = R"(<?xml version="1.0"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)";
    for (const auto &r : list)
        out += QByteArray("<Relationship Id=\"") + r[0] + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
             + r[1] + "\" Target=\"" + r[2] + "\"/>";
    return out + "</Relationships>";
}

QByteArray docxBytes()
{
    const QByteArray w = R"(xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main")";
    return storedZip({
        {"_rels/.rels", rels({{"r1", "officeDocument", "word/document.xml"}})},
        {"word/_rels/document.xml.rels", rels({{"r1", "styles", "styles.xml"}})},
        {"word/styles.xml", "<w:styles " + w + R"(><w:style w:type="paragraph" w:styleId="H1"><w:name w:val="heading 1"/></w:style></w:styles>)"},
        {"word/document.xml", "<w:document " + w + QStringLiteral(R"(><w:body><w:p><w:pPr><w:pStyle w:val="H1"/></w:pPr><w:r><w:t>季度报告</w:t></w:r></w:p><w:p><w:r><w:rPr><w:b/></w:rPr><w:t>结论：</w:t></w:r><w:r><w:t xml:space="preserve"> 收入增长 12%。</w:t></w:r></w:p><w:p><w:pPr><w:numPr><w:ilvl w:val="1"/><w:numId w:val="3"/></w:numPr></w:pPr><w:r><w:t>新客户</w:t></w:r></w:p><w:tbl><w:tr><w:tc><w:p><w:r><w:t>地区</w:t></w:r></w:p></w:tc><w:tc><w:p><w:r><w:t>收入</w:t></w:r></w:p></w:tc></w:tr><w:tr><w:tc><w:p><w:r><w:t>华东</w:t></w:r></w:p></w:tc><w:tc><w:p><w:r><w:t>120</w:t></w:r></w:p></w:tc></w:tr></w:tbl><w:p><w:r><w:br w:type="page"/></w:r></w:p><w:p><w:r><w:t>附录</w:t></w:r></w:p><w:sectPr/></w:body></w:document>)").toUtf8()},
    });
}

QByteArray xlsxBytes()
{
    const QByteArray s = R"(xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships")";
    return storedZip({
        {"_rels/.rels", rels({{"r1", "officeDocument", "xl/workbook.xml"}})},
        {"xl/_rels/workbook.xml.rels", rels({{"rId1", "worksheet", "worksheets/sheet1.xml"}, {"rId2", "worksheet", "/xl/worksheets/sheet2.xml"}, {"rId3", "sharedStrings", "sharedStrings.xml"}})},
        {"xl/workbook.xml", "<workbook " + s + QStringLiteral(R"(><sheets><sheet name="销售" sheetId="1" r:id="rId1"/><sheet name="隐藏" state="hidden" sheetId="3" r:id="rId9"/><sheet name="汇总" sheetId="2" r:id="rId2"/></sheets></workbook>)").toUtf8()},
        {"xl/sharedStrings.xml", "<sst " + s + QStringLiteral(R"(><si><t>产品</t></si><si><r><t>富</t></r><r><t>文本</t></r><rPh><t>ふ</t></rPh></si></sst>)").toUtf8()},
        {"xl/worksheets/sheet1.xml", "<worksheet " + s + R"(><sheetData><row r="1"><c r="A1" t="s"><v>0</v></c><c r="C1"><v>1.5</v></c></row><row r="3"><c r="B3" t="s"><v>1</v></c><c r="D3" t="b"><v>1</v></c></row><row r="300"><c r="A300"><v>9</v></c></row></sheetData></worksheet>)"},
        {"xl/worksheets/sheet2.xml", "<worksheet " + s + QStringLiteral(R"(><sheetData><row r="1"><c r="A1" t="inlineStr"><is><t>合计</t></is></c></row></sheetData></worksheet>)").toUtf8()},
    });
}

QByteArray pptxBytes()
{
    const QByteArray ns = R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships")";
    return storedZip({
        {"_rels/.rels", rels({{"r1", "officeDocument", "ppt/presentation.xml"}})},
        {"ppt/_rels/presentation.xml.rels", rels({{"rId2", "slide", "slides/slide2.xml"}, {"rId1", "slide", "slides/slide1.xml"}})},
        {"ppt/presentation.xml", "<p:presentation " + ns + R"(><p:sldIdLst><p:sldId id="256" r:id="rId2"/><p:sldId id="257" r:id="rId1"/></p:sldIdLst></p:presentation>)"},
        {"ppt/slides/slide2.xml", "<p:sld " + ns + QStringLiteral(R"(><p:cSld><p:spTree><p:sp><p:nvSpPr><p:nvPr><p:ph type="title"/></p:nvPr></p:nvSpPr><p:txBody><a:p><a:r><a:t>年度计划</a:t></a:r></a:p></p:txBody></p:sp><p:sp><p:txBody><a:p><a:r><a:t>目标</a:t></a:r></a:p><a:p><a:pPr lvl="1"/><a:r><a:t>增长 20%</a:t></a:r></a:p></p:txBody></p:sp></p:spTree></p:cSld></p:sld>)").toUtf8()},
        {"ppt/slides/slide1.xml", "<p:sld " + ns + R"(><p:cSld><p:spTree/></p:cSld></p:sld>)"},
    });
}

// a gzip member with a stored name, as `gzip` writes it
QByteArray gzipped(const QByteArray &data, const QByteArray &name)
{
    z_stream zs{};
    deflateInit2(&zs, 6, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    gz_header h{};
    QByteArray n = name;
    n.append('\0');
    h.name = reinterpret_cast<Bytef *>(n.data());
    if (!name.isEmpty())
        deflateSetHeader(&zs, &h);
    QByteArray in = data, out(int(deflateBound(&zs, uLong(data.size())) + 64 + name.size()), Qt::Uninitialized);
    zs.next_in = reinterpret_cast<Bytef *>(in.data());
    zs.avail_in = uInt(in.size());
    zs.next_out = reinterpret_cast<Bytef *>(out.data());
    zs.avail_out = uInt(out.size());
    deflate(&zs, Z_FINISH);
    out.truncate(int(zs.total_out));
    deflateEnd(&zs);
    return out;
}

quint32 crc(const QByteArray &d) { return quint32(crc32(0, reinterpret_cast<const Bytef *>(d.constData()), uInt(d.size()))); }

// a stored zip (as tst_archivebrowse writes one)
QByteArray zipOf(const QList<QPair<QByteArray, QByteArray>> &files)
{
    QByteArray out, central;
    QDataStream o(&out, QIODevice::WriteOnly), c(&central, QIODevice::WriteOnly);
    o.setByteOrder(QDataStream::LittleEndian);
    c.setByteOrder(QDataStream::LittleEndian);
    for (const auto &[name, data] : files) {
        const quint32 offset = quint32(out.size());
        o << quint32(0x04034b50) << quint16(20) << quint16(0x0800) << quint16(0) << quint16(0) << quint16(0x5c21) << crc(data)
          << quint32(data.size()) << quint32(data.size()) << quint16(name.size()) << quint16(0);
        o.writeRawData(name.constData(), int(name.size()));
        o.writeRawData(data.constData(), int(data.size()));
        c << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0x0800) << quint16(0) << quint16(0) << quint16(0x5c21)
          << crc(data) << quint32(data.size()) << quint32(data.size()) << quint16(name.size()) << quint16(0) << quint16(0)
          << quint16(0) << quint16(0) << quint32(name.endsWith('/') ? 0x10 : 0) << offset;
        c.writeRawData(name.constData(), int(name.size()));
    }
    const quint32 cd = quint32(out.size());
    o.writeRawData(central.constData(), int(central.size()));
    o << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(files.size()) << quint16(files.size())
      << quint32(central.size()) << cd << quint16(0);
    return out;
}

// an EXIF TIFF block (little-endian): IFD0 with Make, Model and the Exif pointer; the Exif IFD with the date,
// exposure 1/125, f/1.8, ISO 100, 24 mm (35 mm) and the lens (exif.rs fixtures)
QByteArray exifBlock()
{
    QByteArray b("II*\0", 4);
    auto u16 = [&](quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); };
    auto u32 = [&](quint32 v) { for (int i = 0; i < 4; ++i) b.append(char((v >> (8 * i)) & 0xFF)); };
    u32(8);
    const QByteArray make("Canon\0", 6), model("Canon EOS R6\0", 13), date("2024:05:01 10:20:30\0", 20), lens("RF24-105mm\0", 11);
    // IFD0 at 8: 3 entries -> 2 + 36 + 4 = 42 bytes -> data from 50
    const quint32 d0 = 8 + 2 + 3 * 12 + 4;
    const quint32 exifAt = d0 + quint32(make.size() + model.size());
    u16(3);
    u16(0x010F); u16(2); u32(quint32(make.size())); u32(d0);
    u16(0x0110); u16(2); u32(quint32(model.size())); u32(d0 + quint32(make.size()));
    u16(0x8769); u16(4); u32(1); u32(exifAt);
    u32(0);
    b.append(make);
    b.append(model);
    // Exif IFD: 6 entries
    const quint32 ed = exifAt + 2 + 6 * 12 + 4;
    u16(6);
    u16(0x829A); u16(5); u32(1); u32(ed);            // exposure 1/125
    u16(0x829D); u16(5); u32(1); u32(ed + 8);        // f/1.8
    u16(0x8827); u16(3); u32(1); u16(100); u16(0);   // ISO 100
    u16(0x9003); u16(2); u32(quint32(date.size())); u32(ed + 16);
    u16(0xA405); u16(3); u32(1); u16(24); u16(0);    // 24 mm
    u16(0xA434); u16(2); u32(quint32(lens.size())); u32(ed + 16 + quint32(date.size()));
    u32(0);
    u32(1); u32(125);
    u32(18); u32(10);
    b.append(date);
    b.append(lens);
    return b;
}

} // namespace

class TstPreview : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    QString file(const QString &name, const QByteArray &data)
    {
        const QString path = m_dir.filePath(name);
        write(path, data);
        return path;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qmlRegisterType<PreviewController>("HxErabu", 1, 0, "PreviewController");
        qmlRegisterType<PropertiesController>("HxErabu", 1, 0, "PropertiesController");
    }

    // crates/formats/src/text.rs tests
    void decodesText()
    {
        auto d = p::decodeText("hello\nworld");
        QVERIFY(d);
        QCOMPARE(d->encoding, p::Encoding::Utf8);
        QCOMPARE(d->text, QStringLiteral("hello\nworld"));
        d = p::decodeText(QByteArray("\xEF\xBB\xBF") + QStringLiteral("中文").toUtf8());
        QCOMPARE(d->text, QStringLiteral("中文"));
        QCOMPARE(d->encoding, p::Encoding::Utf8);
        d = p::decodeText(QByteArray("\xFF\xFE") + utf16(QStringLiteral("Hi 你好"), true));
        QCOMPARE(d->encoding, p::Encoding::Utf16Le);
        QCOMPARE(d->text, QStringLiteral("Hi 你好"));
        d = p::decodeText(utf16(QStringLiteral("plain ascii text"), false)); // no BOM: the zeros tell
        QCOMPARE(d->encoding, p::Encoding::Utf16Be);
        QCOMPARE(d->text, QStringLiteral("plain ascii text"));
        QVERIFY(!p::decodeText(QByteArray("\x7F" "ELF\0\0\0\x01\x02", 9))); // binary
        // the tail cut mid-character is still UTF-8, the cut character dropped
        d = p::decodeText(QStringLiteral("一二三").toUtf8().chopped(1));
        QCOMPARE(d->encoding, p::Encoding::Utf8);
        QCOMPARE(d->text, QStringLiteral("一二"));
        // a few stray bytes in UTF-8 text: UTF-8 (text.rs mostly_utf8)
        QByteArray mostly = QStringLiteral("中文中文中文中文中文中文中文中文中文中文中文中文中文中文中文中文中文中文中文中文中文").toUtf8();
        mostly.insert(6, "\xFF");
        QCOMPARE(p::decodeText(mostly)->encoding, p::Encoding::Utf8);
        // GBK text is the legacy code page, decoded
        const QByteArray gbk("\xC4\xE3\xBA\xC3\xA3\xAC\xCA\xC0\xBD\xE7\n\xD6\xD0\xCE\xC4\xCE\xC4\xB1\xBE\n");
        d = p::decodeText(gbk);
        QCOMPARE(d->encoding, p::Encoding::Legacy);
        QVERIFY2(d->text.startsWith(QStringLiteral("你好，世界")), qPrintable(d->text));
        QCOMPARE(p::bomLength("\xEF\xBB\xBFx"), 3);
        QVERIFY(p::isMarkdown(QStringLiteral("/a/README.MD")));
    }

    // core/src/media_info.rs and platform/src/linux/ffprobe.rs tests
    void readsMedia()
    {
        const QByteArray video = R"({"streams":[{"codec_type":"video","width":1920,"height":1080,"avg_frame_rate":"30000/1001"},
            {"codec_type":"audio","bit_rate":"128000"}],"format":{"duration":"123.456","bit_rate":"4500000"}})";
        auto m = p::parseFfprobe(video);
        QVERIFY(m);
        QCOMPARE(m->width, 1920);
        QCOMPARE(m->height, 1080);
        QCOMPARE(m->durationMs, 123456);
        QCOMPARE(m->bitrate, 4500000);
        QCOMPARE(m->frameRate, 29970u);
        QCOMPARE(p::formatDuration(m->durationMs), QStringLiteral("2:03"));
        QCOMPARE(p::formatDuration(3723000), QStringLiteral("1:02:03"));
        QCOMPARE(p::formatBitrate(4500000), QStringLiteral("4,500 kbps"));
        QCOMPARE(p::formatFrameRate(29970), QStringLiteral("29.97 fps"));
        QCOMPARE(p::formatFrameRate(12500), QStringLiteral("12.5 fps"));
        QCOMPARE(p::formatFrameRate(60000), QStringLiteral("60 fps"));
        // a song: its audio stream's bitrate, no cover size
        m = p::parseFfprobe(R"({"streams":[{"codec_type":"audio","bit_rate":"320000"},{"codec_type":"video","width":500,"height":500,
            "disposition":{"attached_pic":1}}],"format":{"duration":"200.0","bit_rate":"330000"}})");
        QCOMPARE(m->bitrate, 320000);
        QCOMPARE(m->width, 0);
        // an upright phone video: the size one sees
        m = p::parseFfprobe(R"({"streams":[{"codec_type":"video","width":1920,"height":1080,"side_data_list":[{"rotation":-90}]}],
            "format":{"duration":"1.0"}})");
        QCOMPARE(m->width, 1080);
        QCOMPARE(m->height, 1920);
        QVERIFY(!p::parseFfprobe("{}"));
    }

    // platform/src/linux/pdf.rs tests, preview.rs turned
    void readsPdfInfo()
    {
        const auto info = p::parsePdfInfo(QStringLiteral("Title: x\nPages:          14\nPage size:      595 x 842 pts (A4)\nPage rot:       90\n"));
        QCOMPARE(info.pages, 14);
        QCOMPARE(info.size, QSizeF(842, 595));
        QCOMPARE(p::fitPage(595, 842, {1000, 1000}), QSize(707, 1000));
        QCOMPARE(p::fitPage(1, 1, {99999, 99999}), QSize(4096, 4096));
        QCOMPARE(p::turned(0, 3, p::Turn::Prev), -1);
        QCOMPARE(p::turned(0, 3, p::Turn::Next), 1);
        QCOMPARE(p::turned(2, 3, p::Turn::Next), -1);
        QCOMPARE(p::turned(1, 3, p::Turn::Last), 2);
        QCOMPARE(p::turned(0, 3, p::Turn::First), -1);
        QCOMPARE(p::turned(0, 1, p::Turn::Last), -1);
    }

    void readsExif()
    {
        const auto info = p::parseExif(exifBlock());
        QVERIFY(info);
        QCOMPARE(info->camera, QStringLiteral("Canon EOS R6")); // the model already says the make
        QCOMPARE(info->taken, QStringLiteral("2024-05-01 10:20"));
        QCOMPARE(info->lens, QStringLiteral("RF24-105mm"));
        QCOMPARE(info->exposure, QStringLiteral("1/125 s · f/1.8 · ISO 100 · 24 mm"));
        // inside a JPEG's APP1
        QByteArray jpeg("\xFF\xD8", 2);
        const QByteArray app1 = QByteArray("Exif\0\0", 6) + exifBlock();
        jpeg += QByteArray("\xFF\xE1", 2);
        jpeg += char((app1.size() + 2) >> 8);
        jpeg += char((app1.size() + 2) & 0xFF);
        jpeg += app1 + QByteArray("\xFF\xDA\0\x02", 4);
        QCOMPARE(p::photoInfo(file(QStringLiteral("exif/p.jpg"), jpeg))->camera, QStringLiteral("Canon EOS R6"));
    }

    void readsGzip()
    {
        const QString named = file(QStringLiteral("gz/notes.gz"), gzipped("line one\nline two\n", "inner-notes.txt"));
        auto g = p::inspectGzip(named);
        QVERIFY(g);
        QCOMPARE(g->name, QStringLiteral("inner-notes.txt"));
        QCOMPARE(g->size, 18);
        QCOMPARE(g->head, QByteArray("line one\nline two\n"));
        QCOMPARE(p::gzipSummary(*g), QStringLiteral("inner-notes.txt (18 B)"));
        // `gzip` on a pipe stores no name: the file's own without .gz (load.rs:394-402)
        g = p::inspectGzip(file(QStringLiteral("gz/data.bin.gz"), gzipped(QByteArray(100, '\0'), {})));
        QCOMPARE(g->name, QStringLiteral("data.bin"));
        p::Options opt;
        opt.probeMedia = false;
        const p::Loaded l = p::load(named, opt);
        QCOMPARE(l.kind, p::Kind::Text); // small text inside: shown as text, with the .gz details
        QCOMPARE(l.text, QStringLiteral("line one\nline two\n"));
        const auto rows = p::detailRows(l, p::FolderTotal::None, 0);
        auto has = [&](const char *key) { return std::any_of(rows.cbegin(), rows.cend(), [&](const p::Row &r) { return r.key == QLatin1String(key); }); };
        QVERIFY(has("preview.gzip_name") && has("preview.gzip_size") && has("preview.encoding"));
    }

    void listsFolders()
    {
        const QString dir = m_dir.filePath(QStringLiteral("folder"));
        for (const char *n : {"b10.txt", "b2.txt", "A.txt", ".hidden"})
            write(dir + u'/' + QLatin1String(n), "x");
        QDir().mkpath(dir + QStringLiteral("/zeta"));
        QDir().mkpath(dir + QStringLiteral("/alpha"));
        auto f = p::listFolder(dir, false);
        QStringList names;
        for (const auto &i : f.entries) names << i.name;
        // folders first, natural order, no hidden (load.rs:198-215)
        QCOMPARE(names, (QStringList{"alpha", "zeta", "A.txt", "b2.txt", "b10.txt"}));
        QCOMPARE(f.total, 5);
        QCOMPARE(p::listFolder(dir, true).total, 6);
        f = p::listFolder(dir, false, 2);
        QCOMPARE(f.entries.size(), 2);
        QCOMPARE(f.total, 5);
    }

    // the archive, and HX-Erabu's own: a video with a zip after it previews as the zip it holds
    void listsArchives()
    {
        const QByteArray zip = zipOf({{"docs/", ""}, {"docs/readme.txt", "hello"}, {"a.bin", QByteArray(1000, 'a')}, {"deep/x/y.txt", "y"}});
        const QString plain = file(QStringLiteral("arc/pack.zip"), zip);
        auto a = p::listArchive(plain, p::kArchiveItems);
        QVERIFY2(a.error.isEmpty(), qPrintable(a.error));
        QStringList rows;
        for (const auto &i : a.rows) rows << QString(i.depth, u' ') + i.name.mid(i.name.lastIndexOf(u'/') + 1);
        QCOMPARE(rows, (QStringList{"deep", " x", "  y.txt", "docs", " readme.txt", "a.bin"}));
        QCOMPARE(a.files, 3);
        QCOMPARE(a.dirs, 3); // docs/ and the implied deep, deep/x
        QCOMPARE(a.size, 1006);
        QVERIFY(a.complete);
        QVERIFY(a.disguise.isEmpty());
        QCOMPARE(p::listArchive(plain, 2).rows.size(), 2);
        QVERIFY(!p::listArchive(plain, 2).complete);

        // 图种: an mp4 carrier with the zip appended, named .mp4
        QByteArray mp4;
        QDataStream s(&mp4, QIODevice::WriteOnly);
        s << quint32(20);
        s.writeRawData("ftypisom", 8);
        s << quint32(0x200) << quint32(0);
        s.writeRawData("isom", 4);
        s << quint32(16);
        s.writeRawData("mdat", 4);
        s.writeRawData("12345678", 8);
        const QString video = file(QStringLiteral("arc/clip.mp4"), mp4 + zip);
        p::Options opt;
        opt.probeMedia = false;
        const p::Loaded l = p::load(video, opt);
        QCOMPARE(l.kind, p::Kind::Archive);
        QVERIFY(!l.archive.disguise.isEmpty());
        const auto details = p::detailRows(l, p::FolderTotal::None, 0);
        QVERIFY(std::any_of(details.cbegin(), details.cend(), [](const p::Row &r) { return r.key == QLatin1String("archive.disguise"); }));
    }

    // "无视后缀": a PNG named .txt is a picture; text under an unknown extension is text
    void ignoresTheName()
    {
        QImage img(40, 20, QImage::Format_RGB32);
        img.fill(Qt::red);
        const QString png = m_dir.filePath(QStringLiteral("kinds/pic.txt"));
        QDir().mkpath(QFileInfo(png).absolutePath());
        QVERIFY(img.save(png, "PNG"));
        QCOMPARE(p::sniffMime(png), QStringLiteral("image/png"));
        p::Options opt;
        opt.probeMedia = false;
        opt.imageProbe = [](const QString &path, QSize *s) { QImage i(path); *s = i.size(); return !i.isNull(); };
        p::Loaded l = p::load(png, opt);
        QCOMPARE(l.kind, p::Kind::Image);
        QCOMPARE(l.pixelSize, QSize(40, 20));
        QVERIFY(l.showsPixelSize);
        l = p::load(file(QStringLiteral("kinds/notes.zzq"), "just words here\n"), opt);
        QCOMPARE(l.kind, p::Kind::Text);
        l = p::load(file(QStringLiteral("kinds/blob.zzq"), QByteArray("\x01\x02\x00\x05\x06\x07", 6)), opt);
        QCOMPARE(l.kind, p::Kind::Nothing);
        l = p::load(file(QStringLiteral("kinds/README.md"), "# Title\n\ntext\n"), opt);
        QCOMPARE(l.kind, p::Kind::Markdown);
    }

    void summarizesSelections()
    {
        const QString a = file(QStringLiteral("sel/a.txt"), "12345"), b = file(QStringLiteral("sel/b.txt"), "123"),
                      c = file(QStringLiteral("sel/c.png"), "x");
        QDir().mkpath(m_dir.filePath(QStringLiteral("sel/sub")));
        const p::Summary s = p::summarize({a, b, c, m_dir.filePath(QStringLiteral("sel/sub"))});
        QCOMPARE(s.count, 4);
        QCOMPARE(s.files, 3);
        QCOMPARE(s.dirs, 1);
        QCOMPARE(s.size, 9);
        QCOMPARE(s.uncountedDirs, 1);
        QCOMPARE(s.kinds.first().count, 2); // two text files lead
        QVERIFY(!p::modifiedRange(s).isEmpty());
    }

    void walksAndHashes()
    {
        const QString root = m_dir.filePath(QStringLiteral("space"));
        write(root + QStringLiteral("/big/movie.mp4"), QByteArray(5000, 'v'));
        write(root + QStringLiteral("/code/main.cpp"), QByteArray(300, 'c'));
        write(root + QStringLiteral("/photo.jpg"), QByteArray(700, 'p'));
        std::atomic_bool cancel{false};
        const p::Usage u = p::walk({root}, cancel);
        QCOMPARE(u.bytes, 6000);
        QCOMPARE(u.files, 3);
        QCOMPARE(u.folders, 2);
        QCOMPARE(u.categories[int(p::Category::Video)], 5000);
        QCOMPARE(u.categories[int(p::Category::Code)], 300);
        QCOMPARE(u.categories[int(p::Category::Images)], 700);
        QCOMPARE(u.largest(3).first().first, QStringLiteral("big"));
        QString error;
        const auto hex = p::sha256(file(QStringLiteral("hash/abc"), "abc"), cancel, {}, &error);
        QCOMPARE(*hex, QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        cancel = true;
        QVERIFY(!p::sha256(file(QStringLiteral("hash/abc2"), "abc"), cancel, {}, &error));
    }

    void controllerReadsAndDropsStaleReads()
    {
        PreviewController c;
        c.setDelay(0);
        QSignalSpy landed(&c, &PreviewController::loaded);
        c.setActive(true);
        QCOMPARE(c.kind(), QStringLiteral("none"));
        const QString text = file(QStringLiteral("ctl/a.txt"), "alpha\n");
        const QString other = file(QStringLiteral("ctl/b.txt"), "beta\n");
        // a second item before the first read lands: only the second shows
        c.setPath(text);
        c.setPath(other);
        QTRY_VERIFY(landed.count() >= 1);
        QTRY_COMPARE(c.text(), QStringLiteral("beta\n"));
        QCOMPARE(c.kind(), QStringLiteral("text"));
        QVERIFY(c.meta().contains(QStringLiteral("UTF-8")));
        // a folder: its rows and the size row's 计算, worked out on a click
        const QString dir = m_dir.filePath(QStringLiteral("ctl"));
        c.setPath(dir);
        QTRY_COMPARE(c.kind(), QStringLiteral("folder"));
        QCOMPARE(c.entries().size(), 2);
        QCOMPARE(c.folderTotal(), QStringLiteral("ask"));
        c.calculateSize();
        QTRY_COMPARE(c.folderTotal(), QStringLiteral("known"));
        const QVariantList rows = c.details();
        QCOMPARE(rows.first().toMap().value("key").toString(), QStringLiteral("col.type"));
        QVERIFY(std::any_of(rows.cbegin(), rows.cend(), [](const QVariant &r) { return r.toMap().value("value") == QStringLiteral("11 B"); }));
        // several selected: the summary, nothing read
        c.setSelection({text, other});
        QCOMPARE(c.kind(), QStringLiteral("summary"));
        QCOMPARE(c.summary().value("title").toString(), QStringLiteral("已选择 2 项"));
        c.setSelection({});
        // inactive: nothing is read, the preview is let go
        c.setActive(false);
        QCOMPARE(c.kind(), QStringLiteral("nothing"));
    }

    void propertiesController()
    {
        const QString f = file(QStringLiteral("props/file.txt"), "abc");
        PropertiesController c;
        QSignalSpy counted(&c, &PropertiesController::counted);
        c.setPaths({f});
        QVERIFY(c.single() && c.isFile());
        QCOMPARE(c.title(), QStringLiteral("file.txt 属性"));
        QCOMPARE(c.readOnly(), QStringLiteral("off"));
        c.setReadOnlyOn(true);
        QCOMPARE(c.readOnly(), QStringLiteral("on"));
        QVERIFY(!(QFileInfo(f).permissions() & QFile::WriteOwner));
        c.setReadOnlyOn(false);
        QVERIFY(QFileInfo(f).permissions() & QFile::WriteOwner);
        QSignalSpy hashed(&c, &PropertiesController::hashed);
        c.startHash();
        QTRY_COMPARE(c.hashState(), QStringLiteral("done"));
        QCOMPARE(c.hash(), QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        // rename in place: the window follows the new name
        QCOMPARE(c.rename(QStringLiteral("renamed.txt")), QString());
        QCOMPARE(c.paths().first(), m_dir.filePath(QStringLiteral("props/renamed.txt")));
        QVERIFY(!c.rename(QStringLiteral("a/b")).isEmpty());
        // a folder: counted, the space card
        write(m_dir.filePath(QStringLiteral("props/dir/v.mp4")), QByteArray(2048, 'v'));
        c.setPaths({m_dir.filePath(QStringLiteral("props/dir"))});
        QTRY_COMPARE(c.counting(), QStringLiteral("done"));
        QCOMPARE(c.space().value("categories").toList().first().toMap().value("name").toString(), QStringLiteral("视频"));
        QVERIFY(c.generalRows().size() >= 3);
    }

    // crates/formats/src/office.rs: a document's blocks, a sheet's cells, a deck's slides; and the controller on them
    void office()
    {
        namespace o = p::office;
        QCOMPARE(o::kindOf(QStringLiteral("a.DOCX")), o::Kind::Document);
        QCOMPARE(o::kindOf(QStringLiteral("a.xltm")), o::Kind::Workbook);
        QCOMPARE(o::kindOf(QStringLiteral("a.ppsx")), o::Kind::Presentation);
        QCOMPARE(o::kindOf(QStringLiteral("a.doc")), o::Kind::None);
        QCOMPARE(o::columnName(0), QStringLiteral("A"));
        QCOMPARE(o::columnName(27), QStringLiteral("AB"));
        const QString docx = file(QStringLiteral("office/report.docx"), docxBytes());
        const QString xlsx = file(QStringLiteral("office/book.xlsx"), xlsxBytes());
        const QString pptx = file(QStringLiteral("office/deck.pptx"), pptxBytes());

        o::Document d;
        QCOMPARE(o::readDocument(docx, &d), o::Error::None);
        QCOMPARE(d.blocks.size(), 6);
        QCOMPARE(d.blocks[0].type, o::Block::Heading);
        QCOMPARE(d.blocks[0].level, 1);
        QCOMPARE(d.blocks[0].text(), QStringLiteral("季度报告"));
        QCOMPARE(d.blocks[1].spans.size(), 2);
        QVERIFY(d.blocks[1].spans[0].bold && !d.blocks[1].spans[1].bold);
        QCOMPARE(d.blocks[2].type, o::Block::ListItem);
        QCOMPARE(d.blocks[2].level, 1);
        QCOMPARE(d.blocks[3].type, o::Block::Table);
        QCOMPARE(d.blocks[3].rows, (QList<QStringList>{{QStringLiteral("地区"), QStringLiteral("收入")}, {QStringLiteral("华东"), QStringLiteral("120")}}));
        QCOMPARE(d.blocks[4].type, o::Block::PageBreak);
        QCOMPARE(d.blocks[5].text(), QStringLiteral("附录"));

        o::Workbook w;
        QCOMPARE(o::readWorkbook(xlsx, 0, &w), o::Error::None);
        QCOMPARE(w.names, (QStringList{QStringLiteral("销售"), QStringLiteral("汇总")})); // the hidden one left out
        QCOMPARE(w.rows.size(), 3);
        QCOMPARE(w.rows[0], (QStringList{QStringLiteral("产品"), QString(), QStringLiteral("1.5"), QString()}));
        QCOMPARE(w.rows[2], (QStringList{QString(), QStringLiteral("富文本"), QString(), QStringLiteral("TRUE")}));
        QVERIFY(w.moreRows && !w.moreCols);
        QCOMPARE(o::sheetNote(w), QStringLiteral("只显示前 200 行"));
        QCOMPARE(o::readWorkbook(xlsx, 1, &w), o::Error::None);
        QCOMPARE(w.index, 1);
        QCOMPARE(w.rows, (QList<QStringList>{{QStringLiteral("合计")}}));

        o::Presentation deck;
        QCOMPARE(o::readPresentation(pptx, &deck), o::Error::None);
        QCOMPARE(deck.count, 2);
        QCOMPARE(deck.slides[0].title, QStringLiteral("年度计划")); // show order, not part order
        QCOMPARE(deck.slides[0].lines, (QList<QPair<int, QString>>{{0, QStringLiteral("目标")}, {1, QStringLiteral("增长 20%")}}));
        QVERIFY(deck.slides[1].title.isEmpty() && deck.slides[1].lines.isEmpty());

        // OLE compound file: an encrypted package; anything else is unreadable
        const QString locked = file(QStringLiteral("office/locked.docx"), QByteArray("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8) + QByteArray(512, '\0'));
        QCOMPARE(o::readDocument(locked, &d), o::Error::Protected);
        QCOMPARE(o::readDocument(file(QStringLiteral("office/not.docx"), "hello"), &d), o::Error::Malformed);
        p::Options opt;
        opt.probeMedia = false;
        const p::Loaded l = p::load(locked, opt);
        QCOMPARE(l.kind, p::Kind::Unreadable);
        QCOMPARE(l.reason, QStringLiteral("这个文件受密码保护"));

        PreviewController c;
        c.setDelay(0);
        c.setActive(true);
        c.setPath(xlsx);
        QTRY_COMPARE(c.kind(), QStringLiteral("workbook"));
        QCOMPARE(c.office().value("sheets").toStringList().size(), 2);
        QCOMPARE(c.office().value("columns").toList().size(), 4);
        bool sheetsRow = false;
        for (const QVariant &r : c.details())
            sheetsRow = sheetsRow || (r.toMap().value("label") == QStringLiteral("工作表") && r.toMap().value("value") == QStringLiteral("2"));
        QVERIFY(sheetsRow);
        QVERIFY(c.meta().contains(QStringLiteral("2 个工作表")));
        c.showSheet(1);
        QTRY_COMPARE(c.office().value("sheet").toInt(), 1);
        c.setPath(pptx);
        QTRY_COMPARE(c.kind(), QStringLiteral("slides"));
        QCOMPARE(c.pages(), 2);
        QVERIFY(c.turnPage(QStringLiteral("next")));
        QCOMPARE(c.page(), 1);
        QVERIFY(!c.turnPage(QStringLiteral("next")));
        c.setPath(docx);
        QTRY_COMPARE(c.kind(), QStringLiteral("document"));
        QCOMPARE(c.office().value("blocks").toList().first().toMap().value("type").toString(), QStringLiteral("heading"));
    }

    // the components on their own, offscreen: the pane shows what its controller read, Quick Look takes its keys
    void components()
    {
        const QString pic = m_dir.filePath(QStringLiteral("ui/photo.png"));
        QDir().mkpath(QFileInfo(pic).absolutePath());
        QImage img(320, 200, QImage::Format_RGB32);
        img.fill(QColor(70, 120, 200));
        QVERIFY(img.save(pic, "PNG"));
        const QString txt = file(QStringLiteral("ui/notes.txt"), "first line\nsecond line\n");

        QQmlEngine engine;
        // the app's own HxErabu module (build dir, next to this binary) lists every qml/ file as a type from a qrc this
        // test doesn't link: an empty HxErabu first, so the components' own folder and the C++ types above are used
        QTemporaryDir mods;
        QVERIFY(mods.isValid());
        write(mods.filePath(QStringLiteral("HxErabu/qmldir")), "module HxErabu\n");
        engine.addImportPath(mods.path());
        QQmlComponent comp(&engine);
        comp.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as B
            import HxUi
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR "/components/preview")).toString().toUtf8() + R"("
            B.ApplicationWindow {
                id: root
                width: 900; height: 620; visible: true
                color: Theme.background
                property alias pane: pane
                property alias look: look
                property int stepped: 0
                function setMode(m) { Theme.mode = m }
                PreviewPane { id: pane; objectName: "pane"; x: 600; width: 300; height: root.height }
                Item { id: host; width: 600; height: root.height; focus: true }
                QuickLookWindow { id: look; objectName: "look"; index: 0; count: 2; focusBack: host
                                  onStepRequested: d => root.stepped += d }
            })",
                     QUrl());
        std::unique_ptr<QObject> win(comp.create());
        QVERIFY2(win, qPrintable(comp.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(win.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *pane = win->property("pane").value<QObject *>();
        QObject *look = win->property("look").value<QObject *>();
        QVERIFY(pane && look);
        auto *ctl = pane->property("controller").value<PreviewController *>();
        QVERIFY(ctl);
        ctl->setDelay(0);
        pane->setProperty("path", pic);
        QTRY_COMPARE(ctl->kind(), QStringLiteral("image"));
        QCOMPARE(ctl->pixelSize(), QSize(320, 200));
        auto *name = itemNamed(win.get(), QStringLiteral("pane-name"));
        QVERIFY(name);
        QCOMPARE(name->property("text").toString(), QStringLiteral("photo.png"));
        QTRY_VERIFY(itemNamed(win.get(), QStringLiteral("pane-info-value-2")));

        // Quick Look: Space opens (the host calls open), arrows ask for the next item, Esc closes
        auto *lookCtl = look->property("controller").value<PreviewController *>();
        lookCtl->setDelay(0);
        look->setProperty("path", txt);
        QMetaObject::invokeMethod(look, "open");
        QTRY_COMPARE(lookCtl->kind(), QStringLiteral("text"));
        QCOMPARE(itemNamed(win.get(), QStringLiteral("ql-name"))->property("text").toString(), QStringLiteral("notes.txt"));
        QCOMPARE(itemNamed(win.get(), QStringLiteral("ql-position"))->property("text").toString(), QStringLiteral("1 / 2"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(win->property("stepped").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(win->property("stepped").toInt(), 0);

        const QString dir = qEnvironmentVariable("ERABU_SHOT_DIR");
        for (const char *mode : {"light", "dark"}) {
            if (dir.isEmpty())
                break;
            QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QString::fromLatin1(mode)));
            QTest::qWait(150);
            QVERIFY(window->grabWindow().save(dir + QStringLiteral("/quick-look-%1.png").arg(QLatin1String(mode))));
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!look->property("visible").toBool());
        for (const char *mode : {"light", "dark"}) {
            if (dir.isEmpty())
                break;
            QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QString::fromLatin1(mode)));
            QTest::qWait(150);
            QVERIFY(window->grabWindow().save(dir + QStringLiteral("/preview-pane-%1.png").arg(QLatin1String(mode))));
        }

        // Office files in the pane and on Quick Look's stage
        const QString docx = file(QStringLiteral("ui/report.docx"), docxBytes());
        const QString xlsx = file(QStringLiteral("ui/book.xlsx"), xlsxBytes());
        const QString pptx = file(QStringLiteral("ui/deck.pptx"), pptxBytes());
        const QList<QPair<QString, QString>> office = {{docx, QStringLiteral("document")}, {xlsx, QStringLiteral("workbook")}, {pptx, QStringLiteral("slides")}};
        for (const auto &[path, kind] : office) {
            pane->setProperty("path", path);
            QTRY_COMPARE(ctl->kind(), kind);
            QTest::qWait(100);
            if (!dir.isEmpty())
                QVERIFY(window->grabWindow().save(dir + QStringLiteral("/preview-pane-%1.png").arg(kind)));
        }
        QVERIFY(itemNamed(win.get(), QStringLiteral("office-slides"))->isVisible());
        look->setProperty("path", pptx);
        QMetaObject::invokeMethod(look, "open");
        QTRY_COMPARE(lookCtl->kind(), QStringLiteral("slides"));
        QTest::keyClick(window, Qt::Key_PageDown); // the next slide, not the next item
        QCOMPARE(lookCtl->page(), 1);
        QCOMPARE(win->property("stepped").toInt(), 0);
        QTest::keyClick(window, Qt::Key_PageUp);
        QCOMPARE(lookCtl->page(), 0);
        if (!dir.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(dir + QStringLiteral("/quick-look-slides.png")));
        }
        look->setProperty("path", xlsx);
        QTRY_COMPARE(lookCtl->kind(), QStringLiteral("workbook"));
        if (!dir.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(dir + QStringLiteral("/quick-look-workbook.png")));
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!look->property("visible").toBool());

        // the Properties window
        QQmlComponent props(&engine);
        props.setData(R"(
            import QtQuick
            import ")" + QUrl::fromLocalFile(QStringLiteral(ERABU_QML_DIR "/components/preview")).toString().toUtf8() + R"("
            PropertiesDialog { visible: true; destroyOnClose: false })", QUrl());
        std::unique_ptr<QObject> pw(props.create());
        QVERIFY2(pw, qPrintable(props.errorString()));
        pw->setProperty("paths", QStringList{pic});
        auto *pwin = qobject_cast<QQuickWindow *>(pw.get());
        QVERIFY(QTest::qWaitForWindowExposed(pwin));
        QTRY_VERIFY(itemNamed(pw.get(), QStringLiteral("props-size")));
        QVERIFY(itemNamed(pw.get(), QStringLiteral("props-size"))->property("text").toString().contains(QStringLiteral("字节")));
        QVERIFY(itemNamed(pw.get(), QStringLiteral("props-dimensions")));
        if (!dir.isEmpty())
            for (const char *mode : {"light", "dark"}) {
                QMetaObject::invokeMethod(win.get(), "setMode", Q_ARG(QVariant, QString::fromLatin1(mode)));
                QTest::qWait(150);
                QVERIFY(pwin->grabWindow().save(dir + QStringLiteral("/properties-%1.png").arg(QLatin1String(mode))));
            }
        QTest::keyClick(pwin, Qt::Key_Escape);
        QTRY_VERIFY(!pwin->isVisible());
    }
};

QTEST_MAIN(TstPreview)
#include "tst_preview.moc"
