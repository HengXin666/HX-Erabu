// Look: the one configurable theme object of HX-Erabu. Every colour, length, radius and font size a component draws
// with comes from here, as Arke's components take theirs from crates/ui/src/theme.rs only ("Lengths always come from
// the scales", theme.rs:11-13). Change the look in this file, or set its inputs (the "inputs" block) at run time:
// Settings › Appearance binds them to the user's settings, a test or a preview can set them by hand.
//
// Usage in any component (import HxErabu):
//     color: Look.paper; radius: Look.r8; height: Look.hRow; font.pixelSize: Look.fs14; anchors.margins: Look.s12
//     Text { color: Look.textMuted; font: Look.font(Look.fs12) }
// HX-UI components (Button, TextField, Menu ...) keep reading HX-UI's Theme; Look hands Theme the mode, the accent as
// its brand colour and the chosen font, so they follow the same settings.
//
// The arithmetic (palettes, OKLCH, legible accents, tints) is C++ (LookMath, src/app/LookMath.cpp), unit tested;
// this file only names the results and the scales.
pragma Singleton
import QtQuick
import HxUi

QtObject {
    id: look

    // ---- inputs: Settings › Appearance (crates/app/src/settings.rs Settings, applied as workspace/look.rs:23-92) ----
    property string themeMode: "system"   // system | light | dark (ThemeMode, settings.rs:293-300)
    property bool systemDark: Qt.styleHints.colorScheme === Qt.ColorScheme.Dark // the desktop's; Main sets Picker.systemDark
    property string darkStyle: "black"     // black | gray | pure (DarkShade, settings.rs:400-406)
    property string accent: "arke"         // arke | #rrggbb (Accent, settings.rs:304-350)
    property string tint: "none"           // none | accent | paper | white | #rrggbb (Tint, settings.rs:360-396)
    property string density: "standard"    // compact | standard | comfortable (Density, theme.rs:459-467)
    property int uiScale: 100               // 80 90 100 110 125 150 (SCALES, theme.rs:196)
    property int textSize: 0                // 0 follows the system; else 90 .. 200 (TEXT_SIZES, theme.rs:234-260)
    property int systemTextSize: 100
    property string fontFamily: ""          // "" = the desktop's font (set_font, theme.rs:85-97)
    property int fontWeight: 400            // 100 .. 600 (TEXT_WEIGHT_MAX, theme.rs:128-141)
    property string backdrop: ""            // background image under the list (set_backdrop, theme.rs:168-186)
    property int backdropOpacity: 20        // percent, 5 .. 100 (look.rs:81-86)

    // ---- resolved mode ----
    readonly property bool dark: themeMode === "dark" || (themeMode === "system" && systemDark)
    readonly property var c: LookMath.resolve(dark, darkStyle, accent, tint)

    // ---- colours (theme.rs semantic layer, same names) ----
    readonly property color frame: c.frame           // sidebar and top bar
    readonly property color paper: c.paper           // the file list, preview, pages (Home, Settings)
    readonly property color surface: c.surface
    readonly property color overlay: c.overlay       // menus, dialogs, the palette
    readonly property color stage: c.stage
    readonly property color hereFill: c.hereFill     // the raised, current item in the sidebar and its bottom row
    readonly property color hereLine: c.hereLine
    readonly property color card: c.card
    readonly property color tray: c.tray
    readonly property color fade: c.fade
    readonly property color veil: c.veil             // dialog backdrop
    readonly property color scrim: c.scrim           // Ctrl+T / Ctrl+Shift+P backdrop
    readonly property color scrimStrong: c.scrimStrong
    readonly property color text: c.text
    readonly property color textMuted: c.textMuted
    readonly property color textSubtle: c.textSubtle
    readonly property color textSubtleRaised: c.textSubtleRaised
    readonly property color textDisabled: c.textDisabled
    readonly property color line: c.line
    readonly property color lineStrong: c.lineStrong
    readonly property color wash: c.wash             // hover
    readonly property color washStrong: c.washStrong // pressed, unfocused selection
    readonly property color selection: c.selection   // selected rows of navigation lists (sidebar, settings pages)
    readonly property color signal: c.signal         // the accent
    readonly property color onSignal: c.onSignal
    readonly property color signalWash: c.signalWash
    readonly property color signalLine: c.signalLine
    readonly property color signalTint: c.signalTint
    readonly property color activePaperTint: c.activePaperTint
    readonly property color listSelection: c.listSelection        // selected files while the list has the keyboard
    readonly property color listSelectionBlurred: c.listSelectionBlurred
    readonly property color textSelection: c.textSelection
    readonly property color foundWash: c.foundWash
    readonly property color danger: c.danger
    readonly property color dangerSurface: c.dangerSurface
    readonly property color dangerWash: c.dangerWash
    readonly property color dangerWashStrong: c.dangerWashStrong
    readonly property color dangerLine: c.dangerLine

    // ---- scale (theme.rs:193-301): a length at 100 %, at the interface scale; font sizes also at the text size ----
    readonly property real scale: Math.max(80, Math.min(150, uiScale)) / 100
    readonly property int textPct: textSize > 0 ? Math.min(225, textSize) : systemTextSize
    readonly property real textGrowth: Math.max(1, textPct / 100)
    function px(base) { return Math.round(base * scale); }
    function fontPx(base) { return Math.round(base * scale * textPct / 100); }
    // a box of `lines` lines of `size` text grows with larger text (height_for_text, theme.rs:294-296)
    function heightForText(base, lines, size) { return Math.round(((textGrowth - 1) * lines * size * lhTight + base) * scale); }
    function widthForText(base) { return Math.round(base * textGrowth * scale); }
    readonly property real lhTight: 1.35 // LH_TIGHT, theme.rs:727
    // by_room (theme.rs:485-496): compact, standard, comfortable
    readonly property int room: density === "compact" ? 0 : density === "comfortable" ? 2 : 1
    function byRoom(compact, standard, comfortable) { return px(room === 0 ? compact : room === 2 ? comfortable : standard); }

    // ---- type (theme.rs:340-371) and its roles (theme.rs:775-844) ----
    readonly property int fs11: fontPx(11)
    readonly property int fs12: fontPx(12) // secondary text: dates, sizes, captions
    readonly property int fs13: fontPx(13) // dense body: card headings
    readonly property int fs14: fontPx(14) // body: list names, menu rows, settings rows
    readonly property int fs15: fontPx(15) // a dialog's title, a page's section headings
    readonly property int fs20: fontPx(20) // a window's title
    readonly property int fs24: fontPx(24) // page titles (Home, Settings)
    readonly property int fs30: fontPx(30)
    readonly property string fontSans: fontFamily !== "" ? fontFamily : Qt.application.font.family
    readonly property string fontMono: Theme.fontMono
    readonly property int weightText: Math.max(100, Math.min(600, fontWeight))
    readonly property int weightStrong: Font.DemiBold // FW_STRONG
    function font(size, strong) { return Qt.font({ family: fontSans, pixelSize: size, weight: strong ? weightStrong : weightText }); }

    // ---- spacing (theme.rs:374-385) ----
    readonly property int s2: px(2)
    readonly property int s4: px(4)
    readonly property int s6: px(6)
    readonly property int s8: px(8)
    readonly property int s12: px(12)
    readonly property int s16: px(16)
    readonly property int s20: px(20)
    readonly property int s24: px(24)
    readonly property int s32: px(32)

    // ---- heights (theme.rs:387-406) ----
    readonly property int hRow: density === "compact" ? heightForText(21, 1, 14) : density === "comfortable" ? heightForText(40, 1, 14) : heightForText(32, 1, 14)
    readonly property int hRowTight: heightForText(28, 1, 14)
    readonly property int hRowSide: heightForText(room === 0 ? 24 : 32, 1, 14) // sidebar rows and its bottom row's buttons
    readonly property int sideRuleH: byRoom(5, 9, 13)
    readonly property int hCtl: heightForText(32, 1, 14)
    readonly property int hCtlMd: heightForText(30, 1, 14)
    readonly property int hCtlSm: heightForText(26, 1, 14)
    readonly property int hCtlXs: heightForText(24, 1, 14)
    readonly property int hBar: heightForText(48, 1, 14)
    readonly property int hCtx: heightForText(44, 1, 14)
    readonly property int hHeader: heightForText(30, 1, 14)

    // ---- radii (theme.rs:715-723) and the density's (theme.rs:501-535) ----
    readonly property int r4: px(4)   // controls up to 24 px, badges, keycaps
    readonly property int r8: px(8)   // buttons, text boxes, rows, menu rows, cards
    readonly property int r12: px(12) // menus, dialogs, flyouts, the palette
    readonly property int rFull: 999
    readonly property int paperGap: byRoom(2, 4, 8)
    readonly property int rPaper: byRoom(6, 8, 12)
    readonly property int listInset: byRoom(12, 16, 20)
    readonly property int rowWashInset: byRoom(1, 2, 2)
    readonly property int rRow: byRoom(6, 8, 8)

    // ---- icons and surfaces (theme.rs:700-770) ----
    readonly property int iconSm: px(12)
    readonly property int icon: px(16)
    readonly property int iconLg: px(20)
    readonly property int iconEmpty: px(32)
    readonly property int iconHero: px(96)
    readonly property int dialogW: widthForText(420)
    readonly property int dialogWWide: widthForText(520)
    readonly property int dialogPad: s20
    readonly property int dialogGap: s12
    readonly property int menuMinW: widthForText(240)
    readonly property int menuInset: s4
    readonly property int tooltipMaxW: widthForText(360)

    // ---- motion: HX-UI's (reduced motion honoured) ----
    readonly property int durFast: Theme.durFast
    readonly property int durBase: Theme.durBase

    // ---- HX-UI follows: mode, accent as brand, font ----
    property list<QtObject> _follow: [
        Binding { target: Theme; property: "mode"; value: look.dark ? "dark" : "light" },
        Binding { target: Theme; property: "brandOverride"; value: look.signal },
        Binding { target: Theme; property: "fontSans"; value: look.fontSans; when: look.fontFamily !== "" }
    ]
}
