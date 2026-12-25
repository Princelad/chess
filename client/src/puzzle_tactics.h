#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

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

struct ThemeProgress {
    std::string theme;
    int solved = 0;
    int attempts = 0;

    int percent() const { return accuracyPercent(solved, attempts); }
};

// Per-theme config rows for the dashboard list, in the given theme order.
// `getInt(key, default)` matches Config::getInt so tests can inject a map.
template <typename GetInt>
inline std::vector<ThemeProgress> themeProgress(
    const std::vector<std::string>& themes, GetInt getInt)
{
    std::vector<ThemeProgress> rows;
    rows.reserve(themes.size());
    for (const auto& theme : themes) {
        const std::string base = "puzzle.theme." + theme;
        rows.push_back(ThemeProgress{theme,
            getInt(base + ".solved", 0), getInt(base + ".attempts", 0)});
    }
    return rows;
}

} // namespace chess::client::tactics
