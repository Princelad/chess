#include "canvas_layout.h"

#include <gtest/gtest.h>

using namespace chess::client::canvas;

TEST(CanvasLayout, ForWindowBaseIsOneToOne)
{
    const auto m = forWindow(960.f, 640.f);
    EXPECT_FLOAT_EQ(m.width, 960.f);
    EXPECT_FLOAT_EQ(m.height, 640.f);
    EXPECT_FLOAT_EQ(m.scale, 1.f);
}

TEST(CanvasLayout, ForWindowWideFillsWindowWidth)
{
    const auto m = forWindow(1805.f, 1034.f);
    EXPECT_NEAR(m.width, 640.f * 1805.f / 1034.f, 0.001f);
    EXPECT_FLOAT_EQ(m.height, 640.f);
    EXPECT_NEAR(m.scale, 1034.f / 640.f, 0.0001f);
}

TEST(CanvasLayout, ForWindowNarrowKeepsBaseWidth)
{
    const auto m = forWindow(800.f, 700.f);
    EXPECT_FLOAT_EQ(m.width, 960.f);
    EXPECT_FLOAT_EQ(m.height, 640.f);
    EXPECT_NEAR(m.scale, 800.f / 960.f, 0.0001f);
}

TEST(CanvasLayout, ForWindowZeroSizeFallsBack)
{
    const auto m = forWindow(0.f, 0.f);
    EXPECT_FLOAT_EQ(m.width, 960.f);
    EXPECT_FLOAT_EQ(m.height, 640.f);
    EXPECT_FLOAT_EQ(m.scale, 1.f);
}

TEST(CanvasLayout, SettingsColumnsGrowWithCanvas)
{
    const auto base = settingsColumns(960.f);
    EXPECT_FLOAT_EQ(base.leftX, 80.f);
    EXPECT_FLOAT_EQ(base.rightX, 500.f);
    EXPECT_FLOAT_EQ(base.width, 380.f);

    const auto wide = settingsColumns(1280.f);
    EXPECT_FLOAT_EQ(wide.leftX, 80.f);
    EXPECT_FLOAT_EQ(wide.width, 540.f);
    EXPECT_FLOAT_EQ(wide.rightX, 660.f);
}

TEST(CanvasLayout, HubZonesAnchorRightAtBase)
{
    const auto base = hubZones(960.f);
    EXPECT_FLOAT_EQ(base.leftX, 40.f);
    EXPECT_FLOAT_EQ(base.rightX, 480.f);

    const auto wide = hubZones(1280.f);
    EXPECT_FLOAT_EQ(wide.leftX, 40.f);
    EXPECT_FLOAT_EQ(wide.rightX, 800.f);
}

TEST(CanvasLayout, CenteringHelpers)
{
    EXPECT_NEAR(centeredX(1117.2147f, 620.f), (1117.2147f - 620.f) / 2.f,
                0.001f);
    EXPECT_NEAR(baseOffsetX(1117.2147f), (1117.2147f - 960.f) / 2.f,
                0.001f);
    EXPECT_FLOAT_EQ(baseOffsetX(960.f), 0.f);
}

#include "ui/text.h"

TEST(TextScale, RasterSizeRoundsPhysicalPixels)
{
    EXPECT_EQ(chess::client::ui::rasterSize(14, 1.0f), 14u);
    EXPECT_EQ(chess::client::ui::rasterSize(14, 1.615625f), 23u);
    EXPECT_EQ(chess::client::ui::rasterSize(8, 1.0f), 8u);
    EXPECT_EQ(chess::client::ui::rasterSize(1, 0.2f), 1u);
}

TEST(TextScale, LogicalBoundsDivideByScale)
{
    const sf::FloatRect pixel({ 0.f, 0.f }, { 23.f, 40.f });
    const sf::FloatRect logical =
        chess::client::ui::logicalBounds(pixel, 2.f);
    EXPECT_FLOAT_EQ(logical.position.x, 0.f);
    EXPECT_FLOAT_EQ(logical.position.y, 0.f);
    EXPECT_FLOAT_EQ(logical.size.x, 11.5f);
    EXPECT_FLOAT_EQ(logical.size.y, 20.f);
}
