#include "../../server/src/fair_play.h"

#include <chess/board.h>

#include <vector>

#include <gtest/gtest.h>

namespace chess::server::fairplay {
namespace {

TEST(FairPlay, SuspiciousRequiresHighAccuracyAndFastOutliers)
{
    Signals signals;
    signals.accuracy = 95.0;
    signals.moveTimesMs.assign(10, 200);
    EXPECT_TRUE(isSuspicious(signals));

    // Too few timed moves: no decision.
    signals.moveTimesMs.assign(9, 200);
    EXPECT_FALSE(isSuspicious(signals));
    signals.moveTimesMs.assign(10, 200);

    // Accuracy below the high bar: not flagged even with fast moves.
    signals.accuracy = 91.9;
    EXPECT_FALSE(isSuspicious(signals));
    signals.accuracy = 95.0;

    // Fast-move fraction below 70%: normal play.
    signals.moveTimesMs.assign(10, 2000);
    signals.moveTimesMs[0] = 200;
    signals.moveTimesMs[1] = 200;
    signals.moveTimesMs[2] = 200;
    EXPECT_FALSE(isSuspicious(signals)); // 3/10 fast
    signals.moveTimesMs[3] = 200;
    signals.moveTimesMs[4] = 200;
    signals.moveTimesMs[5] = 200;
    signals.moveTimesMs[6] = 200; // 7/10 fast
    EXPECT_TRUE(isSuspicious(signals));
}

TEST(FairPlay, AccuracyProxyCountsHangingAPieceAsBad)
{
    Board board = Board::fromStartPos();
    std::vector<std::string> safe = {"e4", "e5", "Bc4", "Nc6", "Qh5", "Nf6"};
    EXPECT_DOUBLE_EQ(accuracyOf(board, safe), 100.0);

    // 1. Nf3 h6 2. Ng5?? hxg5: white's Ng5 loses a knight to the reply;
    // the other three plies are safe.
    std::vector<std::string> hangKnight = {"Nf3", "h6", "Ng5", "hxg5"};
    EXPECT_DOUBLE_EQ(accuracyOf(board, hangKnight), 75.0);

    // Unparseable chains are never flagged (accuracy 0).
    EXPECT_DOUBLE_EQ(accuracyOf(board, {"not-a-move"}), 0.0);
    EXPECT_DOUBLE_EQ(accuracyOf(board, {}), 0.0);
}

TEST(FairPlay, EvaluateFlagsFastPerfectGameOnly)
{
    std::vector<std::string> sans = {"e4", "e5", "Nf3", "Nc6", "Bc4", "Bc5"};
    std::vector<std::int64_t> fast(10, 150);
    EXPECT_TRUE(evaluate("", Variant::Standard, sans, fast));
    std::vector<std::int64_t> slow(10, 5000);
    EXPECT_FALSE(evaluate("", Variant::Standard, sans, slow));
}

} // namespace
} // namespace chess::server::fairplay
