#include "LookMath.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace erabu {

namespace {

// theme.rs Palette (the fields Erabu draws with), theme.rs:858-999
struct Palette
{
    QRgb ground, surface, overlay, ink, signal, danger, dangerSurface, onSignal, veil;
    double muted, subtle, disabled, line, lineStrong, wash, washStrong, signalWash, selected;
    double shadeSelection; // DarkShade::selection (theme.rs:1033-1049), 0.10 in the light theme (selection(): 1679-1688)
};

constexpr Palette kLight{0xf3f3f3, 0xfbfbfb, 0xffffff, 0x1b1b1b, 0xc2410c, 0xc4314b, 0xfde7e9, 0xffffff, 0x141414,
                         0.78, 0.63, 0.36, 0.10, 0.22, 0.045, 0.08, 0.12, 0.12, 0.10};
constexpr Palette kDark{0x101012, 0x18191b, 0x222326, 0xcdd0d5, 0xfb923c, 0xf07a8c, 0x331e20, 0x1a0f0a, 0x000000,
                        0.77, 0.58, 0.34, 0.08, 0.16, 0.045, 0.08, 0.10, 0.20, 0.11};
constexpr Palette kGray{0x1c1c1c, 0x272727, 0x353535, 0xf3f3f3, 0xfb923c, 0xf07a8c, 0x442726, 0x1a0f0a, 0x000000,
                        0.70, 0.52, 0.32, 0.09, 0.20, 0.05, 0.09, 0.15, 0.20, 0.13};
constexpr Palette kPure{0x000000, 0x000000, 0x1a1b1e, 0xcdd0d5, 0xfb923c, 0xf07a8c, 0x331e20, 0x1a0f0a, 0x000000,
                        0.77, 0.58, 0.34, 0.13, 0.21, 0.07, 0.11, 0.14, 0.25, 0.15};

// ARKE_ACCENT (theme.rs:1151): the default accent as the light theme shows it, what "accent" tint follows by default
constexpr QRgb kArkeAccent = 0xc2410c;
constexpr double kAccentContrast = 4.5;   // ACCENT_CONTRAST
constexpr double kAccentDarkMaxL = 0.75;  // ACCENT_DARK_MAX_L
constexpr double kTintChroma = 0.035;     // TINT_CHROMA
constexpr double kPaperTintChroma = 0.016; // PAPER_TINT_CHROMA
constexpr double kHereLiftDark = 0.07;    // HERE_LIFT_DARK
constexpr double kRaisedLift = 0.05;      // RAISED_LIFT

const Palette &paletteOf(const QString &style)
{
    if (style == QLatin1String("light"))
        return kLight;
    if (style == QLatin1String("gray"))
        return kGray;
    if (style == QLatin1String("pure"))
        return kPure;
    return kDark;
}

QColor rgb(QRgb v) { return QColor::fromRgb(v | 0xff000000u); }

QColor alpha(const QColor &c, double a)
{
    QColor o = c;
    o.setAlphaF(static_cast<float>(a));
    return o;
}

// mix (theme.rs:1578-1585): opaque
QColor mix(const QColor &base, const QColor &other, double t)
{
    return QColor::fromRgbF(static_cast<float>(base.redF() + (other.redF() - base.redF()) * t),
                            static_cast<float>(base.greenF() + (other.greenF() - base.greenF()) * t),
                            static_cast<float>(base.blueF() + (other.blueF() - base.blueF()) * t), 1.f);
}

std::array<double, 3> oklchLinear(double l, double c, double h)
{
    const double rad = h * M_PI / 180.0;
    const double a = c * std::cos(rad), b = c * std::sin(rad);
    const double l_ = l + 0.39633778 * a + 0.21580376 * b;
    const double m_ = l - 0.105561346 * a - 0.06385417 * b;
    const double s_ = l - 0.08948418 * a - 1.2914855 * b;
    const double l3 = l_ * l_ * l_, m3 = m_ * m_ * m_, s3 = s_ * s_ * s_;
    return {4.0767417 * l3 - 3.3077116 * m3 + 0.23096994 * s3, -1.268438 * l3 + 2.6097574 * m3 - 0.34131938 * s3,
            -0.0041960863 * l3 - 0.7034186 * m3 + 1.7076147 * s3};
}

} // namespace

LookMath::Oklch LookMath::toOklch(const QColor &color)
{
    const auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    const double r = lin(color.redF()), g = lin(color.greenF()), b = lin(color.blueF());
    const double l_ = std::cbrt(0.41222146 * r + 0.53633255 * g + 0.051445995 * b);
    const double m_ = std::cbrt(0.2119035 * r + 0.6806995 * g + 0.10739696 * b);
    const double s_ = std::cbrt(0.08830246 * r + 0.28171885 * g + 0.6299787 * b);
    const double l = 0.21045426 * l_ + 0.7936178 * m_ - 0.004072047 * s_;
    const double a = 1.9779985 * l_ - 2.4285922 * m_ + 0.4505937 * s_;
    const double bb = 0.025904037 * l_ + 0.78277177 * m_ - 0.80867577 * s_;
    double h = std::atan2(bb, a) * 180.0 / M_PI;
    h = std::fmod(h, 360.0);
    if (h < 0)
        h += 360.0;
    return {l, std::hypot(a, bb), h};
}

QColor LookMath::oklch(double l, double c, double h)
{
    const auto lin = oklchLinear(l, c, h);
    const auto gamma = [](double x) {
        x = std::clamp(x, 0.0, 1.0);
        return x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
    };
    return QColor::fromRgbF(static_cast<float>(gamma(lin[0])), static_cast<float>(gamma(lin[1])),
                            static_cast<float>(gamma(lin[2])), 1.f);
}

QColor LookMath::inGamut(double l, double c, double h)
{
    double chroma = c;
    for (int i = 0; i < 40; ++i) {
        const auto lin = oklchLinear(l, chroma, h);
        if (std::all_of(lin.begin(), lin.end(), [](double v) { return v >= -0.0005 && v <= 1.0005; }))
            break;
        chroma *= 0.92;
    }
    return oklch(l, chroma, h);
}

double LookMath::luminance(const QColor &c)
{
    const auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

double LookMath::contrast(const QColor &fg, const QColor &bg)
{
    QColor solid = fg;
    solid.setAlphaF(1.f);
    const QColor over = mix(bg, solid, fg.alphaF());
    const double a = luminance(over), b = luminance(bg);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

QVariantMap LookMath::palette(const QString &style)
{
    const Palette &p = paletteOf(style);
    return {{QStringLiteral("ground"), rgb(p.ground)},   {QStringLiteral("surface"), rgb(p.surface)},
            {QStringLiteral("overlay"), rgb(p.overlay)}, {QStringLiteral("ink"), rgb(p.ink)},
            {QStringLiteral("signal"), rgb(p.signal)},   {QStringLiteral("onSignal"), rgb(p.onSignal)},
            {QStringLiteral("danger"), rgb(p.danger)}};
}

std::pair<QColor, QColor> LookMath::accentFor(const QColor &color, const QString &style)
{
    const Palette &p = paletteOf(style);
    const Oklch o = toOklch(color);
    const QColor surface = rgb(p.surface), ground = rgb(p.ground);
    const bool darkTheme = luminance(surface) < 0.2;
    const QColor white = rgb(0xffffff);
    const QColor deep = inGamut(0.17, 0.02, o.h);
    const auto clearEnough = [&](const QColor &candidate) {
        return contrast(candidate, surface) >= kAccentContrast && contrast(candidate, ground) >= kAccentContrast
            && std::max(contrast(white, candidate), contrast(deep, candidate)) >= kAccentContrast;
    };
    QColor signal = color;
    signal.setAlphaF(1.f);
    const bool tooBright = darkTheme && o.l > kAccentDarkMaxL;
    if (tooBright || !clearEnough(signal)) {
        double lightness = tooBright ? kAccentDarkMaxL : std::clamp(o.l, 0.06, 0.97);
        const double step = darkTheme ? 0.005 : -0.005;
        for (;;) {
            signal = inGamut(lightness, o.c, o.h);
            if (clearEnough(signal) || lightness < 0.05 || lightness > 0.98)
                break;
            lightness += step;
        }
    }
    const QColor on = contrast(white, signal) >= contrast(deep, signal) ? white : deep;
    return {signal, on};
}

double LookMath::washStrength(const QColor &signal, const QString &style, double arke)
{
    const Palette &p = paletteOf(style);
    const QColor surface = rgb(p.surface);
    const double target = contrast(mix(surface, rgb(p.signal), arke), surface);
    double low = arke * 0.5, high = arke * 2.0;
    for (int i = 0; i < 16; ++i) {
        const double mid = (low + high) / 2.0;
        if (contrast(mix(surface, signal, mid), surface) < target)
            low = mid;
        else
            high = mid;
    }
    return high;
}

QColor LookMath::tintLike(const QColor &color, const QColor &base, double maxChroma)
{
    const Oklch c = toOklch(color);
    const Oklch b = toOklch(base);
    return inGamut(b.l, std::min(c.c, maxChroma), c.h);
}

QString LookMath::parseHex(const QString &text)
{
    QString digits = text.trimmed();
    while (digits.startsWith(u'#'))
        digits.remove(0, 1);
    static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]+$"));
    if (!hex.match(digits).hasMatch())
        return {};
    if (digits.size() == 3)
        digits = QString(digits[0]) + digits[0] + digits[1] + digits[1] + digits[2] + digits[2];
    if (digits.size() != 6)
        return {};
    return u'#' + digits.toLower();
}

QVariantMap LookMath::resolve(bool dark, const QString &darkStyleIn, const QString &accentIn, const QString &tintIn)
{
    const QString darkStyle = darkStyleIn == QLatin1String("gray") || darkStyleIn == QLatin1String("pure") ? darkStyleIn
                                                                                                          : QStringLiteral("black");
    const QString style = dark ? darkStyle : QStringLiteral("light");
    const Palette &p = paletteOf(style);
    const bool pure = dark && darkStyle == QLatin1String("pure");

    // the accent (look.rs chosen_accent; "windows" has no Linux source and reads as Arke's)
    const QString accentHex = parseHex(accentIn);
    QColor signal = rgb(p.signal), onSignal = rgb(p.onSignal);
    double signalWash = p.signalWash, selected = p.selected;
    if (!accentHex.isEmpty()) {
        const auto [s, on] = accentFor(QColor(accentHex), style);
        signal = s;
        onSignal = on;
        signalWash = washStrength(s, style, p.signalWash);
        selected = washStrength(s, style, p.selected);
    }

    // the tint (look.rs apply_theme: none / paper / white untinted, accent follows the accent or Arke orange)
    const QString tint = tintIn.trimmed().toLower();
    QColor tintColor;
    if (tint == QLatin1String("accent"))
        tintColor = QColor(accentHex.isEmpty() ? QStringLiteral("#c2410c") : accentHex);
    else if (const QString h = parseHex(tint); !h.isEmpty())
        tintColor = QColor(h);
    if (pure) // pure black is never tinted (set_tint: dark filtered)
        tintColor = QColor();
    const bool framePaper = tint == QLatin1String("paper") || pure; // frame_is_paper
    const bool whitePaper = !dark && tint == QLatin1String("white"); // white_paper

    const QColor ink = rgb(p.ink);
    const QColor ground = tintColor.isValid() ? tintLike(tintColor, rgb(p.ground), kTintChroma) : rgb(p.ground);
    const QColor surface = tintColor.isValid() ? tintLike(tintColor, rgb(p.surface), kPaperTintChroma) : rgb(p.surface);
    const QColor overlay = dark && tintColor.isValid() ? tintLike(tintColor, rgb(p.overlay), kTintChroma) : rgb(p.overlay);
    // Linux has no Mica: paper() is the surface (or opaque white), frame() the ground (frame_tint is 0)
    const QColor paper = whitePaper ? rgb(0xffffff) : surface;
    const QColor frame = framePaper ? paper : ground;
    const QColor selection = alpha(ink, dark ? p.shadeSelection : 0.10);
    const QColor line = alpha(ink, p.line);
    QColor hereFill = framePaper ? selection : (dark ? mix(paper, ink, kHereLiftDark) : paper);
    const QColor danger = rgb(p.danger);
    const QColor white = rgb(0xffffff), veil = rgb(p.veil);

    return {
        {QStringLiteral("dark"), dark},
        {QStringLiteral("style"), style},
        {QStringLiteral("frame"), frame},
        {QStringLiteral("frameSolid"), frame},
        {QStringLiteral("framePaper"), framePaper},
        {QStringLiteral("paper"), paper},
        {QStringLiteral("surface"), surface},
        {QStringLiteral("overlay"), overlay},
        {QStringLiteral("ground"), rgb(p.ground)},
        {QStringLiteral("stage"), rgb(p.ground)},
        {QStringLiteral("hereFill"), hereFill},
        {QStringLiteral("hereLine"), dark ? alpha(ink, 0.12) : line},
        {QStringLiteral("card"), alpha(white, dark ? 0.045 : 0.8)},
        {QStringLiteral("tray"), alpha(white, dark ? 0.025 : 0.4)},
        {QStringLiteral("fade"), alpha(surface, 0.62)},
        {QStringLiteral("veil"), alpha(veil, 0.32)},
        {QStringLiteral("scrim"), alpha(veil, 0.20)},
        {QStringLiteral("scrimStrong"), alpha(veil, dark ? 0.55 : 0.40)},
        {QStringLiteral("text"), ink},
        {QStringLiteral("textMuted"), alpha(ink, p.muted)},
        {QStringLiteral("textSubtle"), alpha(ink, p.subtle)},
        {QStringLiteral("textSubtleRaised"), alpha(ink, p.subtle + kRaisedLift)},
        {QStringLiteral("textDisabled"), alpha(ink, p.disabled)},
        {QStringLiteral("line"), line},
        {QStringLiteral("lineStrong"), alpha(ink, p.lineStrong)},
        {QStringLiteral("wash"), alpha(ink, p.wash)},
        {QStringLiteral("washStrong"), alpha(ink, p.washStrong)},
        {QStringLiteral("selection"), selection},
        {QStringLiteral("signal"), signal},
        {QStringLiteral("onSignal"), onSignal},
        {QStringLiteral("signalWash"), alpha(signal, signalWash)},
        {QStringLiteral("listSelection"), alpha(signal, selected)},
        {QStringLiteral("listSelectionBlurred"), alpha(ink, p.washStrong)},
        {QStringLiteral("signalLine"), alpha(signal, 0.55)},
        {QStringLiteral("signalTint"), alpha(signal, dark ? 0.10 : 0.07)},
        {QStringLiteral("activePaperTint"), alpha(signal, dark ? 0.05 : 0.035)},
        {QStringLiteral("textSelection"), alpha(signal, 0.28)},
        {QStringLiteral("foundWash"), alpha(signal, 0.24)},
        {QStringLiteral("danger"), danger},
        {QStringLiteral("dangerSurface"), rgb(p.dangerSurface)},
        {QStringLiteral("dangerWash"), alpha(danger, dark ? 0.12 : 0.07)},
        {QStringLiteral("dangerWashStrong"), alpha(danger, dark ? 0.30 : 0.18)},
        {QStringLiteral("dangerLine"), alpha(danger, 0.6)},
    };
}

QColor LookMath::accentPreview(const QString &color, bool dark, const QString &darkStyle)
{
    const QString h = parseHex(color);
    const QString style = dark ? (darkStyle == QLatin1String("gray") || darkStyle == QLatin1String("pure") ? darkStyle
                                                                                                           : QStringLiteral("black"))
                               : QStringLiteral("light");
    if (h.isEmpty())
        return rgb(paletteOf(style).signal);
    return accentFor(QColor(h), style).first;
}

QString LookMath::accentFromHue(double hue)
{
    return inGamut(0.62, 0.16, hue).name(QColor::HexRgb);
}

QVariantMap LookMath::modePreview(const QString &style, const QString &darkStyleInUse, const QString &accent,
                                  const QString &tint)
{
    const bool dark = style != QLatin1String("light");
    const bool inUse = !dark || style == darkStyleInUse;
    // another dark tile shows its plain palette with the accent: the tint is worked out for the style in use only
    const QVariantMap r = resolve(dark, dark ? style : darkStyleInUse, accent, inUse ? tint : QStringLiteral("none"));
    const Palette &p = paletteOf(style);
    return {{QStringLiteral("frame"), r.value(QStringLiteral("frame"))},
            {QStringLiteral("paper"), r.value(QStringLiteral("paper"))},
            {QStringLiteral("ink"), alpha(rgb(p.ink), p.muted)},
            {QStringLiteral("inkFaint"), alpha(rgb(p.ink), p.disabled)},
            // the stored accent is worked out against the dark style in use (ACCENT[slot * 2])
            {QStringLiteral("accent"), resolve(dark, darkStyleInUse, accent, QStringLiteral("none")).value(QStringLiteral("signal"))}};
}

} // namespace erabu
