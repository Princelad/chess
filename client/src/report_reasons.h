#pragma once

#include <array>
#include <cstddef>

namespace chess::client::report {

// 23.5: the fixed choices offered by the report UI. Wire values stay
// canonical ASCII English; screens translate them for display only.
inline constexpr std::array<const char*, 4> kReasons = {
    "Suspected fair play", "Stalling", "Abusive chat", "Other"};

inline constexpr int reasonCount()
{
    return static_cast<int>(kReasons.size());
}

inline int normalizeReason(int index)
{
    const int n = reasonCount();
    return ((index % n) + n) % n;
}

inline const char* reasonAt(int index)
{
    return kReasons[static_cast<std::size_t>(normalizeReason(index))];
}

inline int nextReason(int index)
{
    return (normalizeReason(index) + 1) % reasonCount();
}

} // namespace chess::client::report
