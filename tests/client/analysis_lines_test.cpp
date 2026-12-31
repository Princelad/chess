#include "analysis_lines.h"

#include <gtest/gtest.h>

using namespace chess;
using namespace chess::client;

TEST(AnalysisLines, SanLineConvertsLegalPv)
{
    const Board board = Board::fromStartPos();
    const auto tokens =
        analysis_lines::sanLine(board, {"e2e4", "e7e5", "g1f3"});
    ASSERT_EQ(tokens.size(), 3u);
    EXPECT_EQ(tokens[0].san, "e4");
    EXPECT_EQ(tokens[0].uci, "e2e4");
    EXPECT_EQ(tokens[1].san, "e5");
    EXPECT_EQ(tokens[1].uci, "e7e5");
    EXPECT_EQ(tokens[2].san, "Nf3");
    EXPECT_EQ(tokens[2].uci, "g1f3");
}

TEST(AnalysisLines, SanLineStopsAtJunkToken)
{
    const Board board = Board::fromStartPos();
    auto tokens = analysis_lines::sanLine(board, {"e2e4", "e2e4", "g1f3"});
    ASSERT_EQ(tokens.size(), 1u);
    EXPECT_EQ(tokens[0].san, "e4");
    EXPECT_TRUE(analysis_lines::sanLine(board, {}).empty());
}
