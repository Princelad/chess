#pragma once

#include <SFML/System/Vector2.hpp>

#include <algorithm>
#include <vector>

namespace chess::client::sparkline {

// Maps a newest-last rating series into a polyline inside the rect (19.3).
// Empty input draws nothing; a single point sits on the right edge; a flat
// series draws the vertical midline. Pure math so it is unit-tested
// headlessly (no RenderTarget).
inline std::vector<sf::Vector2f> points(const std::vector<double>& ratings,
    float x, float y, float w, float h)
{
    std::vector<sf::Vector2f> out;
    if (ratings.empty() || w <= 0.f || h <= 0.f)
        return out;
    double lo = ratings.front();
    double hi = ratings.front();
    for (double value : ratings) {
        lo = std::min(lo, value);
        hi = std::max(hi, value);
    }
    out.reserve(ratings.size());
    const auto count = static_cast<float>(ratings.size());
    for (std::size_t i = 0; i < ratings.size(); ++i) {
        const float px = ratings.size() == 1
            ? x + w
            : x + w * static_cast<float>(i) / (count - 1.f);
        const float py = hi > lo
            ? y + h - h * static_cast<float>((ratings[i] - lo) / (hi - lo))
            : y + h * 0.5f;
        out.push_back({px, py});
    }
    return out;
}

} // namespace chess::client::sparkline
