#pragma once

#include "config.h"
#include "ui/spinner.h"

#include <cmath>

namespace chess::client::motion {

// 23.3 reduced motion overrides the per-feature animation switches without
// changing them, so turning it back off restores the user's saved choices.
inline bool reduced(const Config& config)
{
    return config.getBool("accessibility.reduced_motion", false);
}

inline bool movesEnabled(const Config& config)
{
    return config.getBool("animation.enabled", true) && !reduced(config);
}

inline bool entranceEnabled(const Config& config)
{
    return config.getBool("animation.entrance", false) && !reduced(config);
}

// A reduced-motion spinner holds the head tick at phase 0 instead of
// rotating; the dot holds full opacity instead of pulsing.
inline float spinnerPhase(bool reducedMotion, float elapsedSec)
{
    return reducedMotion ? 0.f : elapsedSec / ui::spinner::SweepSec;
}

inline float thinkingDotAlpha(bool reducedMotion, float pulseSec)
{
    if (reducedMotion) return 1.f;
    const float phase = std::fmod(pulseSec * 2.5f, 2.f);
    return 0.55f + 0.45f * (0.5f - 0.5f * std::cos(phase * 3.14159265f));
}

} // namespace chess::client::motion
