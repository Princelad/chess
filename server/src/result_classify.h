#pragma once

#include <utility>

#include <chess/board.h>
#include <chess/movegen.h>
#include <chess/net/messages.h>

namespace chess::server {

// The one rules-to-wire mapping (22.1): a finished position becomes the
// reported result and reason. Shared by live matches and daily games so the
// two paths can never disagree about, say, who wins an antichess position.
inline std::pair<chess::net::GameResult, chess::net::GameOverReason>
classifyGameState(const chess::Board& board, chess::GameState state)
{
    switch (state) {
        case chess::GameState::Checkmate: {
            chess::Color loser = board.sideToMove();
            return {
                loser == chess::Color::White ? chess::net::GameResult::BlackWins
                                             : chess::net::GameResult::WhiteWins,
                chess::net::GameOverReason::Checkmate
            };
        }
        case chess::GameState::Stalemate:
            return {chess::net::GameResult::Draw, chess::net::GameOverReason::Stalemate};
        // Variant endings (20): the winning side is a rules fact of the
        // position, not the side to move — antichess inverts both.
        case chess::GameState::KingToCenter:
        case chess::GameState::ThreeChecks:
        case chess::GameState::AntichessWin: {
            const auto winner = chess::variantWinner(board);
            if (!winner.has_value())
                return {chess::net::GameResult::Abort, chess::net::GameOverReason::Abort};
            const auto result = *winner == chess::Color::White
                ? chess::net::GameResult::WhiteWins
                : chess::net::GameResult::BlackWins;
            const auto reason = state == chess::GameState::KingToCenter
                ? chess::net::GameOverReason::KingToCenter
                : state == chess::GameState::ThreeChecks
                    ? chess::net::GameOverReason::ThreeChecks
                    : chess::net::GameOverReason::AntichessWin;
            return {result, reason};
        }
        case chess::GameState::Draw:
            if (chess::fiftyMoveRule(board))
                return {chess::net::GameResult::Draw, chess::net::GameOverReason::FiftyMove};
            if (chess::threefoldRepetition(board))
                return {chess::net::GameResult::Draw, chess::net::GameOverReason::Repetition};
            if (chess::insufficientMaterial(board))
                return {chess::net::GameResult::Draw,
                        chess::net::GameOverReason::InsufficientMaterial};
            return {chess::net::GameResult::Draw, chess::net::GameOverReason::Abort};
        default:
            return {chess::net::GameResult::Abort, chess::net::GameOverReason::Abort};
    }
}

} // namespace chess::server
