#pragma once

#include <algorithm>

namespace chess::client::canvas {

// Adaptive canvas metrics: height stays 640, width grows with window aspect
// past the 960 floor. Pure math so the headless suite can pin every edge.
struct Metrics {
    float width;
    float height;
    float scale;
};

inline Metrics forWindow(float pixelWidth, float pixelHeight)
{
    constexpr float BaseWidth = 960.f;
    constexpr float BaseHeight = 640.f;
    if (pixelWidth <= 0.f || pixelHeight <= 0.f)
        return { BaseWidth, BaseHeight, 1.f };
    const float width =
        std::max(BaseWidth, BaseHeight * pixelWidth / pixelHeight);
    const float scale =
        std::min(pixelWidth / width, pixelHeight / BaseHeight);
    return { width, BaseHeight, scale };
}

// Settings two-column grid: 80 px outer margins, 40 px gap.
struct SettingsColumns {
    float leftX;
    float rightX;
    float width;
};

inline SettingsColumns settingsColumns(float canvasWidth)
{
    constexpr float LeftX = 80.f;
    constexpr float Gap = 40.f;
    const float width = (canvasWidth - 2.f * LeftX - Gap) / 2.f;
    return { LeftX, LeftX + width + Gap, width };
}

// Hub: left zone fixed; right zone (440 px) anchored to the right margin.
struct HubZones {
    float leftX;
    float rightX;
};

inline HubZones hubZones(float canvasWidth)
{
    return { 40.f, std::max(480.f, canvasWidth - 40.f - 440.f) };
}

inline float centeredX(float containerWidth, float elementWidth)
{
    return (containerWidth - elementWidth) / 2.f;
}

inline float baseOffsetX(float canvasWidth)
{
    return centeredX(canvasWidth, 960.f);
}

} // namespace chess::client::canvas
