#include "ui/theme.h"
#include "themes.h"

#include <gtest/gtest.h>

namespace chess::client {
namespace {

TEST(ThemeHelpers, MixIsMonotonicAndClamped)
{
    const sf::Color black{ 0, 0, 0 };
    const sf::Color white{ 255, 255, 255 };

    const sf::Color mid = ui::mix(black, white, 0.5f);
    EXPECT_EQ(mid.r, 127);
    EXPECT_EQ(mid.g, 127);
    EXPECT_EQ(mid.b, 127);

    // t outside [0,1] clamps to the endpoints
    EXPECT_TRUE(ui::mix(black, white, -1.f) == black);
    EXPECT_TRUE(ui::mix(black, white, 2.f) == white);
}

TEST(ThemeHelpers, ShadePreservesAlpha)
{
    const sf::Color translucent{ 100, 100, 100, 150 };
    EXPECT_EQ(ui::shade(translucent, 1.f).a, 150);
    EXPECT_EQ(ui::shade(translucent, -1.f).a, 150);
    EXPECT_EQ(ui::shade(translucent, 1.f).r, 255);
    EXPECT_EQ(ui::shade(translucent, -1.f).r, 0);

    // Shading never changes hue direction: >0 lightens, <0 darkens
    const sf::Color gray{ 100, 100, 100 };
    EXPECT_GT(ui::shade(gray, 0.5f).r, gray.r);
    EXPECT_LT(ui::shade(gray, -0.5f).r, gray.r);
}

TEST(ThemeHelpers, LuminanceAndContrast)
{
    EXPECT_NEAR(ui::relativeLuminance(sf::Color{ 0, 0, 0 }), 0.f, 1e-6);
    EXPECT_NEAR(ui::relativeLuminance(sf::Color{ 255, 255, 255 }), 1.f, 1e-6);

    // White vs black: max contrast
    const float wb = ui::contrastRatio(sf::Color{ 255, 255, 255 }, sf::Color{ 0, 0, 0 });
    EXPECT_NEAR(wb, 21.f, 0.01f);

    // Symmetric
    EXPECT_NEAR(ui::contrastRatio(sf::Color{ 120, 120, 120 }, sf::Color{ 30, 30, 30 }),
                ui::contrastRatio(sf::Color{ 30, 30, 30 }, sf::Color{ 120, 120, 120 }),
                1e-6f);
}

TEST(ThemeHelpers, ReadableTextFlipsOnBackgroundTone)
{
    EXPECT_GT(ui::relativeLuminance(ui::pal::white), 0.99f);
    const sf::Color dark = ui::readableTextOn(sf::Color{ 230, 245, 230 }); // light bg
    const sf::Color light = ui::readableTextOn(sf::Color{ 30, 30, 30 });   // dark bg
    EXPECT_LT(ui::relativeLuminance(dark), 0.25f);
    EXPECT_GT(ui::relativeLuminance(light), 0.75f);
}

TEST(ThemePalette, BackgroundFamilyIsDark)
{
    EXPECT_LT(ui::relativeLuminance(ui::pal::bgApp), 0.25f);
    EXPECT_LT(ui::relativeLuminance(ui::pal::bgDeep), 0.15f);
    EXPECT_LT(ui::relativeLuminance(ui::pal::bgPanel), 0.15f);
    EXPECT_LT(ui::relativeLuminance(ui::pal::bgCard), 0.20f);
    // Elevated/control fills sit above the panel family by design (hover/
    // disabled rows, checkbox track) — they only need to stay below mid-gray.
    EXPECT_LT(ui::relativeLuminance(ui::pal::bgElevated), 0.5f);
}

TEST(ThemePalette, TextIsReadableOnEveryPanelBackground)
{
    // Panels that actually carry text rows.
    const sf::Color family[] = {
        ui::pal::bgApp, ui::pal::bgDeep, ui::pal::bgSunken, ui::pal::bgPanel,
        ui::pal::bgCard,
    };
    for (const auto bg : family) {
        // 14.5 raised the floors with the restyle (WCAG AA: 4.5 for the
        // primary/bright text, 4.3 for body) — bgApp stepped down and the
        // text family stepped up together.
        EXPECT_GT(ui::contrastRatio(ui::pal::textPrimary, bg), 4.5f);
        EXPECT_GT(ui::contrastRatio(ui::pal::textBody, bg), 4.3f);
        EXPECT_GT(ui::contrastRatio(ui::pal::textBright, bg), 4.5f);
    }
}

TEST(ThemePalette, HighContrastSwitchesAndRestoresRuntimeTokens)
{
    struct Restore {
        ~Restore() { ui::applyHighContrast(false); }
    } restore;

    ui::applyHighContrast(true);
    EXPECT_TRUE(ui::highContrast());
    EXPECT_EQ(ui::pal::bgApp, (sf::Color(0, 0, 0)));
    EXPECT_EQ(ui::pal::textPrimary, (sf::Color(255, 255, 255)));
    for (const sf::Color bg : { ui::pal::bgApp, ui::pal::bgDeep,
                                ui::pal::bgSunken, ui::pal::bgPanel,
                                ui::pal::bgCard, ui::pal::bgWidget }) {
        EXPECT_GT(ui::contrastRatio(ui::pal::textPrimary, bg), 7.f);
        EXPECT_GT(ui::contrastRatio(ui::pal::textBody, bg), 7.f);
        EXPECT_GT(ui::contrastRatio(ui::pal::textBright, bg), 7.f);
    }

    ui::applyHighContrast(false);
    EXPECT_FALSE(ui::highContrast());
    EXPECT_EQ(ui::pal::bgApp, (sf::Color(17, 19, 24)));
    EXPECT_EQ(ui::pal::textBody, (sf::Color(213, 220, 232)));
}

TEST(ThemeBoard, ColorblindAndHighContrastPalettesHaveSeparationFloors)
{
    const auto cb = boardColorsFor(BoardTheme::Colorblind);
    EXPECT_EQ(cb.light, (sf::Color(240, 243, 247)));
    EXPECT_EQ(cb.dark, (sf::Color(38, 95, 165)));
    EXPECT_GT(ui::contrastRatio(cb.light, cb.dark), 2.5f);

    const auto hc = boardColorsFor(BoardTheme::HighContrast);
    EXPECT_EQ(hc.light, (sf::Color(255, 255, 255)));
    EXPECT_EQ(hc.dark, (sf::Color(0, 0, 0)));
    EXPECT_GT(ui::contrastRatio(hc.light, hc.dark), 7.f);
}

TEST(ThemeTypeScale, StrictlyIncreasing)
{
    EXPECT_LT(ui::type::Small, ui::type::Body);
    EXPECT_LT(ui::type::Body, ui::type::Status);
    EXPECT_LT(ui::type::Status, ui::type::Heading);
    EXPECT_LT(ui::type::Heading, ui::type::Big);
    EXPECT_LT(ui::type::Big, ui::type::Result);
    EXPECT_LT(ui::type::Result, ui::type::Display);
}

TEST(ThemeSpacing, ScaleIsRising)
{
    EXPECT_LT(ui::space::Xs, ui::space::Sm);
    EXPECT_LT(ui::space::Sm, ui::space::Md);
    EXPECT_LT(ui::space::Md, ui::space::Lg);
    EXPECT_LT(ui::space::Lg, ui::space::Xl);
    EXPECT_LT(ui::space::Xl, ui::space::Xxl);
}

TEST(ThemeButtons, VariantsAreStateful)
{
    for (auto make : { ui::buttonPrimary, ui::buttonDanger,
                       ui::buttonSecondary, ui::buttonSubtle,
                       ui::buttonRow, ui::buttonRowSelected }) {
        const auto s = make();
        EXPECT_FALSE(s.idleFill == s.hoverFill);
        EXPECT_FALSE(s.hoverFill == s.pressedFill);
        EXPECT_FALSE(s.idleFill == s.disabledFill);
    }
}

TEST(ThemeButtons, SemanticFamiliesAreDistinct)
{
    // 24.1 collapsed the old per-screen palette into semantic roles.
    const std::pair<sf::Color, sf::Color> pairs[] = {
        { ui::buttonPrimary().idleFill, ui::buttonSecondary().idleFill },
        { ui::buttonSecondary().idleFill, ui::buttonSubtle().idleFill },
        { ui::buttonSubtle().idleFill, ui::buttonDanger().idleFill },
        { ui::buttonDanger().idleFill, ui::buttonPrimary().idleFill },
        { ui::buttonRow().idleFill, ui::buttonRowSelected().idleFill },
        { ui::buttonPrimary().idleFill, ui::buttonRowSelected().idleFill },
    };
    for (const auto& [a, b] : pairs)
        EXPECT_FALSE(a == b);
}

TEST(ThemeButtons, VariantDefaultsMatchTheWidgetDefaults)
{
    // The widget-and-factory baseline are the same token set.
    const ui::ButtonStyle widgetDefault{};
    EXPECT_TRUE(widgetDefault == ui::buttonSecondary());

    // 24.1 hierarchy: primary/danger carry the real bold weight, quiet
    // variants stay regular.
    EXPECT_TRUE(ui::buttonPrimary().bold);
    EXPECT_TRUE(ui::buttonDanger().bold);
    EXPECT_FALSE(ui::buttonSecondary().bold);
    EXPECT_FALSE(ui::buttonSubtle().bold);

    // Opaque fills for the primary family (schema change would break the
    // RectangleShape-based render path).
    EXPECT_EQ(ui::buttonDanger().idleFill.a, 255);
    EXPECT_EQ(ui::buttonRowSelected().label.a, 255);
}

// --- 15.5 board-semantics tokens (the 14.1 exclusion of boardview ends) -----

TEST(ThemeBoard, AnnotationGeometryPinsThePre15Dot5Fractions)
{
    // boardview.cpp's inline constants moved here verbatim: the annotation
    // look must not drift because a token changed by accident.
    EXPECT_FLOAT_EQ(ui::board::arrowHeadLen, 0.35f);
    EXPECT_FLOAT_EQ(ui::board::arrowShaftW, 0.09f);
    EXPECT_FLOAT_EQ(ui::board::arrowHeadW, 0.22f);
    EXPECT_FLOAT_EQ(ui::board::circleRadius, 0.32f);
    EXPECT_FLOAT_EQ(ui::board::circleStroke, 0.06f);
}

TEST(ThemeBoard, AnnotationAndHoverTokensStayFaint)
{
    // The annotation wash is translucent orange; the hover wash is a
    // barely-there white so it never competes with real highlights.
    EXPECT_EQ(ui::board::annotation, sf::Color(220, 130, 40, 170));
    EXPECT_EQ(ui::board::hoverSquare, sf::Color(255, 255, 255, 28));
}

TEST(ThemeBoard, DragShadowTokensKeepTheSquashedBlob)
{
    // Ellipse: ry clearly smaller than rx; alpha matches the pre-15.5
    // circle's 70; the lift grows the piece only ~6%.
    EXPECT_FLOAT_EQ(ui::board::dragShadowRadiusX, 0.55f);
    EXPECT_FLOAT_EQ(ui::board::dragShadowRadiusY, 0.22f);
    EXPECT_EQ(ui::board::dragShadowAlpha, 70);
    EXPECT_FLOAT_EQ(ui::board::dragShadowDrop, 0.12f);
    EXPECT_GT(ui::board::dragLiftScale, 1.f);
    EXPECT_LT(ui::board::dragLiftScale, 1.1f);
}

TEST(ThemeBoard, PromoPickerTokensPinTheRestyle)
{
    // 15.6: cells read 15% over the board square, the stroke thickens
    // from the hardcoded 1 px to the token value.
    EXPECT_FLOAT_EQ(ui::overlay::promoCellScale, 1.15f);
    EXPECT_FLOAT_EQ(ui::overlay::promoStrokeW, 2.f);
}

} // namespace
} // namespace chess::client
