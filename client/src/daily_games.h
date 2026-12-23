#pragma once

// 22.4: pure helpers for the client daily-games screens (list ordering and
// row labels, SAN-chain replay, and the daily move/draw wire builders).
// No I/O and no widgets, so every rule here is headlessly testable.

#include "archive_pgn.h"
#include "ui/strings.h"

#include <chess/board.h>
#include <chess/fen.h>
#include <chess/move.h>
#include <chess/san.h>
#include <chess/variant.h>
#include <chess/net/messages.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace chess::client::dailygames {

struct Replay {
    chess::Board initialBoard;
    std::vector<chess::Move> moves;
    std::vector<std::string> sans;
};

inline bool isWaiting(const chess::net::DailyGameRowMsg& row)
{
    return !row.finished && row.blackName.empty();
}

inline bool isYourMove(const chess::net::DailyGameRowMsg& row)
{
    return !row.finished && row.yourTurn && !row.blackName.empty();
}

inline int yourOfferBy(const chess::net::DailyGameRowMsg& row)
{
    return row.yourColor == 0 ? 1 : 2;
}

inline bool isOwnDrawOffer(const chess::net::DailyGameRowMsg& row)
{
    return !row.finished && row.drawOfferBy != 0
        && row.drawOfferBy == yourOfferBy(row);
}

inline bool isOpponentDrawOffer(const chess::net::DailyGameRowMsg& row)
{
    return !row.finished && row.drawOfferBy != 0
        && row.drawOfferBy != yourOfferBy(row);
}

// Your move first, then other unfinished games (waiting / opponent's
// move), finished games last. Stable within each band so the server's
// newest-first order survives.
inline std::vector<chess::net::DailyGameRowMsg> sortRows(
    std::vector<chess::net::DailyGameRowMsg> rows)
{
    auto rank = [](const chess::net::DailyGameRowMsg& row) {
        if (row.finished) return 2;
        return isYourMove(row) ? 0 : 1;
    };
    std::stable_sort(rows.begin(), rows.end(),
        [&](const chess::net::DailyGameRowMsg& a,
            const chess::net::DailyGameRowMsg& b) {
            return rank(a) < rank(b);
        });
    return rows;
}

inline std::string deadlineIn(std::int64_t nowSec, std::int64_t deadline)
{
    using ui::strings::format;
    using ui::strings::tr;
    if (deadline <= nowSec) return tr("due now");
    const std::int64_t secs = deadline - nowSec;
    if (secs >= 86400)
        return format("{0}d {1}h left",
            {std::to_string(secs / 86400),
             std::to_string((secs % 86400) / 3600)});
    if (secs >= 3600)
        return format("{0}h {1}m left",
            {std::to_string(secs / 3600),
             std::to_string((secs % 3600) / 60)});
    return format("{0}m left", {std::to_string(secs / 60)});
}

inline std::string resultText(const chess::net::DailyGameRowMsg& row)
{
    using ui::strings::format;
    using ui::strings::tr;
    std::string out = format("{0} ({1})",
        {tr(archiveResultText(row.result)), archiveResultToken(row.result)});
    if (row.reason == static_cast<int>(chess::net::GameOverReason::Timeout))
        out += tr(" on time");
    else if (row.reason
             == static_cast<int>(chess::net::GameOverReason::Resignation))
        out += tr(" by resignation");
    else if (row.reason
             == static_cast<int>(chess::net::GameOverReason::AgreedDraw))
        out += tr(" by agreement");
    return out;
}

inline std::string rowLabel(const chess::net::DailyGameRowMsg& row,
                            std::int64_t nowSec)
{
    using ui::strings::format;
    using ui::strings::tr;
    std::string out = format("{0} vs {1}  {2}d  ",
        {row.whiteName,
         row.blackName.empty() ? tr("open seat") : row.blackName,
         std::to_string(row.daysPerMove)});
    if (row.finished) {
        out += resultText(row);
    } else if (isWaiting(row)) {
        out += tr("waiting for opponent");
    } else if (isYourMove(row)) {
        out += tr("YOUR MOVE");
        if (row.nextDeadline > 0)
            out += "  " + deadlineIn(nowSec, row.nextDeadline);
    } else {
        out += tr("opponent's move");
        if (row.nextDeadline > 0)
            out += "  " + deadlineIn(nowSec, row.nextDeadline);
    }
    if (isOwnDrawOffer(row))
        out += "  " + tr("draw offered");
    else if (isOpponentDrawOffer(row))
        out += "  " + tr("DRAW OFFER");
    return out;
}

// Replays the full SAN chain from the start position (with the row's
// variant stamped). Any unparsable token or FEN refuses the WHOLE chain;
// the server only stores chains its own replay accepted.
inline std::optional<Replay> buildReplay(const chess::net::DailyStateMsg& state)
{
    Replay replay;
    if (state.startFen.empty()) {
        replay.initialBoard = chess::Board::fromStartPos();
    } else {
        auto parsed = chess::fromFen(state.startFen);
        if (!parsed.has_value())
            return std::nullopt;
        replay.initialBoard = *parsed;
    }
    replay.initialBoard.setVariant(
        chess::variantFromTag(state.row.variant)
            .value_or(chess::Variant::Standard));

    chess::Board running = replay.initialBoard;
    std::istringstream in(state.sanMoves);
    std::string san;
    while (in >> san) {
        auto move = chess::san::fromSan(running, san);
        if (!move.has_value())
            return std::nullopt;
        replay.moves.push_back(*move);
        replay.sans.push_back(san);
        running.makeMove(*move);
    }
    return replay;
}

// Digits-only positive id (leading zeros tolerated), capped so the value
// cannot overflow int64.
inline std::optional<std::int64_t> parseGameId(std::string_view text)
{
    if (text.empty() || text.size() > 18)
        return std::nullopt;
    std::int64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9')
            return std::nullopt;
        value = value * 10 + (c - '0');
    }
    if (value <= 0)
        return std::nullopt;
    return value;
}

inline chess::net::DailyMoveMsg moveMessage(std::int64_t id,
                                            const chess::Board& board,
                                            const chess::Move& move)
{
    return chess::net::DailyMoveMsg{id, chess::san::toSan(board, move)};
}

inline chess::net::DailyDrawAnswerMsg drawAnswerMessage(std::int64_t id,
                                                        bool accept)
{
    return chess::net::DailyDrawAnswerMsg{id, accept};
}

} // namespace chess::client::dailygames
