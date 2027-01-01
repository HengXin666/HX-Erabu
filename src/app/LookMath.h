// The colour arithmetic of Arke's design tokens (crates/ui/src/theme.rs), for qml/Look.qml: the four palettes (LIGHT,
// DARK, GRAY, PURE: theme.rs:895-999), OKLCH (to_oklch / oklch / in_gamut: theme.rs:2557-2621), a chosen accent made
// legible in the theme (accent_for: theme.rs:1169-1204) with the wash as strong as Arke orange's (wash_strength:
// theme.rs:1215-1228), and the background tint (tint_like: theme.rs:1453-1458). Look.qml only binds what resolve()
// returns; every number lives here, so it is unit tested (src/app/tests/tst_look.cpp) and QML stays layout only.
#pragma once

#include <QColor>
#include <QObject>
#include <QVariantMap>
#include <qqmlintegration.h>

namespace erabu {

class LookMath : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;

    struct Oklch
    {
        double l, c, h;
    };
    static Oklch toOklch(const QColor &c);
    static QColor oklch(double l, double c, double h);
    // the displayable colour at this lightness and hue, chroma lowered until it is in gamut (theme.rs:2592-2602)
    static QColor inGamut(double l, double c, double h);
    static double luminance(const QColor &c);
    // WCAG contrast; a translucent fg is composited onto bg first (theme.rs:1248-1252)
    static double contrast(const QColor &fg, const QColor &bg);

    // the palette of a theme: "light", or the dark style "black" | "gray" | "pure" (theme.rs:1002-1022)
    static QVariantMap palette(const QString &style);
    // a user's colour as this palette's signal and the ink on it (accent_for)
    static std::pair<QColor, QColor> accentFor(const QColor &color, const QString &style);
    static double washStrength(const QColor &signal, const QString &style, double arkeStrength);
    // lightness of base, hue of color, chroma at most maxChroma (tint_like)
    static QColor tintLike(const QColor &color, const QColor &base, double maxChroma);

    // every semantic colour of theme.rs for these settings (the shape look.rs apply_theme gives the theme):
    // dark: the dark theme shows; darkStyle: black | gray | pure; accent: "arke" | "#rrggbb"; tint: "none" | "accent" |
    // "paper" | "white" | "#rrggbb". Keys are the names of theme.rs's functions in camelCase (frame, paper, text,
    // textMuted, line, wash, signal, signalWash, listSelection, ...)
    Q_INVOKABLE static QVariantMap resolve(bool dark, const QString &darkStyle, const QString &accent, const QString &tint);
    // a preset's or a typed colour as the swatch shows it in this theme (accent_preview, theme.rs:1154-1156)
    Q_INVOKABLE static QColor accentPreview(const QString &color, bool dark, const QString &darkStyle);
    // a cell of the hue strip (accent_from_hue, theme.rs:1112-1114)
    Q_INVOKABLE static QString accentFromHue(double hue);
    // "#rrggbb", "rrggbb" or "#rgb", any case, as Accent::parse_hex (crates/app/src/settings.rs); "" when it is not one
    Q_INVOKABLE static QString parseHex(const QString &text);
    // the mini window of a Theme tile (mode_preview, theme.rs:1417-1440): frame, paper, ink, inkFaint, accent
    Q_INVOKABLE static QVariantMap modePreview(const QString &style, const QString &darkStyleInUse, const QString &accent,
                                               const QString &tint);
};

} // namespace erabu
