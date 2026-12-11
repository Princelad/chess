#pragma once

#include <algorithm>
#include <cmath>

namespace chess::client::tactics {

// ── Puzzle tactics rating (21.2) ────────────────────────────────────────────
// Pure Elo-style math; the screen owns Config persistence. One rated attempt
// per puzzle load keeps the update order independent of retries.

inline constexpr int kInitialRating = 1200;
inline constexpr int kRatingK = 32;
inline constexpr int kMinRating = 100;
inline constexpr int kMaxRating = 3000;

// Composed mate length is the only difficulty signal authored for every
// puzzle: mate-in-1 sits near a new player, mate-in-2 above them.
inline int puzzleDifficulty(int mateIn)
{
    return 900 + 500 * mateIn;
}

// Standard Elo expectation (same 400-point scale as the Glicko-2 ratings).
inline double expectedScore(int player, int opponent)
{
    return 1.0 / (1.0 + std::pow(10.0, (opponent - player) / 400.0));
}

inline int ratingAfter(int player, int opponent, bool solved,
    int k = kRatingK)
{
    const double score = solved ? 1.0 : 0.0;
    const double next = player + k * (score - expectedScore(player, opponent));
    return std::clamp(static_cast<int>(std::lround(next)), kMinRating,
        kMaxRating);
}

// Dashboard aggregation: rounded solve percentage, 0 with no attempts.
inline int accuracyPercent(int solved, int attempts)
{
    if (attempts <= 0)
        return 0;
    return std::clamp(
        static_cast<int>(100.0 * solved / attempts + 0.5), 0, 100);
}

} // namespace chess::client::tactics
