#pragma once

#include <cstdlib>
#include <string>

namespace chess::test {

inline const char* mockEngineSuffix()
{
#if defined(_WIN32)
    return ".exe";
#else
    return ".py";
#endif
}

inline std::string mockEnginePath()
{
    const char* env = std::getenv("MOCK_ENGINE_PATH");
    if (env) return env;
    return std::string("mock_engine") + mockEngineSuffix();
}

// Audit mocks live beside the main mock (same directory).
inline std::string mockEngineSibling(const char* stem)
{
    const std::string base = mockEnginePath();
    const auto slash = base.find_last_of("/\\");
    const std::string dir =
        slash == std::string::npos ? std::string() : base.substr(0, slash + 1);
    return dir + stem + mockEngineSuffix();
}

} // namespace chess::test
