// Profile sparkline math (19.3): pure polyline mapping, no RenderTarget.
#include "sparkline.h"

#include <gtest/gtest.h>

namespace chess::client {
namespace {

using sparkline::points;

TEST(Sparkline, EmptyHistoryDrawsNothing)
{
    EXPECT_TRUE(points({}, 0.f, 0.f, 100.f, 10.f).empty());
}

TEST(Sparkline, SinglePointSitsOnTheRightEdgeMidline)
{
    const auto line = points({1600.0}, 10.f, 20.f, 100.f, 10.f);
    ASSERT_EQ(line.size(), 1u);
    EXPECT_FLOAT_EQ(line[0].x, 110.f);
    EXPECT_FLOAT_EQ(line[0].y, 25.f);
}

TEST(Sparkline, FlatSeriesDrawsTheMidline)
{
    const auto line = points({1500.0, 1500.0, 1500.0}, 0.f, 0.f, 100.f, 10.f);
    ASSERT_EQ(line.size(), 3u);
    for (const auto& point : line)
        EXPECT_FLOAT_EQ(point.y, 5.f);
}

TEST(Sparkline, NewestLastSpansLeftToRightAndHighRatingIsUp)
{
    const auto line = points({1400.0, 1600.0}, 0.f, 0.f, 100.f, 10.f);
    ASSERT_EQ(line.size(), 2u);
    EXPECT_FLOAT_EQ(line[0].x, 0.f);
    EXPECT_FLOAT_EQ(line[1].x, 100.f);
    EXPECT_FLOAT_EQ(line[0].y, 10.f) << "lowest rating on the bottom";
    EXPECT_FLOAT_EQ(line[1].y, 0.f) << "highest rating on the top";
}

TEST(Sparkline, IntermediatePointIsProportional)
{
    const auto line = points({1000.0, 1500.0, 2000.0}, 0.f, 0.f, 100.f, 100.f);
    ASSERT_EQ(line.size(), 3u);
    EXPECT_FLOAT_EQ(line[1].x, 50.f);
    EXPECT_FLOAT_EQ(line[1].y, 50.f);
}

} // namespace
} // namespace chess::client
