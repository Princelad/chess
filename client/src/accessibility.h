#pragma once

namespace chess::client::accessibility {

// 23.3 UI scale cycles 100/125/150%; the logical 960x640 view scales into
// the resized window, so the existing layout composer stays untouched.
inline constexpr int kUiScalePresets[] = { 100, 125, 150 };
inline constexpr int kUiScaleCount = 3;

inline constexpr int normalizeUiScale(int percent)
{
    for (int preset : kUiScalePresets)
        if (preset == percent) return percent;
    return 100;
}

inline constexpr int cycleUiScale(int current, int dir)
{
    int idx = 0;
    for (int i = 0; i < kUiScaleCount; ++i)
        if (kUiScalePresets[i] == normalizeUiScale(current)) { idx = i; break; }
    idx = (idx + dir) % kUiScaleCount;
    if (idx < 0) idx += kUiScaleCount;
    return kUiScalePresets[idx];
}

inline constexpr unsigned scaledExtent(unsigned logical, int percent)
{
    return static_cast<unsigned>(
        (static_cast<unsigned long long>(logical)
         * static_cast<unsigned long long>(normalizeUiScale(percent)) + 50) / 100);
}

} // namespace chess::client::accessibility
