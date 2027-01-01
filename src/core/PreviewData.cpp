// Arke's preview reads, ported (see PreviewData.h and docs/arke-parity/preview.md for the line map)
#include "PreviewData.h"

#include "ArchiveEngine.h"
#include "Internal.h"
#include "Mounts.h"
#include "ThumbnailCache.h"
#include "NaturalSort.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTemporaryDir>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <sys/stat.h>
#include <zlib.h>

namespace erabu::preview {

namespace {

const QMimeDatabase &mimeDb()
{
    static const QMimeDatabase db;
    return db;
}

// One external tool run with Arke's timeout (thumbnailer.rs run): stdout, or nullopt when it is missing, fails or
// hangs
std::optional<QByteArray> runTool(const QString &program, const QStringList &args, bool wantOutput = true)
{
    const QString exe = QStandardPaths::findExecutable(program);
    if (exe.isEmpty())
        return std::nullopt;
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C")); // pdf.rs:91: numbers as C writes them
    p.setProcessEnvironment(env);
    p.setStandardInputFile(QProcess::nullDevice());
    if (!wantOutput)
        p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(exe, args);
    if (!p.waitForStarted(kToolTimeoutMs))
        return std::nullopt;
    if (!p.waitForFinished(kToolTimeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        return std::nullopt;
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return std::nullopt;
    return wantOutput ? p.readAllStandardOutput() : QByteArray();
}

// text.rs:83-97 mostly_utf8 / is_cut_sequence
bool isCutSequence(const uchar *b, qsizetype n)
{
    if (n <= 0)
        return false;
    int wanted = 0;
    if (b[0] >= 0xC2 && b[0] <= 0xDF) wanted = 2;
    else if (b[0] >= 0xE0 && b[0] <= 0xEF) wanted = 3;
    else if (b[0] >= 0xF0 && b[0] <= 0xF4) wanted = 4;
    else return false;
    if (n >= wanted)
        return false;
    for (qsizetype i = 1; i < n; ++i)
        if (b[i] < 0x80 || b[i] > 0xBF)
            return false;
    return true;
}

// the length of the valid UTF-8 sequence at b (0 = invalid, -1 = cut by the end)
int utf8Seq(const uchar *b, qsizetype n)
{
    const uchar c = b[0];
    int len = 0;
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) len = 2;
    else if (c >= 0xE0 && c <= 0xEF) len = 3;
    else if (c >= 0xF0 && c <= 0xF4) len = 4;
    else return 0;
    for (int i = 1; i < len; ++i) {
        if (i >= n)
            return -1;
        if (b[i] < 0x80 || b[i] > 0xBF)
            return 0;
    }
    if (c == 0xE0 && b[1] < 0xA0) return 0;
    if (c == 0xED && b[1] > 0x9F) return 0;
    if (c == 0xF0 && b[1] < 0x90) return 0;
    if (c == 0xF4 && b[1] > 0x8F) return 0;
    return len;
}

struct Utf8Check {
    bool valid = true;      // every byte, but maybe a cut tail
    bool cutTail = false;
    qsizetype validUpTo = 0;
    int multi = 0, broken = 0;
};

Utf8Check checkUtf8(const QByteArray &bytes)
{
    Utf8Check r;
    const auto *b = reinterpret_cast<const uchar *>(bytes.constData());
    const qsizetype n = bytes.size();
    qsizetype i = 0;
    while (i < n) {
        const int len = utf8Seq(b + i, n - i);
        if (len > 0) {
            if (len > 1)
                ++r.multi;
            i += len;
            continue;
        }
        if (len < 0 || isCutSequence(b + i, n - i)) {
            // only the end cut it short
            if (r.valid) {
                r.cutTail = true;
                r.validUpTo = i;
            }
            break;
        }
        if (r.valid)
            r.validUpTo = i;
        r.valid = false;
        ++r.broken;
        ++i;
    }
    if (r.valid && !r.cutTail)
        r.validUpTo = n;
    return r;
}

QString utf16Prefix(const QByteArray &bytes, bool le)
{
    const qsizetype pairs = bytes.size() / 2;
    QList<char16_t> units;
    units.reserve(pairs);
    const auto *b = reinterpret_cast<const uchar *>(bytes.constData());
    for (qsizetype i = 0; i < pairs; ++i)
        units.append(le ? char16_t(b[2 * i] | (b[2 * i + 1] << 8)) : char16_t((b[2 * i] << 8) | b[2 * i + 1]));
    // text.rs:133-143: a high surrogate left last is half a character
    if (!units.isEmpty() && units.last() >= 0xD800 && units.last() < 0xDC00)
        units.removeLast();
    return QString(reinterpret_cast<const QChar *>(units.constData()), units.size());
}

// text.rs:163-181
std::optional<bool> utf16WithoutBom(const QByteArray &bytes)
{
    const qsizetype pairs = bytes.size() / 2;
    if (pairs < 4)
        return std::nullopt;
    qsizetype zeroEven = 0, zeroOdd = 0;
    for (qsizetype i = 0; i < pairs; ++i) {
        zeroEven += bytes[2 * i] == 0;
        zeroOdd += bytes[2 * i + 1] == 0;
    }
    auto mostly = [&](qsizetype n) { return n * 10 >= pairs * 4; };
    auto rarely = [&](qsizetype n) { return n * 20 <= pairs; };
    if (mostly(zeroOdd) && rarely(zeroEven))
        return true;
    if (mostly(zeroEven) && rarely(zeroOdd))
        return false;
    return std::nullopt;
}

QString legacyDecode(const QByteArray &bytes)
{
    QList<QByteArray> lines = bytes.left(16 * 1024).split('\n');
    if (lines.size() > 200)
        lines.resize(200);
    const QByteArray enc = archive::detail::guessEncoding(lines);
    return archive::detail::decode(bytes, enc.isEmpty() ? QByteArray("GB18030") : enc);
}

// ---- EXIF (exif.rs) --------------------------------------------------------------------------------------------
struct Tiff {
    QByteArray d;
    bool le = true;
    quint16 u16(qint64 at) const
    {
        if (at < 0 || at + 2 > d.size()) return 0;
        const auto *p = reinterpret_cast<const uchar *>(d.constData() + at);
        return le ? qFromLittleEndian<quint16>(p) : qFromBigEndian<quint16>(p);
    }
    quint32 u32(qint64 at) const
    {
        if (at < 0 || at + 4 > d.size()) return 0;
        const auto *p = reinterpret_cast<const uchar *>(d.constData() + at);
        return le ? qFromLittleEndian<quint32>(p) : qFromBigEndian<quint32>(p);
    }
    struct Field {
        quint16 tag = 0, type = 0;
        quint32 count = 0, value = 0; // value: the 4 bytes in place (an offset when the data does not fit)
        qint64 at = 0;                // where those 4 bytes are
    };
    QList<Field> ifd(qint64 off) const
    {
        QList<Field> out;
        const int n = u16(off);
        if (off <= 0 || n <= 0 || n > 1000)
            return out;
        for (int i = 0; i < n; ++i) {
            const qint64 e = off + 2 + qint64(i) * 12;
            if (e + 12 > d.size())
                break;
            out.append({u16(e), u16(e + 2), u32(e + 4), u32(e + 8), e + 8});
        }
        return out;
    }
    static const Field *find(const QList<Field> &fs, quint16 tag)
    {
        for (const Field &f : fs)
            if (f.tag == tag)
                return &f;
        return nullptr;
    }
    QString ascii(const Field *f) const
    {
        if (!f || f->type != 2 || f->count == 0 || f->count > 4096)
            return {};
        const qint64 at = f->count <= 4 ? f->at : qint64(f->value);
        if (at < 0 || at + f->count > d.size())
            return {};
        QByteArray s = d.mid(at, f->count);
        const int nul = s.indexOf('\0');
        if (nul >= 0)
            s.truncate(nul);
        return QString::fromUtf8(s).trimmed();
    }
    std::optional<QPair<quint32, quint32>> rational(const Field *f) const
    {
        if (!f || (f->type != 5 && f->type != 10) || f->count < 1)
            return std::nullopt;
        const quint32 n = u32(f->value), dd = u32(f->value + 4);
        if (dd == 0)
            return std::nullopt;
        return QPair<quint32, quint32>{n, dd};
    }
    std::optional<quint32> shortValue(const Field *f) const
    {
        if (!f || f->count < 1)
            return std::nullopt;
        if (f->type == 3)
            return u16(f->at);
        if (f->type == 4)
            return f->value;
        return std::nullopt;
    }
};

QString trimFloat(double v) // exif.rs:865
{
    QString s = QString::number(v, 'f', 1);
    if (s.endsWith(QLatin1String(".0")))
        s.chop(2);
    return s;
}

QString formatExposure(quint32 n, quint32 d) // exif.rs:852
{
    if (n == 0)
        return QStringLiteral("0 s");
    if (n < d)
        return QStringLiteral("1/%1 s").arg(std::round(double(d) / double(n)));
    return trimFloat(double(n) / double(d)) + QStringLiteral(" s");
}

QString formatExifDate(QString raw) // exif.rs:839
{
    if (raw.size() >= 10 && raw[4] == u':' && raw[7] == u':') {
        raw[4] = u'-';
        raw[7] = u'-';
    }
    if (raw.size() >= 16)
        raw.truncate(16);
    return raw;
}

QString plural(qint64 n, const char *one, const char *other)
{
    return (n == 1 ? QString::fromUtf8(one) : QString::fromUtf8(other)).arg(QLocale::system().toString(n));
}

// file kinds of the summary and the space card: the MIME type's family
bool isArchiveMime(const QString &m)
{
    static const QStringList archives = {"application/zip", "application/x-7z-compressed", "application/vnd.rar",
        "application/x-rar", "application/x-tar", "application/x-compressed-tar", "application/x-bzip-compressed-tar",
        "application/x-xz-compressed-tar", "application/x-zstd-compressed-tar", "application/gzip", "application/x-bzip2",
        "application/x-xz", "application/zstd", "application/x-cd-image", "application/x-iso9660-image", "application/x-lzh-compressed",
        "application/x-cpio", "application/x-arj", "application/vnd.ms-cab-compressed", "application/x-lzma"};
    return archives.contains(m);
}

bool isCodeMime(const QMimeType &t)
{
    const QString n = t.name();
    return t.inherits(QStringLiteral("application/x-executable")) || t.inherits(QStringLiteral("application/x-sharedlib"))
        || n.startsWith(QLatin1String("text/x-")) || t.inherits(QStringLiteral("application/x-shellscript"))
        || n == QLatin1String("application/javascript") || n == QLatin1String("application/json")
        || n == QLatin1String("application/xml") || n == QLatin1String("text/html") || n == QLatin1String("text/css")
        || n == QLatin1String("application/x-yaml") || n == QLatin1String("application/toml");
}

bool isDocumentMime(const QMimeType &t)
{
    const QString n = t.name();
    return n == QLatin1String("application/pdf") || n.startsWith(QLatin1String("application/vnd.openxmlformats"))
        || n.startsWith(QLatin1String("application/vnd.oasis.opendocument")) || n.startsWith(QLatin1String("application/vnd.ms-"))
        || n == QLatin1String("application/msword") || n == QLatin1String("application/rtf") || t.inherits(QStringLiteral("text/plain"));
}

} // namespace

// ==== text ======================================================================================================

QString encodingLabel(Encoding e)
{
    switch (e) {
    case Encoding::Utf8: return QStringLiteral("UTF-8");
    case Encoding::Utf16Le: return QStringLiteral("UTF-16 LE");
    case Encoding::Utf16Be: return QStringLiteral("UTF-16 BE");
    case Encoding::Legacy: return label(QStringLiteral("preview.encoding_legacy"));
    }
    return {};
}

int bomLength(const QByteArray &b)
{
    if (b.startsWith("\xEF\xBB\xBF"))
        return 3;
    if (b.startsWith("\xFF\xFE") || b.startsWith("\xFE\xFF"))
        return 2;
    return 0;
}

std::optional<Decoded> decodeText(const QByteArray &bytes)
{
    if (bytes.startsWith("\xEF\xBB\xBF")) {
        const QByteArray rest = bytes.mid(3);
        const Utf8Check c = checkUtf8(rest);
        return Decoded{c.cutTail ? QString::fromUtf8(rest.left(c.validUpTo)) : QString::fromUtf8(rest), Encoding::Utf8};
    }
    if (bytes.startsWith("\xFF\xFE"))
        return Decoded{utf16Prefix(bytes.mid(2), true), Encoding::Utf16Le};
    if (bytes.startsWith("\xFE\xFF"))
        return Decoded{utf16Prefix(bytes.mid(2), false), Encoding::Utf16Be};
    if (const auto le = utf16WithoutBom(bytes))
        return Decoded{utf16Prefix(bytes, *le), *le ? Encoding::Utf16Le : Encoding::Utf16Be};
    if (bytes.contains('\0'))
        return std::nullopt;
    const Utf8Check c = checkUtf8(bytes);
    if (c.valid)
        return Decoded{QString::fromUtf8(bytes.left(c.validUpTo)), Encoding::Utf8};
    // text.rs:88-97: a few stray bytes in an otherwise UTF-8 file
    if (c.multi > 0 && c.broken * 20 <= c.multi) {
        QByteArray keep = bytes;
        if (c.cutTail)
            keep.truncate(c.validUpTo);
        return Decoded{QString::fromUtf8(keep), Encoding::Utf8};
    }
    return Decoded{legacyDecode(bytes), Encoding::Legacy};
}

bool isMarkdown(const QString &path)
{
    const QString ext = QFileInfo(path).suffix();
    return ext.compare(QLatin1String("md"), Qt::CaseInsensitive) == 0 || ext.compare(QLatin1String("markdown"), Qt::CaseInsensitive) == 0;
}

// ==== EXIF ======================================================================================================

std::optional<PhotoInfo> parseExif(const QByteArray &raw)
{
    Tiff t{raw};
    if (raw.startsWith("II*\0"))
        t.le = true;
    else if (raw.startsWith(QByteArray("MM\0*", 4)))
        t.le = false;
    else
        return std::nullopt;
    const auto ifd0 = t.ifd(t.u32(4));
    const Tiff::Field *ptr = Tiff::find(ifd0, 0x8769); // EXIF_IFD
    const auto exif = ptr ? t.ifd(ptr->value) : ifd0;
    const QString make = t.ascii(Tiff::find(ifd0, 0x010F)), model = t.ascii(Tiff::find(ifd0, 0x0110));
    PhotoInfo info;
    // exif.rs:306-313: the model often includes the make already
    if (!make.isEmpty() && !model.isEmpty())
        info.camera = model.toLower().startsWith(make.toLower()) ? model : make + u' ' + model;
    else
        info.camera = make.isEmpty() ? model : make;
    const QString date = t.ascii(Tiff::find(exif, 0x9003));
    if (!date.isEmpty())
        info.taken = formatExifDate(date);
    info.lens = t.ascii(Tiff::find(exif, 0xA434));
    QStringList parts;
    if (const auto r = t.rational(Tiff::find(exif, 0x829A)))
        parts << formatExposure(r->first, r->second);
    if (const auto r = t.rational(Tiff::find(exif, 0x829D)))
        parts << QStringLiteral("f/") + trimFloat(double(r->first) / double(r->second));
    if (const auto iso = t.shortValue(Tiff::find(exif, 0x8827)))
        parts << QStringLiteral("ISO %1").arg(*iso);
    const auto mm35 = t.shortValue(Tiff::find(exif, 0xA405));
    if (mm35 && *mm35 > 0)
        parts << QStringLiteral("%1 mm").arg(*mm35);
    else if (const auto r = t.rational(Tiff::find(exif, 0x920A)))
        parts << trimFloat(double(r->first) / double(r->second)) + QStringLiteral(" mm");
    info.exposure = parts.join(QStringLiteral(" · "));
    if (info.empty())
        return std::nullopt;
    return info;
}

std::optional<PhotoInfo> photoInfo(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QByteArray head = f.read(256 * 1024);
    if (head.startsWith("II*\0") || head.startsWith(QByteArray("MM\0*", 4)))
        return parseExif(head);
    if (!head.startsWith("\xFF\xD8"))
        return std::nullopt;
    // the JPEG's segments up to its APP1 "Exif\0\0"
    qint64 at = 2;
    while (at + 4 <= head.size()) {
        if (uchar(head[at]) != 0xFF)
            return std::nullopt;
        const uchar marker = uchar(head[at + 1]);
        const int len = (uchar(head[at + 2]) << 8) | uchar(head[at + 3]);
        if (marker == 0xDA || len < 2)
            return std::nullopt;
        if (marker == 0xE1 && head.mid(at + 4, 6) == QByteArray("Exif\0\0", 6))
            return parseExif(head.mid(at + 10, len - 8));
        at += 2 + len;
    }
    return std::nullopt;
}

// ==== media =====================================================================================================

std::optional<MediaDetails> parseFfprobe(const QByteArray &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject())
        return std::nullopt;
    const QJsonObject probe = doc.object();
    const QJsonArray streams = probe.value(QStringLiteral("streams")).toArray();
    QJsonObject video, audio;
    bool hasVideo = false, hasAudio = false;
    for (const QJsonValue &v : streams) {
        const QJsonObject s = v.toObject();
        const QString type = s.value(QStringLiteral("codec_type")).toString();
        if (!hasVideo && type == QLatin1String("video")
            && s.value(QStringLiteral("disposition")).toObject().value(QStringLiteral("attached_pic")).toInt() != 1) {
            video = s;
            hasVideo = true;
        } else if (!hasAudio && type == QLatin1String("audio")) {
            audio = s;
            hasAudio = true;
        }
    }
    auto number = [](const QJsonValue &v) -> qint64 {
        if (v.isDouble())
            return qint64(v.toDouble());
        bool ok = false;
        const qint64 n = v.toString().toLongLong(&ok);
        return ok ? n : 0;
    };
    auto seconds = [](const QJsonValue &v) -> double {
        bool ok = false;
        const double s = v.toString().toDouble(&ok);
        return ok && std::isfinite(s) && s > 0 ? s : 0.0;
    };
    const QJsonObject format = probe.value(QStringLiteral("format")).toObject();
    MediaDetails m;
    if (hasVideo) {
        m.width = int(number(video.value(QStringLiteral("width"))));
        m.height = int(number(video.value(QStringLiteral("height"))));
    }
    double duration = seconds(format.value(QStringLiteral("duration")));
    if (duration <= 0)
        duration = seconds((hasVideo ? video : audio).value(QStringLiteral("duration")));
    if (duration > 0)
        m.durationMs = qint64(std::llround(duration * 1000.0));
    if (!hasVideo && hasAudio) {
        m.bitrate = number(audio.value(QStringLiteral("bit_rate")));
        if (m.bitrate == 0)
            m.bitrate = number(format.value(QStringLiteral("bit_rate")));
    } else {
        m.bitrate = number(format.value(QStringLiteral("bit_rate")));
    }
    if (hasVideo) {
        // ffprobe.rs:138-151 frames_per_1000_s
        const QStringList rate = video.value(QStringLiteral("avg_frame_rate")).toString().split(u'/');
        if (rate.size() == 2) {
            const quint64 num = rate[0].trimmed().toULongLong(), den = rate[1].trimmed().toULongLong();
            if (den > 0)
                m.frameRate = quint32(std::min<quint64>((num * 1000 + den / 2) / den, 0xFFFFFFFFu));
        }
        // ffprobe.rs:126-136: the size one sees, not the stored one
        double deg = 0;
        bool turned = false;
        for (const QJsonValue &sd : video.value(QStringLiteral("side_data_list")).toArray()) {
            const QJsonValue r = sd.toObject().value(QStringLiteral("rotation"));
            if (r.isDouble()) {
                deg = r.toDouble();
                turned = true;
                break;
            }
        }
        if (!turned)
            deg = video.value(QStringLiteral("tags")).toObject().value(QStringLiteral("rotate")).toString().trimmed().toDouble();
        const qint64 d = qint64(std::llround(deg));
        if (((d % 180) + 180) % 180 == 90)
            std::swap(m.width, m.height);
    }
    if (m.empty())
        return std::nullopt;
    return m;
}

std::optional<MediaDetails> mediaDetails(const QString &path)
{
    if (!QFileInfo(path).isAbsolute())
        return std::nullopt;
    // ffprobe.rs:37-40: as a file, whatever its name (`a:b.mp4`)
    const auto out = runTool(QStringLiteral("ffprobe"), {QStringLiteral("-v"), QStringLiteral("quiet"), QStringLiteral("-print_format"),
                                                         QStringLiteral("json"), QStringLiteral("-show_format"), QStringLiteral("-show_streams"),
                                                         QStringLiteral("file:") + path});
    return out ? parseFfprobe(*out) : std::nullopt;
}

QString formatDuration(qint64 ms)
{
    const qint64 s = ms / 1000, h = s / 3600, m = s / 60 % 60, sec = s % 60;
    if (h > 0)
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QChar(u'0')).arg(sec, 2, 10, QChar(u'0'));
    return QStringLiteral("%1:%2").arg(m).arg(sec, 2, 10, QChar(u'0'));
}

QString formatBitrate(qint64 bps)
{
    return QLocale(QLocale::English).toString(bps / 1000) + QStringLiteral(" kbps");
}

QString formatFrameRate(quint32 per1000)
{
    const quint64 hundredths = (quint64(per1000) + 5) / 10;
    const quint64 whole = hundredths / 100, part = hundredths % 100;
    QString n;
    if (part == 0)
        n = QString::number(whole);
    else if (part % 10 == 0)
        n = QStringLiteral("%1.%2").arg(whole).arg(part / 10);
    else
        n = QStringLiteral("%1.%2").arg(whole).arg(part, 2, 10, QChar(u'0'));
    return n + QStringLiteral(" fps");
}

// ==== PDF =======================================================================================================

PdfInfo parsePdfInfo(const QString &text)
{
    PdfInfo info;
    int turn = 0;
    bool sized = false, rotated = false;
    for (const QString &line : text.split(u'\n')) {
        const int colon = line.indexOf(u':');
        if (colon < 0)
            continue;
        const QString key = line.left(colon).trimmed(), value = line.mid(colon + 1).trimmed();
        if (key == QLatin1String("Pages")) {
            info.pages = value.toInt();
        } else if (key.startsWith(QLatin1String("Page ")) && key.endsWith(QLatin1String(" size")) && !sized) {
            sized = true;
            const QStringList w = value.split(u' ', Qt::SkipEmptyParts); // `595 x 842 pts (A4)`
            bool a = false, b = false;
            const double width = w.value(0).toDouble(&a), height = w.value(2).toDouble(&b);
            if (a && b)
                info.size = QSizeF(width, height);
        } else if (key.startsWith(QLatin1String("Page ")) && key.endsWith(QLatin1String(" rot")) && !rotated) {
            rotated = true;
            turn = value.toInt();
        }
    }
    if (((turn % 180) + 180) % 180 == 90 && info.size.isValid())
        info.size.transpose();
    return info;
}

QSize fitPage(double pw, double ph, QSize max)
{
    constexpr int kMaxSide = 4096; // pdf.rs:24
    const double mw = std::clamp(max.width(), 1, kMaxSide), mh = std::clamp(max.height(), 1, kMaxSide);
    pw = std::max(pw, 1.0);
    ph = std::max(ph, 1.0);
    const double scale = std::min(mw / pw, mh / ph);
    auto side = [&](double v) { return std::clamp(int(std::lround(v * scale)), 1, kMaxSide); };
    return {side(pw), side(ph)};
}

bool canRenderPdf()
{
    return !QStandardPaths::findExecutable(QStringLiteral("pdftoppm")).isEmpty()
        && !QStandardPaths::findExecutable(QStringLiteral("pdfinfo")).isEmpty();
}

int renderPdfPage(const QString &path, int page, QSize max, const QString &pngOut)
{
    if (!QFileInfo(path).isAbsolute() || !canRenderPdf())
        return 0;
    auto readInfo = [&](std::optional<int> p) -> std::optional<PdfInfo> {
        QStringList args;
        if (p)
            args << QStringLiteral("-f") << QString::number(*p + 1) << QStringLiteral("-l") << QString::number(*p + 1);
        args << path;
        const auto out = runTool(QStringLiteral("pdfinfo"), args);
        if (!out)
            return std::nullopt;
        return parsePdfInfo(QString::fromUtf8(*out));
    };
    // pdf.rs:118-137: a page past the end makes pdfinfo fail; then the whole document with the last page's size
    auto asked = readInfo(page);
    const bool ofPage = asked.has_value();
    if (!asked)
        asked = readInfo(std::nullopt);
    if (!asked || asked->pages <= 0)
        return 0;
    PdfInfo info = *asked;
    page = std::min(page, info.pages - 1);
    if (!ofPage && page > 0)
        if (auto last = readInfo(page))
            info.size = last->size;
    QString root = pngOut;
    if (root.endsWith(QLatin1String(".png")))
        root.chop(4);
    const QString n = QString::number(page + 1);
    QStringList args = {QStringLiteral("-png"), QStringLiteral("-singlefile"), QStringLiteral("-cropbox"), QStringLiteral("-f"), n,
                        QStringLiteral("-l"), n};
    if (info.size.isValid()) {
        const QSize px = fitPage(info.size.width(), info.size.height(), max);
        args << QStringLiteral("-scale-to-x") << QString::number(px.width()) << QStringLiteral("-scale-to-y") << QString::number(px.height());
    } else {
        args << QStringLiteral("-scale-to") << QString::number(std::clamp(std::min(max.width(), max.height()), 1, 4096));
    }
    args << path << root;
    if (!runTool(QStringLiteral("pdftoppm"), args, false) || !QFileInfo::exists(root + QStringLiteral(".png")))
        return 0;
    return info.pages;
}

int turned(int page, int pages, Turn turn)
{
    const int last = std::max(pages - 1, 0);
    int next = page;
    switch (turn) {
    case Turn::Prev: if (page <= 0) return -1; next = page - 1; break;
    case Turn::Next: if (page >= last) return -1; next = page + 1; break;
    case Turn::First: next = 0; break;
    case Turn::Last: next = last; break;
    }
    return next == page ? -1 : next;
}

// ==== .gz =======================================================================================================

std::optional<GzipInner> inspectGzip(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() < 18)
        return std::nullopt;
    const QByteArray h = f.read(64 * 1024);
    if (h.size() < 10 || uchar(h[0]) != 0x1F || uchar(h[1]) != 0x8B || h[2] != 8)
        return std::nullopt;
    const uchar flags = uchar(h[3]);
    qsizetype at = 10;
    if (flags & 0x04) { // FEXTRA
        if (at + 2 > h.size()) return std::nullopt;
        at += 2 + (uchar(h[at]) | (uchar(h[at + 1]) << 8));
    }
    GzipInner g;
    if (flags & 0x08) { // FNAME, Latin-1 by the format, UTF-8 by every tool now
        const qsizetype end = h.indexOf('\0', at);
        if (end < 0) return std::nullopt;
        const QByteArray raw = h.mid(at, end - at);
        g.name = QFileInfo(checkUtf8(raw).valid ? QString::fromUtf8(raw) : QString::fromLatin1(raw)).fileName();
        at = end + 1;
    }
    if (g.name.isEmpty()) {
        // load.rs:394-402: `gzip` on a pipe stores no name: the file's own without .gz
        const QString own = QFileInfo(path).fileName();
        const QString stem = own.endsWith(QLatin1String(".gz"), Qt::CaseInsensitive) ? own.chopped(3) : own;
        g.name = stem.isEmpty() ? own : stem;
    }
    // the size field: the last four bytes (mod 2^32)
    if (f.seek(f.size() - 4)) {
        const QByteArray tail = f.read(4);
        if (tail.size() == 4)
            g.size = qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(tail.constData()));
    }
    // at most kTextHead of the content
    f.seek(0);
    z_stream zs{};
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK)
        return g;
    QByteArray out(int(kTextHead), Qt::Uninitialized);
    zs.next_out = reinterpret_cast<Bytef *>(out.data());
    zs.avail_out = uInt(out.size());
    QByteArray in;
    int rc = Z_OK;
    while (zs.avail_out > 0 && rc == Z_OK) {
        if (zs.avail_in == 0) {
            in = f.read(64 * 1024);
            if (in.isEmpty())
                break;
            zs.next_in = reinterpret_cast<Bytef *>(in.data());
            zs.avail_in = uInt(in.size());
        }
        rc = inflate(&zs, Z_NO_FLUSH);
    }
    out.truncate(out.size() - int(zs.avail_out));
    inflateEnd(&zs);
    g.head = out;
    return g;
}

QString gzipSummary(const GzipInner &g)
{
    return g.size >= 0 ? QStringLiteral("%1 (%2)").arg(g.name, formatSize(g.size)) : g.name;
}

// ==== facts =====================================================================================================

QString sniffMime(const QString &path)
{
    const QFileInfo fi(path);
    if (fi.isDir())
        return QStringLiteral("inode/directory");
    const QMimeType byContent = mimeDb().mimeTypeForFile(fi, QMimeDatabase::MatchContent);
    const QMimeType byName = mimeDb().mimeTypeForFile(fi, QMimeDatabase::MatchExtension);
    // "无视后缀": the bytes win unless they only say "some bytes" / "some text", where the name knows more
    const QString c = byContent.name();
    if (byContent.isValid() && c != QLatin1String("application/octet-stream") && !(c == QLatin1String("text/plain") && byName.inherits(c))
        && !byName.inherits(c))
        return c;
    if (byName.isValid() && !byName.isDefault())
        return byName.name();
    return byContent.isValid() ? c : QStringLiteral("application/octet-stream");
}

Facts facts(const QString &path)
{
    Facts f;
    const QFileInfo fi(path);
    f.path = fi.absoluteFilePath();
    f.name = fi.fileName().isEmpty() ? f.path : fi.fileName();
    f.folder = fi.absolutePath();
    if (f.path == QLatin1String("/"))
        f.folder.clear();
    f.isLink = fi.isSymLink();
    if (f.isLink)
        f.linkTarget = fi.symLinkTarget();
    f.exists = fi.exists();
    if (!f.exists)
        return f;
    f.isDir = fi.isDir();
    f.mime = sniffMime(f.path);
    const QMimeType t = mimeDb().mimeTypeForName(f.mime);
    f.mimeComment = t.comment();
    f.iconName = t.iconName();
    f.size = f.isDir ? 0 : fi.size();
    f.created = fi.birthTime();
    f.modified = fi.lastModified();
    f.accessed = fi.lastRead();
    f.hidden = f.name.startsWith(u'.');
    struct stat st{};
    if (::stat(QFile::encodeName(f.path).constData(), &st) == 0) {
        if (!f.isDir)
            f.onDisk = qint64(st.st_blocks) * 512;
        f.readOnly = (st.st_mode & 0222) == 0;
    }
    return f;
}

QString typeLabel(const Facts &f)
{
    if (f.isDir)
        return QStringLiteral("文件夹");
    return f.mimeComment.isEmpty() ? f.mime : f.mimeComment;
}

QString formatSize(qint64 bytes)
{
    return erabu::formatSize(bytes);
}

QString formatTime(const QDateTime &t)
{
    return t.isValid() ? QLocale::system().toString(t, QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

QString formatTimeLong(const QDateTime &t)
{
    return t.isValid() ? QLocale::system().toString(t, QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString();
}

// ==== listings ==================================================================================================

FolderList listFolder(const QString &path, bool showHidden, int limit)
{
    FolderList out;
    QDir dir(path);
    if (!dir.exists() || !dir.isReadable()) {
        out.readable = false;
        return out;
    }
    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
    if (showHidden)
        filters |= QDir::Hidden;
    const QFileInfoList all = dir.entryInfoList(filters, QDir::NoSort);
    QList<Item> items;
    items.reserve(all.size());
    for (const QFileInfo &fi : all)
        items.append({fi.fileName(), fi.isDir(), fi.isDir() ? -1 : fi.size(), QString(), 0});
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        if (a.isDir != b.isDir)
            return a.isDir;
        return naturalCompare(a.name, b.name) < 0;
    });
    out.total = int(items.size());
    if (items.size() > limit)
        items.resize(limit);
    for (Item &i : items)
        i.mime = i.isDir ? QStringLiteral("inode/directory") : mimeDb().mimeTypeForFile(i.name, QMimeDatabase::MatchExtension).name();
    out.entries = std::move(items);
    return out;
}

ArchiveList listArchive(const QString &path, int limit, const std::atomic_bool *cancel)
{
    namespace a = erabu::archive;
    ArchiveList out;
    const a::Detection d = a::detect(path, a::DetectDepth::Quick);
    if (!d.isArchive()) {
        out.error = QStringLiteral("这不是能打开的压缩包");
        return out;
    }
    if (d.disguise != a::Disguise::None)
        out.disguise = d.description;
    a::OpenOptions opt;
    opt.sniff = false; // looking at a file never asks, nor tries the book (preview.rs:250-252 PreviewBody::Locked)
    a::Control control;
    QList<a::Entry> entries;
    const a::Result r = a::list(d, opt, [&](const QList<a::Entry> &batch) {
        if (cancel && cancel->load()) {
            control.cancel();
            return false;
        }
        entries.append(batch);
        return true;
    }, &control);
    if (r.status == a::Status::NeedPassword || r.status == a::Status::WrongPassword) {
        out.locked = true;
        return out;
    }
    if (r.status == a::Status::Cancelled) {
        out.complete = false;
    } else if (r.status != a::Status::Ok && entries.isEmpty()) {
        out.error = r.message.isEmpty() ? QStringLiteral("无法读取这个压缩包") : r.message;
        return out;
    }
    // every folder of the tree, also the ones only implied by a path (load.rs archive_preview: into_tree_order)
    QMap<QString, Item> byPath;
    for (const a::Entry &e : std::as_const(entries)) {
        QString p = e.path;
        while (p.endsWith(u'/'))
            p.chop(1);
        if (p.isEmpty())
            continue;
        if (!e.isDir) {
            ++out.files;
            if (e.size > 0)
                out.size += e.size;
        }
        if (!byPath.contains(p) || !e.isDir)
            byPath.insert(p, {p, e.isDir, e.isDir ? -1 : e.size, QString(), int(p.count(u'/'))});
        for (int slash = p.lastIndexOf(u'/'); slash > 0; slash = p.lastIndexOf(u'/', slash - 1)) {
            const QString parent = p.left(slash);
            if (byPath.contains(parent))
                break;
            byPath.insert(parent, {parent, true, -1, QString(), int(parent.count(u'/'))});
        }
    }
    for (const Item &i : std::as_const(byPath))
        out.dirs += i.isDir;
    // tree order: each folder's folders first, then its files, natural names
    QHash<QString, QList<Item>> children;
    for (const Item &i : std::as_const(byPath)) {
        const int slash = i.name.lastIndexOf(u'/');
        children[slash < 0 ? QString() : i.name.left(slash)].append(i);
    }
    std::function<void(const QString &)> walk = [&](const QString &dir) {
        QList<Item> kids = children.value(dir);
        std::sort(kids.begin(), kids.end(), [](const Item &x, const Item &y) {
            if (x.isDir != y.isDir)
                return x.isDir;
            return naturalCompare(x.name, y.name) < 0;
        });
        for (const Item &k : std::as_const(kids)) {
            if (out.rows.size() >= limit) {
                out.complete = false;
                return;
            }
            out.rows.append(k);
            if (k.isDir)
                walk(k.name);
        }
    };
    walk(QString());
    if (out.rows.size() < byPath.size())
        out.complete = false;
    return out;
}

QString archiveSummary(const ArchiveList &a)
{
    QString text = QStringLiteral("%1、%2 · 解压后 %3")
                       .arg(plural(a.files, "%1 个文件", "%1 个文件"), plural(a.dirs, "%1 个文件夹", "%1 个文件夹"), formatSize(a.size));
    if (!a.complete)
        text += label(QStringLiteral("preview.archive_partial"));
    return text;
}

// ==== one read ==================================================================================================

QString kindName(Kind k)
{
    switch (k) {
    case Kind::Loading: return QStringLiteral("loading");
    case Kind::Image: return QStringLiteral("image");
    case Kind::Text: return QStringLiteral("text");
    case Kind::Markdown: return QStringLiteral("markdown");
    case Kind::Gzip: return QStringLiteral("gzip");
    case Kind::Archive: return QStringLiteral("archive");
    case Kind::Folder: return QStringLiteral("folder");
    case Kind::Pdf: return QStringLiteral("pdf");
    case Kind::Video: return QStringLiteral("video");
    case Kind::Audio: return QStringLiteral("audio");
    case Kind::Document: return QStringLiteral("document");
    case Kind::Workbook: return QStringLiteral("workbook");
    case Kind::Slides: return QStringLiteral("slides");
    case Kind::Nothing: return QStringLiteral("nothing");
    case Kind::Unreadable: return QStringLiteral("unreadable");
    case Kind::Locked: return QStringLiteral("locked");
    }
    return {};
}

namespace {

// a video's frame or an audio file's cover: the shared thumbnail cache, else ffmpeg (Arke's video_thumbnail: the
// desktop's thumbnailer, thumbnailer.rs)
// video-host/src/thumbnail.rs: a frame a tenth of the way into a video, as a desktop thumbnailer makes it
QString posterFrame(const QString &path, const QString &scratch, bool audio, qint64 durationMs)
{
    const QString out = scratch + QStringLiteral("/frame.png");
    QFile::remove(out);
    QStringList args = {QStringLiteral("-v"), QStringLiteral("quiet"), QStringLiteral("-y")};
    if (!audio)
        args << QStringLiteral("-ss") << QString::number(durationMs > 0 ? double(durationMs) / 10000.0 : 0.0, 'f', 3);
    args << QStringLiteral("-i") << QStringLiteral("file:") + path;
    if (audio)
        args << QStringLiteral("-an") << QStringLiteral("-map") << QStringLiteral("0:v:0?");
    args << QStringLiteral("-frames:v") << QStringLiteral("1") << QStringLiteral("-vf")
         << QStringLiteral("scale='min(%1,iw)':-2").arg(kImageSide) << out;
    if (runTool(QStringLiteral("ffmpeg"), args, false) && QFileInfo(out).size() > 0)
        return out;
    if (!audio && durationMs > 0) { // a seek past what decodes: the first frame
        args.removeAt(args.indexOf(QStringLiteral("-ss")) + 1);
        args.removeAt(args.indexOf(QStringLiteral("-ss")));
        if (runTool(QStringLiteral("ffmpeg"), args, false) && QFileInfo(out).size() > 0)
            return out;
    }
    return {};
}

bool isTextMime(const QMimeType &t)
{
    return t.inherits(QStringLiteral("text/plain")) || isCodeMime(t);
}

void loadText(Loaded &l, const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QByteArray bytes = f.read(kTextHead);
    auto decoded = decodeText(bytes);
    if (!decoded)
        return;
    const bool goesOn = std::max<qint64>(l.facts.size, bytes.size()) > kTextHead;
    l.text = decoded->text;
    l.encoding = decoded->encoding;
    l.textGoesOn = goesOn;
    l.lang = QFileInfo(path).suffix().toLower();
    // load.rs:880-885
    l.kind = isMarkdown(path) && !goesOn ? Kind::Markdown : Kind::Text;
}

} // namespace

Loaded load(const QString &path, const Options &opt)
{
    Loaded l;
    l.facts = facts(path);
    const Facts &f = l.facts;
    auto cancelled = [&] { return opt.cancel && opt.cancel->load(); };
    if (!f.exists) {
        l.kind = Kind::Nothing;
        return l;
    }
    if (f.isDir) { // load.rs:747-749
        l.folder = listFolder(path, opt.showHidden);
        l.kind = Kind::Folder;
        return l;
    }
    const QMimeType mime = mimeDb().mimeTypeForName(f.mime);
    const QString name = f.name;
    // Office Open XML by extension (office.rs load_office). One that isn't a package at all falls through to the
    // content checks below: HX-Erabu's own, a renamed archive or video still previews as what it is
    if (const office::Kind ok = office::kindOf(name); ok != office::Kind::None) {
        office::Error e = office::Error::None;
        if (ok == office::Kind::Document) {
            e = office::readDocument(path, &l.document);
            l.kind = Kind::Document;
        } else if (ok == office::Kind::Workbook) {
            e = office::readWorkbook(path, opt.sheet, &l.workbook);
            l.kind = Kind::Workbook;
        } else {
            e = office::readPresentation(path, &l.deck);
            l.kind = Kind::Slides;
            // a thumbnail that doesn't decode (some tools write WMF) just isn't shown
            if (!l.deck.thumbnail.isEmpty() && !opt.scratch.isEmpty()) {
                const QString out = opt.scratch + QStringLiteral("/slides-thumb.img");
                QFile file(out);
                QSize s;
                if (file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(l.deck.thumbnail) == l.deck.thumbnail.size()) {
                    file.close();
                    if (opt.imageProbe && opt.imageProbe(out, &s))
                        l.imageFile = out;
                }
            }
            l.deck.thumbnail.clear();
        }
        if (e == office::Error::None)
            return l;
        if (e != office::Error::Malformed) {
            l.kind = Kind::Unreadable;
            l.reason = office::errorText(e);
            return l;
        }
        l = Loaded{};
        l.facts = facts(path);
    }
    // HX-Erabu's own: an archive under another face (a video with a 7z after it, an Apate mask, a renamed one) is
    // previewed as the archive it holds; the name and the first bytes decide nothing here
    const bool archiveByName = archive::guessFromName(name) != archive::Format::Unknown;
    const bool gz = name.endsWith(QLatin1String(".gz"), Qt::CaseInsensitive) && !name.endsWith(QLatin1String(".tar.gz"), Qt::CaseInsensitive);
    if ((archiveByName && !gz) || isArchiveMime(f.mime) || !mime.name().startsWith(QLatin1String("text/"))) {
        if (!gz && f.size >= 64) {
            const archive::Detection d = archive::detect(path, archive::DetectDepth::Quick);
            if (d.isArchive() && (archiveByName || d.disguise != archive::Disguise::None)) {
                l.archive = listArchive(path, kArchiveItems, opt.cancel);
                l.kind = l.archive.locked ? Kind::Locked : !l.archive.error.isEmpty() ? Kind::Unreadable : Kind::Archive;
                l.reason = l.archive.error;
                return l;
            }
        }
    }
    if (cancelled())
        return l;
    // a plain gzip file (load.rs:758-760)
    if (gz || f.mime == QLatin1String("application/gzip")) {
        if (auto g = inspectGzip(path)) {
            l.gzip = g;
            l.kind = Kind::Gzip;
            if (!g->head.isEmpty())
                if (auto d = decodeText(g->head)) {
                    l.text = d->text;
                    l.encoding = d->encoding;
                    l.lang = QFileInfo(g->name).suffix().toLower();
                    l.kind = Kind::Text;
                }
            return l;
        }
    }
    if (mime.name().startsWith(QLatin1String("image/"))) {
        const bool svg = f.mime == QLatin1String("image/svg+xml");
        QSize s;
        if (opt.imageProbe && f.size <= kMaxImageSource && opt.imageProbe(path, &s)) {
            l.imageFile = path;
            l.pixelSize = s;
            l.showsPixelSize = !svg && s.isValid(); // load.rs:573-583
            l.photo = photoInfo(path);
            l.kind = Kind::Image;
            return l;
        }
        // nothing Qt decodes: the desktop's thumbnail, as Arke asks Windows (load.rs:503-545)
    }
    if (f.mime == QLatin1String("application/pdf")) {
        l.kind = Kind::Pdf;
        if (!opt.probeMedia || opt.scratch.isEmpty())
            return l;
        const QString out = opt.scratch + QStringLiteral("/page.png");
        QFile::remove(out);
        l.pages = renderPdfPage(path, 0, opt.pdfTarget, out);
        if (l.pages > 0) {
            l.imageFile = out;
            if (opt.imageProbe) opt.imageProbe(out, &l.pixelSize);
        } else {
            // load.rs:789-796: without poppler or for a damaged / protected file
            l.kind = Kind::Unreadable;
            l.reason = canRenderPdf() ? label(QStringLiteral("preview.pdf_unreadable")) : QStringLiteral("没有安装 poppler (pdftoppm / pdfinfo), 无法预览 PDF");
        }
        return l;
    }
    const bool video = mime.name().startsWith(QLatin1String("video/"));
    const bool audio = mime.name().startsWith(QLatin1String("audio/"));
    if ((video || audio) && f.size > 0) { // load.rs:800-807
        l.kind = video ? Kind::Video : Kind::Audio;
        if (!opt.probeMedia)
            return l;
        l.media = mediaDetails(path);
        if (cancelled())
            return l;
        const QString cached = thumbnailFile(path, 512);
        if (!cached.isEmpty()) {
            l.imageFile = cached;
        } else if (!opt.scratch.isEmpty()) {
            l.imageFile = posterFrame(path, opt.scratch, audio, l.media ? l.media->durationMs : -1);
        }
        if (!l.imageFile.isEmpty() && opt.imageProbe)
            opt.imageProbe(l.imageFile, &l.pixelSize);
        return l;
    }
    if (isTextMime(mime) || mime.isDefault() || mime.name() == QLatin1String("application/octet-stream")) {
        loadText(l, path);
        if (l.kind == Kind::Text || l.kind == Kind::Markdown) {
            // load.rs:863-870: of a type nobody knows, all that was read has to look like text
            if (!isTextMime(mime)) {
                const bool plain = std::all_of(l.text.cbegin(), l.text.cend(), [](QChar c) {
                    return c.isPrint() || c == u'\n' || c == u'\r' || c == u'\t' || c == u'\f' || c.isSpace();
                });
                if (!plain) {
                    l.text.clear();
                    l.kind = Kind::Nothing;
                }
            }
            return l;
        }
    }
    // anything else: the desktop's thumbnail when one is cached (fonts, documents), else a large icon
    const QString cached = thumbnailFile(path, 512);
    if (!cached.isEmpty()) {
        l.imageFile = cached;
        if (opt.imageProbe)
            opt.imageProbe(cached, &l.pixelSize);
        l.kind = Kind::Image;
        return l;
    }
    l.kind = Kind::Nothing;
    return l;
}

// ==== labels ====================================================================================================

QString label(const QString &key)
{
    // zh-CN of crates/app/locales/browse.yml and menus.yml
    static const QHash<QString, QString> zh = {
        {"col.type", "类型"}, {"col.size", "大小"}, {"col.created", "创建日期"}, {"col.modified", "修改日期"},
        {"col.location", "位置"}, {"col.link_target", "链接目标"}, {"col.name", "名称"}, {"tag.list", "标签"},
        {"preview.dimensions", "尺寸"}, {"preview.duration", "时长"}, {"preview.bitrate", "比特率"},
        {"preview.frame_rate", "帧速率"}, {"preview.taken", "拍摄时间"}, {"preview.camera", "相机"},
        {"preview.lens", "镜头"}, {"preview.exposure", "曝光"}, {"preview.encoding", "编码"},
        {"preview.encoding_legacy", "系统默认（GBK 等）"}, {"preview.gzip_name", "内含文件"},
        {"preview.gzip_size", "原始大小"}, {"preview.pages", "页数"}, {"preview.sheets", "工作表"}, {"preview.slides", "幻灯片"}, {"preview.archive_partial", "（仅读取了开头部分）"},
        {"preview.pdf_unreadable", "无法预览此 PDF（可能受保护或已损坏）"}, {"props.calculating", "正在计算…"},
        {"sel.calculate", "计算"}, {"props.size_on_disk", "磁盘大小"}, {"props.accessed", "访问日期"},
        {"props.contains_label", "包含"}, {"props.taken", "拍摄日期"}, {"preview.total_size", "总大小"},
        {"preview.modified_range", "修改日期"}, {"preview.by_type", "类型"}, {"archive.disguise", "伪装"},
    };
    return zh.value(key, key);
}

QString detailIcon(const QString &key)
{
    // pane.rs:1997-2030, each Arke icon as the nearest HX-UI (lucide) one
    static const QHash<QString, QString> icons = {
        {"col.type", "file"}, {"tag.list", "tag"}, {"col.size", "hard-drive"}, {"col.created", "calendar"},
        {"col.modified", "clock"}, {"col.location", "folder"}, {"preview.dimensions", "expand"},
        {"preview.duration", "timer"}, {"preview.bitrate", "zap"}, {"preview.frame_rate", "film"},
        {"preview.taken", "image"}, {"preview.camera", "eye"}, {"preview.lens", "circle-dot"}, {"preview.exposure", "sun"},
        {"preview.encoding", "case-sensitive"}, {"preview.gzip_name", "package"}, {"preview.gzip_size", "layers"},
        {"preview.pages", "file-text"}, {"preview.sheets", "table"}, {"preview.slides", "monitor"}, {"archive.disguise", "shield"},
    };
    return icons.value(key);
}

QList<Row> detailRows(const Loaded &l, FolderTotal state, qint64 total)
{
    QList<Row> rows;
    auto add = [&](const QString &key, const QString &value) {
        if (!value.isEmpty())
            rows.append({key, label(key), value});
    };
    const Facts &f = l.facts;
    add(QStringLiteral("col.type"), typeLabel(f));
    // pane.rs:875-896 size_row
    if (!f.isDir) {
        add(QStringLiteral("col.size"), formatSize(f.size));
    } else {
        switch (state) {
        case FolderTotal::Known: add(QStringLiteral("col.size"), formatSize(total)); break;
        case FolderTotal::Ask: add(QStringLiteral("col.size"), label(QStringLiteral("sel.calculate"))); break;
        case FolderTotal::Calculating: add(QStringLiteral("col.size"), label(QStringLiteral("props.calculating"))); break;
        default:
            if (l.kind == Kind::Loading || l.kind == Kind::Folder)
                add(QStringLiteral("col.size"), label(QStringLiteral("props.calculating")));
        }
    }
    if (l.kind == Kind::Image && l.showsPixelSize && l.pixelSize.isValid()) {
        add(QStringLiteral("preview.dimensions"), QStringLiteral("%1 × %2").arg(l.pixelSize.width()).arg(l.pixelSize.height()));
        if (l.photo) {
            add(QStringLiteral("preview.taken"), l.photo->taken);
            add(QStringLiteral("preview.camera"), l.photo->camera);
            add(QStringLiteral("preview.lens"), l.photo->lens);
            add(QStringLiteral("preview.exposure"), l.photo->exposure);
        }
    }
    if (l.media) { // pane.rs:1964-1979 media_rows
        const MediaDetails &m = *l.media;
        if (m.width > 0 && m.height > 0)
            add(QStringLiteral("preview.dimensions"), QStringLiteral("%1 × %2").arg(m.width).arg(m.height));
        if (m.durationMs >= 0)
            add(QStringLiteral("preview.duration"), formatDuration(m.durationMs));
        if (m.bitrate > 0)
            add(QStringLiteral("preview.bitrate"), formatBitrate(m.bitrate));
        if (m.frameRate > 0)
            add(QStringLiteral("preview.frame_rate"), formatFrameRate(m.frameRate));
    }
    if (l.gzip) {
        add(QStringLiteral("preview.gzip_name"), l.gzip->name);
        if (l.gzip->size >= 0)
            add(QStringLiteral("preview.gzip_size"), formatSize(l.gzip->size));
    }
    if (l.kind == Kind::Text)
        add(QStringLiteral("preview.encoding"), encodingLabel(l.encoding));
    if (!l.archive.disguise.isEmpty())
        add(QStringLiteral("archive.disguise"), l.archive.disguise);
    add(QStringLiteral("col.created"), formatTimeLong(f.created));
    add(QStringLiteral("col.modified"), formatTimeLong(f.modified));
    if (l.kind == Kind::Pdf && l.pages > 0)
        add(QStringLiteral("preview.pages"), QLocale::system().toString(l.pages));
    if (l.kind == Kind::Workbook) // office.rs details
        add(QStringLiteral("preview.sheets"), QLocale::system().toString(int(l.workbook.names.size())));
    if (l.kind == Kind::Slides)
        add(QStringLiteral("preview.slides"), QLocale::system().toString(l.deck.count));
    rows.append({QStringLiteral("col.location"), label(QStringLiteral("col.location")), f.folder});
    return rows;
}

QString lookMeta(const Loaded &l, FolderTotal state, qint64 total)
{
    const Facts &f = l.facts;
    QStringList parts = {typeLabel(f)};
    if (l.kind == Kind::Folder) {
        parts << plural(l.folder.total, "%1 个项目", "%1 个项目");
        if (state == FolderTotal::Known)
            parts << formatSize(total);
    } else if (l.kind == Kind::Archive) {
        parts << archiveSummary(l.archive);
    } else if (!f.isDir) {
        parts << formatSize(f.size);
        if (l.media) {
            if (l.media->width > 0 && l.media->height > 0)
                parts << QStringLiteral("%1 × %2").arg(l.media->width).arg(l.media->height);
            if (l.media->durationMs >= 0)
                parts << formatDuration(l.media->durationMs);
        }
        if (l.kind == Kind::Image && l.showsPixelSize && l.pixelSize.isValid())
            parts << QStringLiteral("%1 × %2").arg(l.pixelSize.width()).arg(l.pixelSize.height());
        else if (l.kind == Kind::Pdf && l.pages > 0)
            parts << plural(l.pages, "%1 页", "%1 页");
        else if (l.kind == Kind::Slides)
            parts << plural(l.deck.count, "%1 张幻灯片", "%1 张幻灯片");
        else if (l.kind == Kind::Workbook)
            parts << plural(int(l.workbook.names.size()), "%1 个工作表", "%1 个工作表");
        else if (l.kind == Kind::Text)
            parts << encodingLabel(l.encoding);
    }
    if (f.modified.isValid())
        parts << formatTime(f.modified);
    return parts.join(QStringLiteral(" · "));
}

// ==== several items =============================================================================================

Summary summarize(const QStringList &paths)
{
    Summary s;
    s.count = int(paths.size());
    QHash<QString, int> byMime;
    QHash<QString, QString> labels;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            ++s.dirs;
            ++s.uncountedDirs;
        } else {
            ++s.files;
            s.size += fi.size();
        }
        const QDateTime m = fi.lastModified();
        if (m.isValid()) {
            if (!s.oldest.isValid() || m < s.oldest) s.oldest = m;
            if (!s.newest.isValid() || m > s.newest) s.newest = m;
        }
        const QMimeType t = fi.isDir() ? mimeDb().mimeTypeForName(QStringLiteral("inode/directory"))
                                       : mimeDb().mimeTypeForFile(fi, QMimeDatabase::MatchExtension);
        ++byMime[t.name()];
        labels.insert(t.name(), fi.isDir() ? QStringLiteral("文件夹") : t.comment());
    }
    QList<Summary::Kind> kinds;
    for (auto it = byMime.cbegin(); it != byMime.cend(); ++it)
        kinds.append({labels.value(it.key()), it.key(), it.value()});
    std::sort(kinds.begin(), kinds.end(), [](const Summary::Kind &a, const Summary::Kind &b) {
        return a.count != b.count ? a.count > b.count : a.label < b.label;
    });
    for (int i = kKindsShown; i < kinds.size(); ++i)
        s.otherKinds += kinds[i].count;
    if (kinds.size() > kKindsShown)
        kinds.resize(kKindsShown);
    s.kinds = kinds;
    return s;
}

QString modifiedRange(const Summary &s)
{
    if (!s.oldest.isValid())
        return {};
    const QString a = formatTime(s.oldest), b = formatTime(s.newest);
    return a == b ? a : QStringLiteral("%1 至 %2").arg(a, b);
}

// ==== space and checksum ========================================================================================

Category categoryOf(const QString &name)
{
    static const QStringList build = {"obj", "o", "pdb", "class", "jar", "rlib", "rmeta", "lib", "a", "pyc", "map", "lock",
                                      "ilk", "exp", "idb", "d", "gcno", "gcda", "wasm"};
    const QString ext = QFileInfo(name).suffix().toLower();
    if (build.contains(ext))
        return Category::Code;
    const QMimeType t = mimeDb().mimeTypeForFile(name, QMimeDatabase::MatchExtension);
    const QString n = t.name();
    if (t.isDefault())
        return Category::Other;
    if (n.startsWith(QLatin1String("video/"))) return Category::Video;
    if (n.startsWith(QLatin1String("image/"))) return Category::Images;
    if (n.startsWith(QLatin1String("audio/"))) return Category::Audio;
    if (isArchiveMime(n) || archive::guessFromName(name) != archive::Format::Unknown) return Category::Archives;
    if (isCodeMime(t)) return Category::Code;
    if (isDocumentMime(t)) return Category::Documents;
    return Category::Other;
}

QString categoryName(Category c)
{
    switch (c) {
    case Category::Code: return QStringLiteral("代码与构建");
    case Category::Video: return QStringLiteral("视频");
    case Category::Images: return QStringLiteral("图片");
    case Category::Documents: return QStringLiteral("文档");
    case Category::Audio: return QStringLiteral("音频");
    case Category::Archives: return QStringLiteral("压缩包");
    case Category::Other: return QStringLiteral("其他");
    }
    return {};
}

QList<QPair<QString, qint64>> Usage::largest(int n) const
{
    QList<QPair<QString, qint64>> all;
    for (const auto &c : children)
        if (c.second > 0)
            all.append(c);
    std::sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    if (all.size() > n)
        all.resize(n);
    return all;
}

Usage walk(const QStringList &paths, const std::atomic_bool &cancel, const std::function<void(const Usage &)> &report)
{
    Usage u;
    QElapsedTimer tick;
    tick.start();
    auto countFile = [&](const QString &p, qint64 size) {
        ++u.files;
        u.bytes += size;
        u.categories[int(categoryOf(p))] += size;
        struct stat st{};
        if (::lstat(QFile::encodeName(p).constData(), &st) == 0)
            u.onDisk += qint64(st.st_blocks) * 512;
    };
    for (const QString &root : paths) {
        const QFileInfo rfi(root);
        if (!rfi.isDir() || rfi.isSymLink()) {
            if (rfi.exists())
                countFile(root, rfi.size());
            continue;
        }
        // each item directly inside, for "where the space goes"
        const QFileInfoList top = QDir(root).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        if (!QDir(root).isReadable())
            u.partial = true;
        for (const QFileInfo &fi : top) {
            if (cancel.load()) {
                u.partial = true;
                return u;
            }
            if (fi.isDir() && !fi.isSymLink()) {
                ++u.folders;
                const qint64 before = u.bytes;
                QDirIterator it(fi.absoluteFilePath(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                                QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    if (cancel.load()) {
                        u.partial = true;
                        return u;
                    }
                    const QFileInfo e = it.nextFileInfo();
                    if (e.isDir() && !e.isSymLink()) {
                        ++u.folders;
                        if (!e.isReadable())
                            u.partial = true;
                    } else {
                        countFile(e.absoluteFilePath(), e.isSymLink() ? 0 : e.size());
                    }
                    if (report && tick.elapsed() >= 100) {
                        report(u);
                        tick.restart();
                    }
                }
                u.children.append({fi.fileName(), u.bytes - before});
            } else {
                countFile(fi.absoluteFilePath(), fi.isSymLink() ? 0 : fi.size());
                u.children.append({fi.fileName(), fi.isSymLink() ? 0 : fi.size()});
            }
        }
    }
    return u;
}

std::optional<QString> sha256(const QString &path, const std::atomic_bool &cancel, const std::function<void(int)> &percent,
                              QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return std::nullopt;
    }
    const qint64 total = f.size();
    QCryptographicHash h(QCryptographicHash::Sha256);
    QByteArray buf(1 << 20, Qt::Uninitialized); // hash.rs:14 HASH_BUFFER
    qint64 done = 0;
    int last = -1;
    for (;;) {
        if (cancel.load())
            return std::nullopt;
        const qint64 n = f.read(buf.data(), buf.size());
        if (n < 0) {
            if (error)
                *error = f.errorString();
            return std::nullopt;
        }
        if (n == 0)
            break;
        h.addData(QByteArrayView(buf.constData(), n));
        done += n;
        // hash.rs: climbs and stays below 100 until done
        const int p = total > 0 ? int(std::min<qint64>(99, done * 100 / total)) : 0;
        if (p != last && percent) {
            percent(p);
            last = p;
        }
    }
    return QString::fromLatin1(h.result().toHex());
}

bool setReadOnly(const QStringList &paths, bool on, bool inside, QString *error)
{
    auto apply = [&](const QString &p) -> bool {
        struct stat st{};
        const QByteArray name = QFile::encodeName(p);
        if (::stat(name.constData(), &st) != 0) {
            if (error)
                *error = QString::fromLocal8Bit(strerror(errno));
            return false;
        }
        const mode_t mode = st.st_mode & 07777;
        const mode_t next = on ? (mode & ~mode_t(0222)) : (mode | 0200);
        if (next != mode && ::chmod(name.constData(), next) != 0) {
            if (error)
                *error = QString::fromLocal8Bit(strerror(errno));
            return false;
        }
        return true;
    };
    for (const QString &p : paths) {
        if (!apply(p))
            return false;
        if (inside && QFileInfo(p).isDir()) {
            QDirIterator it(p, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString c = it.next();
                if (!QFileInfo(c).isSymLink() && !apply(c))
                    return false;
            }
        }
    }
    return true;
}

} // namespace erabu::preview
