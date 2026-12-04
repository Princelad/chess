#pragma once

#include "match.h"

#include <cctype>
#include <string>

namespace chess::server {

// Case-insensitive seat-name match for spectate lookups (12.4): the same
// relaxation the account NOCASE checks use, so a typed "alice" finds
// "Alice" — a watcher should not lose a game over case.
inline bool spectateNameEquals(const std::string& a, const std::string& b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i]))
            != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

// Picks the match a SpectateMsg binds to. A non-empty name keeps the 12.4
// either-seat lookup (first match wins). The empty sentinel is 18.4's TV
// channel: the active match with the highest combined seat rating; ties
// keep match order, so the choice is deterministic for tests.
template <typename Matches>
Match* selectSpectateTarget(const Matches& matches, const std::string& name)
{
    Match* best = nullptr;
    double bestCombined = 0.0;
    for (const auto& match : matches) {
        if (!match || !match->isActive())
            continue;
        if (!name.empty()) {
            const auto white = match->seat(chess::Color::White);
            const auto black = match->seat(chess::Color::Black);
            if (spectateNameEquals(white.name, name)
                || spectateNameEquals(black.name, name))
                return match.get();
            continue;
        }
        const auto white = match->seat(chess::Color::White);
        const auto black = match->seat(chess::Color::Black);
        const double combined = white.rating + black.rating;
        if (best == nullptr || combined > bestCombined) {
            best = match.get();
            bestCombined = combined;
        }
    }
    return best;
}

} // namespace chess::server
