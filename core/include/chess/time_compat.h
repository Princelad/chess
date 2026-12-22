#pragma once

#include <ctime>

namespace chess::time_compat {

// POSIX *_r on Unix; Windows (MSVC and MinGW) exposes the bounds-checked
// *_s variants with a different argument order/return convention.
inline bool localTime(std::time_t t, std::tm& out)
{
#if defined(_WIN32)
    return ::localtime_s(&out, &t) == 0;
#else
    return ::localtime_r(&t, &out) != nullptr;
#endif
}

inline bool gmTime(std::time_t t, std::tm& out)
{
#if defined(_WIN32)
    return ::gmtime_s(&out, &t) == 0;
#else
    return ::gmtime_r(&t, &out) != nullptr;
#endif
}

} // namespace chess::time_compat
