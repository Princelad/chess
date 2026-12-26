#pragma once

#include "ui/strings.h"

#include <cstddef>
#include <string>
#include <vector>

namespace chess::client::spectators {

// One-line watcher roster for the white seat card (12.4): the names joined
// with ", " under a localized "Watching: " prefix. Past `maxNamesChars`
// bytes the list collapses at a name boundary (or hard-cuts a single long
// name) and ends in "...". Empty input yields an empty string.
inline std::string spectatorLine(const std::vector<std::string>& names,
                                 std::size_t maxNamesChars = 22)
{
    if (names.empty())
        return {};
    std::string joined;
    for (const auto& name : names) {
        if (!joined.empty())
            joined += ", ";
        joined += name;
    }
    if (joined.size() > maxNamesChars) {
        const std::size_t keep = maxNamesChars > 3 ? maxNamesChars - 3 : 0;
        std::size_t cut = joined.rfind(", ", keep);
        if (cut == std::string::npos || cut == 0)
            cut = keep;
        joined = joined.substr(0, cut) + "...";
    }
    return ui::strings::format("Watching: {0}", {joined});
}

} // namespace chess::client::spectators
