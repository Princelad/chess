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

// Dark background family (app clear color = warm graphite). 14.5 stepped
// the family down so the floor for body text clears it comfortably.
inline constexpr Palette normalPalette{
    { 40, 38, 36 }, { 30, 30, 30 }, { 25, 25, 25 }, { 28, 28, 30 },
    { 24, 24, 26 }, { 38, 38, 40 }, { 255, 255, 255, 18 },
    { 52, 52, 56 }, { 58, 58, 62 }, { 70, 70, 70 }, { 58, 56, 54 },
    { 255, 255, 255 }, { 235, 235, 235 }, { 240, 240, 240 },
    { 236, 236, 236 }, { 224, 224, 224 }, { 210, 210, 210 },
    { 200, 200, 200 }, { 170, 170, 170 }, { 160, 160, 160 },
    { 150, 150, 150 }, { 130, 130, 130 }, { 140, 140, 140 },
    { 100, 100, 100 }, { 120, 120, 120 }, { 90, 90, 90 },
    { 68, 66, 64 }, { 80, 80, 80 }, { 120, 120, 120 }, { 180, 180, 180 },
    { 140, 220, 140 }, { 140, 200, 140 }, { 76, 175, 80 },
    { 255, 200, 60 }, { 190, 180, 120 }, { 220, 200, 130 },
    { 255, 90, 90 }, { 255, 190, 70 }, { 255, 215, 120 },
    { 255, 230, 130 }, { 0, 120, 215 }, { 120, 120, 120 },
    { 0, 180, 0 }, { 24, 26, 30 }, { 160, 190, 130 },
    { 150, 150, 165 }, { 40, 40, 40 }, { 50, 50, 50 }, { 150, 140, 110 },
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
    inline constexpr sf::Color dim{ 0, 0, 0, 120 };
    inline constexpr sf::Color panelFill{ 30, 30, 30, 235 };
    inline constexpr sf::Color panelStroke{ 90, 90, 90 };
    inline constexpr sf::Color cellFill{ 40, 38, 35, 220 };
    inline constexpr sf::Color cellStroke{ 180, 180, 180, 180 };
    inline constexpr sf::Color cellHover{ 255, 255, 255, 30 };
    inline constexpr sf::Color cellGlyph{ 240, 240, 240 };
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
    constexpr unsigned Big = 28;     // settings title
    constexpr unsigned Status = 18;  // connection status line
    constexpr unsigned Heading = 20; // buttons, section headers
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
    constexpr float Lg = 16.f;
    constexpr float Xl = 24.f;
    constexpr float Xxl = 32.f;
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
    sf::Color idleFill{ 58, 56, 54 };
    sf::Color hoverFill{ 70, 68, 66 };
    sf::Color pressedFill{ 50, 48, 46 };
    sf::Color disabledFill{ 40, 38, 36 };
    sf::Color disabledLabel{ 90, 90, 90 };
    sf::Color label{ 220, 220, 220 };
    sf::Color outline{ 80, 78, 76 };
    sf::Color activeOutline{ 140, 140, 140 };
    sf::Color focusOutline{ 180, 180, 180 };
    unsigned textSize = type::Heading;

    constexpr bool operator==(const ButtonStyle& other) const
    {
        return idleFill == other.idleFill && hoverFill == other.hoverFill &&
               pressedFill == other.pressedFill && disabledFill == other.disabledFill &&
               disabledLabel == other.disabledLabel && label == other.label &&
               outline == other.outline && activeOutline == other.activeOutline &&
               focusOutline == other.focusOutline && textSize == other.textSize;
    }
};

// 14.5: the field look — dark inset fill, no side outline, the accent is
// the underline bar (idle thin + gray, focused bold + bright).
struct TextFieldStyle
{
    sf::Color fillIdle{ 40, 40, 44 };      // unfocused + enabled
    sf::Color strokeIdle{ 110, 112, 118 }; // underline when idle
    sf::Color fillFocused{ 50, 50, 55 };   // focused
    sf::Color strokeFocused{ 180, 180, 180 };
    sf::Color fillDimmed{ 34, 34, 38 };    // disabled
    sf::Color strokeDimmed{ 68, 66, 64 };
    sf::Color textDisabled{ 100, 100, 100 };
    sf::Color placeholder{ 110, 110, 110 };
    sf::Color text{ 255, 255, 255 };
    sf::Color caret{ 255, 255, 255 };
};

struct PanelStyle
{
    sf::Color fill{ 30, 30, 30 };
    sf::Color outline{ 80, 80, 80 };
    float outlineThickness = 1.f;
};

struct LabelStyle
{
    unsigned textSize = type::Body;
    sf::Color color = pal::textBody;
};

struct CheckboxStyle
{
    sf::Color fillChecked{ 60, 140, 60 };
    sf::Color fillUnchecked{ 50, 50, 50 };
    sf::Color strokeFocused{ 180, 180, 180 };
    sf::Color strokeHovered{ 120, 120, 120 };
    sf::Color strokeIdle{ 80, 80, 80 };
    sf::Color mark{ 240, 240, 240 };
    sf::Color textFocused{ 240, 240, 240 };
    sf::Color textEnabled{ 200, 200, 200 };
    sf::Color textDisabled{ 90, 90, 90 };
    unsigned textSize = type::Small;
};

// ---------------------------------------------------------------------------
// Named button variants — each copies a trio literally present across the
// screens today (pure refactor; do NOT "improve" the derivations here, the
// 14.5 restyle retunes values intentionally).
// ---------------------------------------------------------------------------

// Button/widget defaults (Button/TextField mnemonics, LocalGame takeback row)
constexpr ButtonStyle buttonNeutral()
{
    return {};
}

// "Resign"/"Back"/"Decline (game screen)" red — shared by 5 screens
constexpr ButtonStyle buttonDanger()
{
    return { sf::Color{ 160, 55, 55 },  sf::Color{ 185, 65, 65 },
             sf::Color{ 135, 45, 45 },  sf::Color{ 70, 45, 45 },
             sf::Color{ 140, 90, 90 },  sf::Color{ 240, 240, 240 },
             sf::Color{ 90, 60, 60 },   sf::Color{ 210, 120, 120 },
             sf::Color{ 180, 140, 140 }, type::Heading };
}

// "Decline"/"Leave" (game over, arena lobby) — muted red
constexpr ButtonStyle buttonDangerMuted()
{
    return { sf::Color{ 140, 70, 60 },  sf::Color{ 165, 90, 80 },
             sf::Color{ 115, 60, 50 },  sf::Color{ 95, 48, 40 },
             sf::Color{ 150, 120, 120 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 100, 100, 100 }, sf::Color{ 200, 200, 200 },
             sf::Color{ 160, 160, 160 }, type::Heading };
}

// "Rematch"/"Accept" (game over screen)
constexpr ButtonStyle buttonSuccess()
{
    return { sf::Color{ 60, 130, 60 },  sf::Color{ 80, 160, 80 },
             sf::Color{ 50, 110, 50 },  sf::Color{ 40, 90, 40 },
             sf::Color{ 120, 150, 120 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 100, 100, 100 }, sf::Color{ 200, 200, 200 },
             sf::Color{ 160, 160, 160 }, type::Heading };
}

// 15.4 quick-message chips — quiet card chips at the small type size
constexpr ButtonStyle buttonChip()
{
    return { sf::Color{ 38, 38, 40 },  sf::Color{ 58, 58, 62 },
             sf::Color{ 30, 30, 30 },  sf::Color{ 40, 38, 36 },
             sf::Color{ 90, 90, 90 },  sf::Color{ 200, 200, 200 },
             sf::Color{ 68, 66, 64 },  sf::Color{ 140, 140, 140 },
             sf::Color{ 180, 180, 180 }, type::Small };
}

// "Accept" (draw/takeback offer, game screen)
constexpr ButtonStyle buttonSuccessBright()
{
    return { sf::Color{ 60, 140, 60 },  sf::Color{ 75, 165, 75 },
             sf::Color{ 48, 115, 48 },  sf::Color{ 45, 80, 45 },
             sf::Color{ 110, 140, 110 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 70, 100, 70 },  sf::Color{ 140, 200, 140 },
             sf::Color{ 180, 220, 180 }, type::Heading };
}

// "Leave game" (game screen) — muted green-gray
constexpr ButtonStyle buttonLeave()
{
    return { sf::Color{ 70, 90, 70 },   sf::Color{ 85, 110, 85 },
             sf::Color{ 55, 72, 55 },   sf::Color{ 42, 55, 42 },
             sf::Color{ 105, 125, 105 }, sf::Color{ 235, 240, 235 },
             sf::Color{ 75, 95, 75 },   sf::Color{ 140, 165, 140 },
             sf::Color{ 175, 200, 175 }, type::Heading };
}

// "Analyze" (game over)
constexpr ButtonStyle buttonInfo()
{
    return { sf::Color{ 60, 80, 120 },  sf::Color{ 80, 100, 140 },
             sf::Color{ 50, 70, 100 },  sf::Color{ 40, 55, 80 },
             sf::Color{ 120, 130, 150 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 100, 100, 100 },  sf::Color{ 200, 200, 200 },
             sf::Color{ 160, 160, 160 }, type::Heading };
}

// "Copy PGN"/"Archive" — deeper blue with bluey focus wash
constexpr ButtonStyle buttonBlue()
{
    return { sf::Color{ 60, 90, 160 },  sf::Color{ 75, 105, 180 },
             sf::Color{ 52, 80, 140 },  sf::Color{ 45, 60, 90 },
             sf::Color{ 120, 130, 150 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 52, 78, 135 },  sf::Color{ 160, 190, 240 },
             sf::Color{ 210, 230, 255 }, type::Heading };
}

// Puzzle "Hint"
constexpr ButtonStyle buttonHint()
{
    return { sf::Color{ 60, 90, 140 },  sf::Color{ 75, 105, 160 },
             sf::Color{ 50, 75, 115 },  sf::Color{ 70, 70, 70 },
             sf::Color{ 140, 140, 140 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 90, 90, 90 },   sf::Color{ 200, 200, 200 },
             sf::Color{ 180, 180, 180 }, type::Heading };
}

// Puzzle "Solution" / amber accents
constexpr ButtonStyle buttonAmber()
{
    return { sf::Color{ 140, 110, 40 }, sf::Color{ 160, 130, 50 },
             sf::Color{ 110, 88, 32 },  sf::Color{ 70, 70, 70 },
             sf::Color{ 140, 140, 140 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 90, 90, 90 },   sf::Color{ 200, 200, 200 },
             sf::Color{ 180, 180, 180 }, type::Heading };
}

// Puzzle "Next"
constexpr ButtonStyle buttonGreen()
{
    return { sf::Color{ 60, 120, 60 },  sf::Color{ 75, 140, 75 },
             sf::Color{ 48, 95, 48 },   sf::Color{ 70, 70, 70 },
             sf::Color{ 140, 140, 140 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 90, 90, 90 },   sf::Color{ 200, 200, 200 },
             sf::Color{ 180, 180, 180 }, type::Heading };
}

// Game-over "Menu" — flat gray
constexpr ButtonStyle buttonPlain()
{
    return { sf::Color{ 80, 80, 80 },   sf::Color{ 100, 100, 100 },
             sf::Color{ 70, 70, 70 },   sf::Color{ 60, 60, 60 },
             sf::Color{ 130, 130, 130 }, sf::Color{ 240, 240, 240 },
             sf::Color{ 100, 100, 100 }, sf::Color{ 200, 200, 200 },
             sf::Color{ 160, 160, 160 }, type::Heading };
}

// Dense inline controls (analysis PGN/study row): neutral family at the
// small type size so a 20 px row stays readable.
constexpr ButtonStyle buttonCompact()
{
    ButtonStyle style = buttonNeutral();
    style.textSize = type::Small;
    return style;
}

// Connect screen cycle buttons (time control / variant)
constexpr ButtonStyle buttonCycle()
{
    return { sf::Color{ 70, 74, 96 },   sf::Color{ 84, 88, 112 },
             sf::Color{ 58, 62, 82 },   sf::Color{ 45, 48, 66 },
             sf::Color{ 150, 150, 150 }, sf::Color{ 255, 255, 255 },
             sf::Color{ 60, 64, 86 },   sf::Color{ 160, 168, 200 },
             sf::Color{ 200, 208, 240 }, type::Heading };
}

// Draw-offer / takeback row (game screen) — plum-gray
constexpr ButtonStyle buttonPlum()
{
    return { sf::Color{ 70, 70, 95 },   sf::Color{ 85, 85, 115 },
             sf::Color{ 58, 58, 78 },   sf::Color{ 45, 45, 58 },
             sf::Color{ 105, 105, 120 }, sf::Color{ 230, 230, 235 },
             sf::Color{ 80, 80, 100 },  sf::Color{ 150, 150, 175 },
             sf::Color{ 180, 180, 205 }, type::Heading };
}

// Connect screen "Connect" — bright action green
constexpr ButtonStyle buttonConnect()
{
    return { sf::Color{ 76, 175, 80 },  sf::Color{ 90, 190, 95 },
             sf::Color{ 60, 150, 70 },  sf::Color{ 40, 80, 45 },
             sf::Color{ 150, 150, 150 }, sf::Color{ 255, 255, 255 },
             sf::Color{ 60, 140, 65 },  sf::Color{ 160, 220, 160 },
             sf::Color{ 220, 255, 220 }, type::Heading };
}

// Connect screen "Leaderboard" — mint green
constexpr ButtonStyle buttonMint()
{
    return { sf::Color{ 46, 62, 58 },   sf::Color{ 58, 78, 72 },
             sf::Color{ 52, 70, 64 },   sf::Color{ 40, 55, 52 },
             sf::Color{ 150, 150, 150 }, sf::Color{ 240, 250, 240 },
             sf::Color{ 70, 110, 90 },  sf::Color{ 140, 200, 170 },
             sf::Color{ 180, 235, 205 }, type::Heading };
}

// Connect screen "Arena" — bronze
constexpr ButtonStyle buttonBronze()
{
    return { sf::Color{ 96, 74, 50 },   sf::Color{ 118, 92, 60 },
             sf::Color{ 80, 62, 42 },   sf::Color{ 66, 52, 35 },
             sf::Color{ 150, 150, 150 }, sf::Color{ 255, 250, 240 },
             sf::Color{ 70, 110, 90 },  sf::Color{ 140, 200, 170 },
             sf::Color{ 180, 235, 205 }, type::Heading };
}

// Connect screen "Watch" — cool slate
constexpr ButtonStyle buttonSlate()
{
    return { sf::Color{ 60, 80, 130 },  sf::Color{ 74, 98, 160 },
             sf::Color{ 50, 68, 110 },  sf::Color{ 40, 55, 88 },
             sf::Color{ 150, 160, 180 }, sf::Color{ 240, 245, 255 },
             sf::Color{ 55, 85, 130 },  sf::Color{ 130, 170, 230 },
             sf::Color{ 180, 210, 250 }, type::Heading };
}

// Leaderboard non-own row
constexpr ButtonStyle buttonRow()
{
    return { sf::Color{ 42, 42, 44 },   sf::Color{ 58, 58, 62 },
             sf::Color{ 52, 52, 56 },   sf::Color{ 42, 42, 44 },
             sf::Color{ 120, 120, 120 }, sf::Color{ 220, 220, 220 },
             sf::Color{ 90, 90, 90 },   sf::Color{ 200, 200, 120 },
             sf::Color{ 220, 220, 140 }, type::Heading };
}

// Leaderboard own row (green-tinted)
constexpr ButtonStyle buttonRowSelf()
{
    return { sf::Color{ 46, 62, 58 },   sf::Color{ 58, 78, 72 },
             sf::Color{ 52, 70, 64 },   sf::Color{ 46, 62, 58 },
             sf::Color{ 150, 150, 150 }, sf::Color{ 230, 245, 230 },
             sf::Color{ 70, 110, 90 },  sf::Color{ 120, 190, 150 },
             sf::Color{ 150, 220, 180 }, type::Heading };
}

// History list row
constexpr ButtonStyle buttonRowHistory()
{
    return { sf::Color{ 42, 42, 44 },   sf::Color{ 58, 58, 62 },
             sf::Color{ 52, 52, 56 },   sf::Color{ 42, 42, 44 },
             sf::Color{ 120, 120, 120 }, sf::Color{ 220, 220, 220 },
             sf::Color{ 90, 90, 90 },   sf::Color{ 200, 200, 120 },
             sf::Color{ 220, 220, 140 }, type::Heading };
}

} // namespace chess::client::ui
