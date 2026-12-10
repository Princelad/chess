#pragma once

#include <chess/net/messages.h>

#include <cmath>
#include <sstream>
#include <string>

namespace chess::client::explorerfmt {

// One explorer row: SAN, game count, White/Draw/Black split, mover rating.
// Rows with no games cannot come out of the store, but the guard keeps a
// hand-built row from dividing by zero.
inline std::string rowLabel(const chess::net::ExplorerRowMsg& row)
{
    std::ostringstream out;
    out << row.san << "   " << row.games << " games";
    if (row.games > 0) {
        const long white = std::lround(100.0 * row.whiteWins / row.games);
        const long draws = std::lround(100.0 * row.draws / row.games);
        const long black = std::lround(100.0 * row.blackWins / row.games);
        out << "   " << white << "% / " << draws << "% / " << black << "%";
    }
    out << "   " << std::lround(row.avgRating);
    return out.str();
}

} // namespace chess::client::explorerfmt
