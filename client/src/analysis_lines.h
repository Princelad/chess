#pragma once

#include <chess/board.h>
#include <chess/san.h>
#include <chess/uci_move.h>

#include <string>
#include <vector>

namespace chess::client::analysis_lines {

constexpr int kMultiPv = 3;   // engine option value for the analysis screen
constexpr int kMaxLines = 8;  // highest multipv index accepted from the engine

struct SanToken {
    std::string san;
    std::string uci;
};

// Replays a UCI PV on the given position; junk tokens stop the line so a
// stale or partial engine line degrades to its valid prefix.
inline std::vector<SanToken> sanLine(const Board& board,
                                     const std::vector<std::string>& pv)
{
    std::vector<SanToken> out;
    Board scratch = board;
    for (const std::string& token : pv) {
        auto move = chess::fromUci(scratch, token);
        if (!move) break;
        out.push_back({chess::san::toSan(scratch, *move), token});
        scratch.makeMove(*move);
    }
    return out;
}

} // namespace chess::client::analysis_lines
