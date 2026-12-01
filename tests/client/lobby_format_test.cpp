#include "lobby_format.h"

#include <gtest/gtest.h>

namespace chess::client {
namespace {

TEST(LobbyFormat, WaitingLabelShowsNameRatingAndTerms)
{
    EXPECT_EQ(lobbyfmt::waitingLabel({"Ada", 1720.5, "3+2", ""}),
              "Ada  1721  3+2");
}

TEST(LobbyFormat, EmptyTimeControlReadsUnlimited)
{
    EXPECT_EQ(lobbyfmt::waitingLabel({"Guest", 1500.0, "", ""}),
              "Guest  1500  unlimited");
}

TEST(LobbyFormat, VariantTagRidesTheWaitingLabel)
{
    EXPECT_EQ(lobbyfmt::waitingLabel({"Ada", 1720.0, "10+0", "chess960"}),
              "Ada  1720  10+0 chess960");
}

TEST(LobbyFormat, GameLabelShowsSeatsTermsAndWatchers)
{
    EXPECT_EQ(lobbyfmt::gameLabel({"A", "B", "1+0", "", 2}),
              "A vs B  1+0  (2 watching)");
    EXPECT_EQ(lobbyfmt::gameLabel({"A", "B", "", "", 0}),
              "A vs B  unlimited");
}

} // namespace
} // namespace chess::client
