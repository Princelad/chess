#pragma once

#include <chess/board.h>
#include <chess/fen.h>
#include <chess/san.h>
#include <chess/variant.h>

#include <cstdint>
#include <string>
#include <vector>

namespace chess::server::fairplay {

// 23.5 heuristic tunables. Flagged = high estimated accuracy AND a decisive
// majority of moves played suspiciously fast (engine/tablebase assistance
// shows up as instant moves that stay near-perfect). No automatic ban ever
// follows from this flag; an admin reviews `--reports`.
inline constexpr double kHighAccuracy = 92.0;
inline constexpr std::int64_t kFastMoveMs = 600;
inline constexpr double kFastMoveFraction = 0.7;
inline constexpr std::size_t kMinTimedMoves = 10;
// Material swing (pawn=1) counted as a bad move by the accuracy proxy.
inline constexpr int kBadMoveMaterialLoss = 3;

struct Signals {
    double accuracy = 0.0; // 0..100 estimated move accuracy
    std::vector<std::int64_t> moveTimesMs;
};

inline bool isSuspicious(const Signals& signals)
{
    if (signals.moveTimesMs.size() < kMinTimedMoves)
        return false;
    if (signals.accuracy < kHighAccuracy)
        return false;
    std::size_t fast = 0;
    for (std::int64_t ms : signals.moveTimesMs)
        if (ms >= 0 && ms < kFastMoveMs)
            ++fast;
    return static_cast<double>(fast)
        >= kFastMoveFraction * static_cast<double>(signals.moveTimesMs.size());
}

inline int pieceValue(PieceType type)
{
    switch (type) {
        case PieceType::Pawn:   return 1;
        case PieceType::Knight: return 3;
        case PieceType::Bishop: return 3;
        case PieceType::Rook:   return 5;
        case PieceType::Queen:  return 9;
        case PieceType::King:
        case PieceType::None:   return 0;
    }
    return 0;
}

inline int materialOf(const Board& board, Color side)
{
    int total = 0;
    for (int rank = 0; rank < 8; ++rank)
        for (int file = 0; file < 8; ++file) {
            const Piece piece = board.pieceAt(squareOf(file, rank));
            if (!piece.isNone() && piece.color == side && piece.type != PieceType::King)
                total += pieceValue(piece.type);
        }
    return total;
}

// Material-loss proxy accuracy over the SAN chain: one decision per ply
// (the mover's move plus the opponent's reply); a ply that leaves the mover
// down at least a piece after the reply is bad. 0 on an unparseable
// chain/empty game so junk is never flagged. Deliberately engine-free: the
// server has no eval table.
inline double accuracyOf(const Board& start,
                         const std::vector<std::string>& sans)
{
    if (sans.empty())
        return 0.0;
    Board board = start;
    const std::size_t decisions = sans.size();
    std::size_t bad = 0;
    for (std::size_t i = 0; i < sans.size(); ++i) {
        auto move = chess::san::fromSan(board, sans[i]);
        if (!move.has_value())
            return 0.0;
        const Color mover = board.sideToMove();
        const int before = materialOf(board, mover);
        board.makeMove(*move);
        if (i + 1 < sans.size()) {
            Board replyBoard = board;
            auto reply = chess::san::fromSan(replyBoard, sans[i + 1]);
            if (!reply.has_value())
                return 0.0;
            replyBoard.makeMove(*reply);
            if (before - materialOf(replyBoard, mover) >= kBadMoveMaterialLoss)
                ++bad;
        }
    }
    return 100.0 * static_cast<double>(decisions - bad)
        / static_cast<double>(decisions);
}

// Full archive-time slice: builds the starting board (stamping the variant),
// estimates accuracy and runs the outlier rule.
inline bool evaluate(const std::string& startFen, Variant variant,
                     const std::vector<std::string>& sans,
                     const std::vector<std::int64_t>& moveTimesMs)
{
    Board board = startFen.empty()
        ? Board::fromStartPos()
        : Board::fromFen(startFen).value_or(Board::fromStartPos());
    board.setVariant(variant);
    Signals signals;
    signals.accuracy = accuracyOf(board, sans);
    signals.moveTimesMs = moveTimesMs;
    return isSuspicious(signals);
}

} // namespace chess::server::fairplay
