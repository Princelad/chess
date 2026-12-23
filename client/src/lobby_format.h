#pragma once

#include "ui/strings.h"

#include <chess/net/messages.h>

#include <cmath>
#include <sstream>
#include <string>

namespace chess::client::lobbyfmt {

// Shared "5+3 chess960" (or "unlimited") form for both lobby columns.
inline std::string terms(const std::string& timeControl,
                         const std::string& variant)
{
    std::string out = timeControl.empty()
        ? ui::strings::tr("unlimited") : timeControl;
    if (!variant.empty())
        out += " " + variant;
    return out;
}

inline std::string waitingLabel(const chess::net::LobbyPlayerMsg& row)
{
    return ui::strings::format("{0}  {1}  {2}",
        {row.name, std::to_string(std::lround(row.rating)),
         terms(row.timeControl, row.variant)});
}

inline std::string gameLabel(const chess::net::LobbyGameMsg& game)
{
    std::string out = ui::strings::format("{0} vs {1}  {2}",
        {game.whiteName, game.blackName,
         terms(game.timeControl, game.variant)});
    if (game.spectators > 0)
        out += ui::strings::format("  ({0} watching)",
            {std::to_string(game.spectators)});
    return out;
}

} // namespace chess::client::lobbyfmt
