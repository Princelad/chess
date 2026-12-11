#include "puzzle_tactics.h"

#include <gtest/gtest.h>

using namespace chess::client;

TEST(PuzzleTactics, DifficultyByMateLength)
{
    EXPECT_EQ(tactics::puzzleDifficulty(1), 1400);
    EXPECT_EQ(tactics::puzzleDifficulty(2), 1900);
    EXPECT_EQ(tactics::puzzleDifficulty(0), 900);
}

TEST(PuzzleTactics, ExpectationIsSymmetric)
{
    EXPECT_DOUBLE_EQ(tactics::expectedScore(1200, 1200), 0.5);
    EXPECT_NEAR(tactics::expectedScore(1400, 1200)
                    + tactics::expectedScore(1200, 1400),
                1.0, 1e-12);
    EXPECT_GT(tactics::expectedScore(1400, 1200),
              tactics::expectedScore(1200, 1400));
}

TEST(PuzzleTactics, SolveRaisesAndFailLowers)
{
    EXPECT_EQ(tactics::ratingAfter(1200, 1400, true), 1224);
    EXPECT_EQ(tactics::ratingAfter(1200, 1400, false), 1192);
    EXPECT_GT(tactics::ratingAfter(1200, 1900, true),
              tactics::ratingAfter(1200, 1400, true));
}

TEST(PuzzleTactics, RatingStaysClamped)
{
    EXPECT_EQ(tactics::ratingAfter(tactics::kMinRating, 3000, false),
              tactics::kMinRating);
    EXPECT_EQ(tactics::ratingAfter(tactics::kMaxRating, 100, true),
              tactics::kMaxRating);
}

TEST(PuzzleTactics, CustomKScalesTheStep)
{
    const int small = tactics::ratingAfter(1200, 1400, true, 8);
    const int large = tactics::ratingAfter(1200, 1400, true, 64);
    EXPECT_LT(small, large);
}

TEST(PuzzleTactics, AccuracyPercentRounds)
{
    EXPECT_EQ(tactics::accuracyPercent(0, 0), 0);
    EXPECT_EQ(tactics::accuracyPercent(0, 5), 0);
    EXPECT_EQ(tactics::accuracyPercent(1, 3), 33);
    EXPECT_EQ(tactics::accuracyPercent(2, 3), 67);
    EXPECT_EQ(tactics::accuracyPercent(3, 3), 100);
}
