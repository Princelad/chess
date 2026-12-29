#pragma once

// 14.1 Design tokens — the single source every screen and widget paints from.
//
// The 14.5 visual refresh retunes values HERE, not at the ~300 former
// call sites: the chrome goes rounded (pill buttons, rounded panels,
// underlined text fields) and the text family steps up so the panel
// contrast floor rises with the restyle (test-pinned).

#include <SFML/Graphics/Color.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace chess::client::ui {

// ---------------------------------------------------------------------------
// Color helper primitives (pure, testable)
// ---------------------------------------------------------------------------

constexpr std::uint8_t clampByte(int v)
{
    return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
}

// Linear interpolation between two colors. Alpha is weighted by `t` too, so
// callers can fade translucency the same way as RGB.
constexpr sf::Color mix(sf::Color a, sf::Color b, float t)
{
    t = std::clamp(t, 0.f, 1.f);
    auto chan = [&](std::uint8_t x, std::uint8_t y) {
        return clampByte(static_cast<int>(x + (static_cast<float>(y) - static_cast<float>(x)) * t));
    };
    return { chan(a.r, b.r), chan(a.g, b.g), chan(a.b, b.b), chan(a.a, b.a) };
}

// Scale toward white (amount > 0) or black (amount < 0); amount is a 0..1
// fraction of the remaining headroom. Opaque colors stay opaque.
constexpr sf::Color shade(sf::Color c, float amount)
{
    const sf::Color white{ 255, 255, 255, c.a };
    const sf::Color black{ 0, 0, 0, c.a };
    return amount >= 0.f ? mix(c, white, amount) : mix(c, black, -amount);
}

// Perceptual-ish grayscale proxy [0..1] (same coefficients as the old
// labelColorFor brightness check in themes.h).
constexpr float relativeLuminance(sf::Color c)
{
    return (static_cast<float>(c.r) * 0.299f +
            static_cast<float>(c.g) * 0.587f +
            static_cast<float>(c.b) * 0.114f) /
           255.f;
}

// WCAG contrast ratio between two colors [1..21]. Uses the flat luminance
// proxy above (good enough for our light/dark pairing checks, far cheaper
// than the full sRGB pipeline).
constexpr float contrastRatio(sf::Color a, sf::Color b)
{
    const float la = relativeLuminance(a) + 0.05f;
    const float lb = relativeLuminance(b) + 0.05f;
    const float ratio = la > lb ? la / lb : lb / la;
    return ratio;
}

// Dark text on light backgrounds, light text on dark ones.
constexpr sf::Color readableTextOn(sf::Color background)
{
    return relativeLuminance(background) > 0.6f ? sf::Color{ 40, 40, 40 } : sf::Color{ 245, 245, 245 };
}

// ---------------------------------------------------------------------------
// Color palette
// ---------------------------------------------------------------------------

// One palette record per contrast mode; `pal::` below are references into
// the active record, so switching modes retargets every reader without
// touching the ~260 call sites.
struct Palette {
    sf::Color bgApp, bgDeep, bgSunken, bgPanel, bgDetail, bgCard, rowStripe;
    sf::Color bgCardActive, bgCardHover, bgElevated, bgWidget;
    sf::Color white, textHeader, textPrimary, textBright, textBody, textCell;
    sf::Color textSecondary, textSoft, textMuted, textDimmed, textFaint;
    sf::Color textLow, textGhost, textFaded, textDisabled;
    sf::Color strokeFaint, stroke, strokeStrong, strokeFocus;
    sf::Color ok, okDim, okTurn, warn, warnSoft, warnBanner, dangerRed;
    sf::Color dangerAmber, goldSelf, goldChatSelf;
    sf::Color selectionBlue, hoverWash, bestMoveGreen;
    sf::Color puzzlePanel, streakSage, solutionSlate, evalTrack, evalBlack;
    sf::Color ecoBronze;
};

// Dark background family (app clear color = cool slate). 24.1 retuned the
// neutral surfaces and text ramp so hierarchy clears the contrast floors.
inline constexpr Palette normalPalette{
    { 17, 19, 24 }, { 11, 13, 17 }, { 13, 16, 21 }, { 20, 24, 32 },
    { 23, 28, 38 }, { 27, 32, 43 }, { 255, 255, 255, 18 },
    { 37, 45, 61 }, { 32, 39, 53 }, { 38, 47, 63 }, { 35, 43, 58 },
    { 255, 255, 255 }, { 245, 248, 252 }, { 237, 241, 247 },
    { 248, 250, 252 }, { 213, 220, 232 }, { 201, 210, 226 },
    { 179, 191, 210 }, { 154, 166, 187 }, { 141, 154, 177 },
    { 127, 141, 165 }, { 114, 128, 152 }, { 96, 110, 133 },
    { 109, 122, 145 }, { 82, 94, 114 }, { 84, 95, 113 },
    { 35, 42, 55 }, { 53, 64, 83 }, { 85, 101, 127 }, { 125, 156, 222 },
    { 88, 197, 140 }, { 72, 160, 118 }, { 99, 214, 156 },
    { 242, 184, 75 }, { 201, 168, 106 }, { 240, 209, 140 },
    { 240, 106, 106 }, { 242, 169, 59 }, { 255, 216, 122 },
    { 242, 196, 107 }, { 59, 130, 246 }, { 100, 116, 139 },
    { 74, 222, 128 }, { 18, 24, 34 }, { 155, 196, 154 },
    { 161, 168, 188 }, { 42, 49, 64 }, { 52, 61, 79 }, { 201, 179, 122 },
};

// 23.3 high-contrast UI palette: near-black surfaces, bright text/strokes
// and saturated status accents. Values live here so a future retune stays
// behind the same switch.
namespace hc {
inline constexpr Palette palette{
    { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 },
    { 0, 0, 0 }, { 0, 0, 0 }, { 255, 255, 255, 36 },
    { 24, 24, 24 }, { 36, 36, 36 }, { 48, 48, 48 }, { 24, 24, 24 },
    { 255, 255, 255 }, { 255, 255, 255 }, { 255, 255, 255 },
    { 255, 255, 255 }, { 255, 255, 255 }, { 255, 255, 255 },
    { 245, 245, 245 }, { 235, 235, 235 }, { 235, 235, 235 },
    { 225, 225, 225 }, { 220, 220, 220 }, { 220, 220, 220 },
    { 210, 210, 210 }, { 210, 210, 210 }, { 170, 170, 170 },
    { 140, 140, 140 }, { 190, 190, 190 }, { 240, 240, 240 },
    { 255, 255, 255 }, { 120, 255, 150 }, { 120, 255, 150 },
    { 80, 255, 120 }, { 255, 230, 0 }, { 255, 225, 120 },
    { 255, 230, 0 }, { 255, 90, 90 }, { 255, 190, 0 },
    { 255, 230, 80 }, { 255, 240, 120 }, { 0, 140, 255 },
    { 255, 255, 255, 80 }, { 0, 255, 0 }, { 0, 0, 0 },
    { 170, 255, 150 }, { 220, 220, 235 }, { 0, 0, 0 },
    { 24, 24, 24 }, { 235, 215, 160 },
};
} // namespace hc

inline Palette activePalette = normalPalette;

inline bool& highContrastFlag()
{
    static bool on = false;
    return on;
}

inline bool highContrast() { return highContrastFlag(); }

inline void applyHighContrast(bool on)
{
    activePalette = on ? hc::palette : normalPalette;
    highContrastFlag() = on;
}

namespace pal {
    // References retarget when applyHighContrast swaps activePalette.
    inline const sf::Color& bgApp = activePalette.bgApp; // app clear color
    inline const sf::Color& bgDeep = activePalette.bgDeep; // chat log, overlays
    inline const sf::Color& bgSunken = activePalette.bgSunken; // navigator well
    inline const sf::Color& bgPanel = activePalette.bgPanel; // list panel
    inline const sf::Color& bgDetail = activePalette.bgDetail; // history detail
    inline const sf::Color& bgCard = activePalette.bgCard; // row/card fills
    inline const sf::Color& rowStripe = activePalette.rowStripe; // zebra line
    inline const sf::Color& bgCardActive = activePalette.bgCardActive;
    inline const sf::Color& bgCardHover = activePalette.bgCardHover;
    inline const sf::Color& bgElevated = activePalette.bgElevated;
    inline const sf::Color& bgWidget = activePalette.bgWidget;

    inline const sf::Color& white = activePalette.white;
    inline const sf::Color& textHeader = activePalette.textHeader;
    inline const sf::Color& textPrimary = activePalette.textPrimary;
    inline const sf::Color& textBright = activePalette.textBright;
    inline const sf::Color& textBody = activePalette.textBody;
    inline const sf::Color& textCell = activePalette.textCell;
    inline const sf::Color& textSecondary = activePalette.textSecondary;
    inline const sf::Color& textSoft = activePalette.textSoft;
    inline const sf::Color& textMuted = activePalette.textMuted;
    inline const sf::Color& textDimmed = activePalette.textDimmed;
    inline const sf::Color& textFaint = activePalette.textFaint;
    inline const sf::Color& textLow = activePalette.textLow;
    inline const sf::Color& textGhost = activePalette.textGhost;
    inline const sf::Color& textFaded = activePalette.textFaded;
    inline const sf::Color& textDisabled = activePalette.textDisabled;

    inline const sf::Color& strokeFaint = activePalette.strokeFaint;
    inline const sf::Color& stroke = activePalette.stroke;
    inline const sf::Color& strokeStrong = activePalette.strokeStrong;
    inline const sf::Color& strokeFocus = activePalette.strokeFocus;

    inline const sf::Color& ok = activePalette.ok;
    inline const sf::Color& okDim = activePalette.okDim;
    inline const sf::Color& okTurn = activePalette.okTurn;
    inline const sf::Color& warn = activePalette.warn;
    inline const sf::Color& warnSoft = activePalette.warnSoft;
    inline const sf::Color& warnBanner = activePalette.warnBanner;
    inline const sf::Color& dangerRed = activePalette.dangerRed;
    inline const sf::Color& dangerAmber = activePalette.dangerAmber;
    inline const sf::Color& goldSelf = activePalette.goldSelf;
    inline const sf::Color& goldChatSelf = activePalette.goldChatSelf;

    inline const sf::Color& selectionBlue = activePalette.selectionBlue;
    inline const sf::Color& hoverWash = activePalette.hoverWash;
    inline const sf::Color& bestMoveGreen = activePalette.bestMoveGreen;

    inline const sf::Color& puzzlePanel = activePalette.puzzlePanel;
    inline const sf::Color& streakSage = activePalette.streakSage;
    inline const sf::Color& solutionSlate = activePalette.solutionSlate;
    inline const sf::Color& evalTrack = activePalette.evalTrack;
    inline const sf::Color& evalBlack = activePalette.evalBlack;
    inline const sf::Color& ecoBronze = activePalette.ecoBronze;
} // namespace pal

// Shared dialog/overlay chrome (promotion picker, help overlay, dim layerish)
namespace overlay {
    inline constexpr sf::Color dim{ 0, 0, 0, 140 };
    inline constexpr sf::Color panelFill{ 20, 24, 32, 238 };
    inline constexpr sf::Color panelStroke{ 60, 72, 94 };
    inline constexpr sf::Color cellFill{ 27, 32, 43, 230 };
    inline constexpr sf::Color cellStroke{ 160, 178, 205, 190 };
    inline constexpr sf::Color cellHover{ 255, 255, 255, 30 };
    inline constexpr sf::Color cellGlyph{ 245, 248, 252 };
    // 15.6 promotion picker: cells read bigger than the board square they
    // ride on, and the stroke width rides a token (was a hardcoded 1 px).
    inline constexpr float promoCellScale = 1.15f;
    inline constexpr float promoStrokeW = 2.f;
} // namespace overlay

// ---------------------------------------------------------------------------
// Board semantics (15.5): geometry fractions for the drag shadow and the
// annotations, plus the hover wash. boardview.cpp consumes these — the 14.1
// exclusions of boardview.cpp/chat_log.h/themes.h end at 15.5 for boardview.
// Fractions are of a square's size, matching the pre-15.5 inline constants.
// ---------------------------------------------------------------------------
namespace board {
    // Square hover: a faint white wash under the cursor (drawn first).
    inline constexpr sf::Color hoverSquare{ 255, 255, 255, 28 };

    // Drag fidelity: elliptical shadow under a lifted piece.
    inline constexpr float dragShadowRadiusX = 0.55f; // fraction of square
    inline constexpr float dragShadowRadiusY = 0.22f;
    inline constexpr float dragShadowAlpha = 70;      // /255, pre-15.5 value
    inline constexpr float dragShadowDrop = 0.12f;    // vertical drop fraction
    inline constexpr float dragLiftScale = 1.06f;     // piece grows while held

    // Annotations (arrows / circles): the former local AnnColor + geometry.
    inline constexpr sf::Color annotation{ 220, 130, 40, 170 };
    inline constexpr float arrowHeadLen = 0.35f;   // head cut-out length
    inline constexpr float arrowShaftW = 0.09f;    // half shaft width
    inline constexpr float arrowHeadW = 0.22f;     // half head width
    inline constexpr float circleRadius = 0.32f;
    inline constexpr float circleStroke = 0.06f;
} // namespace board

// ---------------------------------------------------------------------------
// Move-class chips (16.4): 2 px underline bars on navigator SAN cells.
// Slots are INDEXED by the MoveClass ordinal (Best..Book in decl order) —
// keep the order locked to move_quality.h; the Good slot stays neutral
// because Good moves are never marked.
// ---------------------------------------------------------------------------
namespace chips {
    inline constexpr sf::Color best{ 96, 190, 96 };       // Best
    inline constexpr sf::Color brilliant{ 48, 187, 201 }; // Brilliant
    inline constexpr sf::Color good{ 120, 120, 120 };     // (never drawn)
    inline constexpr sf::Color inaccuracy{ 240, 190, 60 }; // Inaccuracy
    inline constexpr sf::Color mistake{ 235, 130, 50 };   // Mistake
    inline constexpr sf::Color blunder{ 220, 70, 70 };    // Blunder
    inline constexpr sf::Color book{ 165, 160, 150 };     // Book
    inline constexpr float barH = 2.f; // underline thickness under the cell
} // namespace chips

// ---------------------------------------------------------------------------
// Type scale
// ---------------------------------------------------------------------------

namespace type {
    constexpr unsigned Display = 36; // screen titles
    constexpr unsigned Result = 30;  // game-over result line
    constexpr unsigned Big = 24;     // settings title
    constexpr unsigned Heading = 18; // section headers, buttons
    constexpr unsigned Status = 16;  // field labels, status lines
    constexpr unsigned Body = 14;    // labels, hints
    constexpr unsigned Small = 13;   // checkboxes, dense rows
    constexpr unsigned Caption = 12; // spectators/metadata lines
} // namespace type

// ---------------------------------------------------------------------------
// Spacing scale
// ---------------------------------------------------------------------------

namespace space {
    constexpr float Xs = 4.f;
    constexpr float Sm = 8.f;
    constexpr float Md = 12.f;
    constexpr float Lg = 20.f;
    constexpr float Xl = 28.f;
    constexpr float Xxl = 40.f;
} // namespace space

// ---------------------------------------------------------------------------
// Component style structs
// ---------------------------------------------------------------------------

// 14.5 chrome radii: buttons are full pills (radius derived from the rect
// at draw time), panels take the fixed rounding.
namespace shape {
    constexpr float panelRadius = 10.f;
    constexpr float fieldRadius = 6.f;
}

struct ButtonStyle
{
    sf::Color idleFill{ 27, 32, 43 };
    sf::Color hoverFill{ 36, 43, 57 };
    sf::Color pressedFill{ 22, 27, 36 };
    sf::Color disabledFill{ 20, 24, 32 };
    sf::Color disabledLabel{ 88, 98, 115 };
    sf::Color label{ 218, 224, 236 };
    sf::Color outline{ 53, 64, 83 };
    sf::Color activeOutline{ 92, 108, 138 };
    sf::Color focusOutline{ 145, 170, 215 };
    unsigned textSize = type::Heading;
    bool bold = false;

    constexpr bool operator==(const ButtonStyle& other) const
    {
        return idleFill == other.idleFill && hoverFill == other.hoverFill &&
               pressedFill == other.pressedFill && disabledFill == other.disabledFill &&
               disabledLabel == other.disabledLabel && label == other.label &&
               outline == other.outline && activeOutline == other.activeOutline &&
               focusOutline == other.focusOutline && textSize == other.textSize &&
               bold == other.bold;
    }
};

// 24.1 field look: dark inset fill, no side outline, the accent is the
// underline bar (idle thin + muted, focused bold + accent).
struct TextFieldStyle
{
    sf::Color fillIdle{ 18, 22, 30 };      // unfocused + enabled
    sf::Color strokeIdle{ 84, 98, 124 };   // underline when idle
    sf::Color fillFocused{ 25, 31, 43 };   // focused
    sf::Color strokeFocused{ 140, 170, 225 };
    sf::Color fillDimmed{ 15, 18, 24 };    // disabled
    sf::Color strokeDimmed{ 48, 58, 74 };
    sf::Color textDisabled{ 91, 104, 124 };
    sf::Color placeholder{ 107, 120, 142 };
    sf::Color text{ 245, 248, 252 };
    sf::Color caret{ 140, 170, 225 };
};

struct PanelStyle
{
    sf::Color fill{ 20, 24, 32 };
    sf::Color outline{ 48, 58, 74 };
    float outlineThickness = 1.f;
};

struct LabelStyle
{
    unsigned textSize = type::Body;
    sf::Color color = pal::textBody;
};

struct CheckboxStyle
{
    sf::Color fillChecked{ 59, 130, 246 };
    sf::Color fillUnchecked{ 18, 22, 30 };
    sf::Color strokeFocused{ 150, 180, 235 };
    sf::Color strokeHovered{ 105, 124, 154 };
    sf::Color strokeIdle{ 66, 81, 104 };
    sf::Color mark{ 245, 248, 252 };
    sf::Color textFocused{ 245, 248, 252 };
    sf::Color textEnabled{ 213, 220, 232 };
    sf::Color textDisabled{ 91, 104, 124 };
    unsigned textSize = type::Small;
};

// ---------------------------------------------------------------------------
// 24.1 semantic button set: primary CTA, secondary surface, quiet subtle
// control, destructive danger, and the two list-row states. Screens no
// longer carry their own one-off colors.
// ---------------------------------------------------------------------------

constexpr ButtonStyle buttonPrimary()
{
    return { sf::Color{ 59, 111, 216 },  sf::Color{ 73, 127, 232 },
             sf::Color{ 47, 91, 180 },   sf::Color{ 35, 46, 66 },
             sf::Color{ 95, 108, 128 },  sf::Color{ 245, 248, 255 },
             sf::Color{ 75, 125, 225 },  sf::Color{ 130, 170, 245 },
             sf::Color{ 185, 210, 255 }, type::Heading, true };
}

constexpr ButtonStyle buttonSecondary()
{
    return {};
}

constexpr ButtonStyle buttonSubtle()
{
    return { sf::Color{ 18, 22, 29 },   sf::Color{ 30, 37, 49 },
             sf::Color{ 14, 17, 23 },   sf::Color{ 17, 20, 26 },
             sf::Color{ 76, 85, 99 },   sf::Color{ 188, 198, 214 },
             sf::Color{ 34, 42, 55 },   sf::Color{ 72, 86, 110 },
             sf::Color{ 125, 155, 215 }, type::Heading, false };
}

constexpr ButtonStyle buttonDanger()
{
    return { sf::Color{ 89, 39, 45 },   sf::Color{ 112, 48, 55 },
             sf::Color{ 71, 31, 36 },   sf::Color{ 42, 31, 34 },
             sf::Color{ 111, 91, 95 },  sf::Color{ 255, 238, 239 },
             sf::Color{ 125, 57, 64 },  sf::Color{ 190, 92, 100 },
             sf::Color{ 245, 160, 165 }, type::Heading, true };
}

constexpr ButtonStyle buttonRow()
{
    return { sf::Color{ 27, 32, 43 },   sf::Color{ 35, 42, 56 },
             sf::Color{ 31, 37, 49 },   sf::Color{ 24, 28, 37 },
             sf::Color{ 90, 100, 117 }, sf::Color{ 213, 220, 232 },
             sf::Color{ 34, 42, 55 },   sf::Color{ 76, 95, 130 },
             sf::Color{ 135, 165, 220 }, type::Heading, false };
}

constexpr ButtonStyle buttonRowSelected()
{
    return { sf::Color{ 28, 48, 79 },   sf::Color{ 34, 58, 94 },
             sf::Color{ 23, 40, 67 },   sf::Color{ 26, 36, 52 },
             sf::Color{ 105, 120, 142 }, sf::Color{ 235, 242, 255 },
             sf::Color{ 45, 79, 128 },  sf::Color{ 111, 152, 225 },
             sf::Color{ 170, 200, 255 }, type::Heading, true };
}

} // namespace chess::client::ui
