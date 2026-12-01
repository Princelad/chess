#pragma once

#include <chess/net/messages.h>

#include <cmath>
#include <sstream>
#include <string>

namespace chess::client::lobbyfmt {

// Shared "5+3 chess960" (or "unlimited") form for both lobby columns.
inline std::string terms(const std::string& timeControl,
                         const std::string& variant)
{
    std::string out = timeControl.empty() ? "unlimited" : timeControl;
    if (!variant.empty())
        out += " " + variant;
    return out;
}

inline std::string waitingLabel(const chess::net::LobbyPlayerMsg& row)
{
    std::ostringstream out;
    out << row.name << "  " << std::lround(row.rating) << "  "
        << terms(row.timeControl, row.variant);
    return out.str();
}

inline std::string gameLabel(const chess::net::LobbyGameMsg& game)
{
    std::ostringstream out;
    out << game.whiteName << " vs " << game.blackName << "  "
        << terms(game.timeControl, game.variant);
    if (game.spectators > 0)
        out << "  (" << game.spectators << " watching)";
    return out.str();
}

} // namespace chess::client::lobbyfmt
