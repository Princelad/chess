#include "explorer_format.h"

#include <gtest/gtest.h>

namespace chess::client::explorerfmt {
namespace {

TEST(ExplorerFormat, RowShowsCountsSplitAndRating)
{
    chess::net::ExplorerRowMsg row{"e4", 10, 5, 2, 3, 1721.4};
    EXPECT_EQ(rowLabel(row), "e4   10 games   50% / 20% / 30%   1721");
}

TEST(ExplorerFormat, ZeroGameRowSkipsThePercentages)
{
    chess::net::ExplorerRowMsg row{"d4", 0, 0, 0, 0, 1500.0};
    EXPECT_EQ(rowLabel(row), "d4   0 games   1500");
}

} // namespace
} // namespace chess::client::explorerfmt
