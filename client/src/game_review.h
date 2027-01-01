#pragma once

#include "eval_harness.h"
#include "move_quality.h"

#include <chess/board.h>
#include <chess/move.h>

#include <string>
#include <vector>

namespace chess::client::review {

// Whole-game review state built from the valid prefix of a harness report.
// Streaming reports fill nodes sequentially; a move's class needs its before
// and after node, so only complete move pairs are classified until Done.
struct Snapshot
{
    quality::GameQuality quality;
    std::vector<signed char> classLayer; // -1 Good, else MoveClass ordinal
    std::vector<int> mistakes;           // plies, game order
    bool complete = false;
};

inline Snapshot build(const EvalReport& report, const Board& initialBoard,
                      const std::vector<chess::Move>& moves,
                      const std::vector<std::string>& sans,
                      const std::vector<bool>& bookFlags)
{
    Snapshot out;
    const std::size_t total = sans.size();
    if (total == 0 || report.nodes.size() != total
        || report.evals.size() != total || moves.size() != total)
        return out;

    int valid = 0;
    while (valid < static_cast<int>(total) && report.evals[valid].valid)
        ++valid;
    if (valid == 0) return out;

    const bool complete = valid == static_cast<int>(total);
    const int moveCount = complete ? valid : valid - 1;
    if (moveCount <= 0) return out;

    const auto sacrifices = quality::sacrificePlies(initialBoard, moves);
    quality::MoveEvalStream stream;
    if (complete) {
        stream = quality::streamFromReport(report, sans, sacrifices);
    } else {
        stream.reserve(static_cast<std::size_t>(moveCount));
        for (int i = 0; i < moveCount; ++i) {
            auto board = Board::fromFen(report.nodes[static_cast<std::size_t>(i)].fen);
            if (!board) return Snapshot{};
            quality::MoveEval move;
            move.mover = board->sideToMove();
            const NodeEval& own = report.evals[static_cast<std::size_t>(i)].eval;
            move.cpBefore = own.isMate
                ? (own.mateIn >= 0 ? quality::kMateCp : -quality::kMateCp)
                : own.scoreCp;
            move.cpAfter = quality::moverViewOf(
                report.evals[static_cast<std::size_t>(i + 1)]);
            move.isBest = !own.bestSan.empty()
                && own.bestSan == report.nodes[static_cast<std::size_t>(i)].san;
            if (static_cast<std::size_t>(i) < sacrifices.size())
                move.isSacrifice = sacrifices[static_cast<std::size_t>(i)];
            stream.push_back(move);
        }
    }
    if (static_cast<int>(stream.size()) != moveCount) return Snapshot{};
    for (int i = 0; i < moveCount; ++i) {
        if (static_cast<std::size_t>(i) < bookFlags.size())
            stream[static_cast<std::size_t>(i)].isBook =
                bookFlags[static_cast<std::size_t>(i)];
    }

    out.quality = quality::evaluateGame(stream);
    out.complete = complete;
    out.classLayer.resize(out.quality.moves.size(), -1);
    for (std::size_t i = 0; i < out.quality.moves.size(); ++i) {
        const auto klass = out.quality.moves[i].klass;
        if (klass != quality::MoveClass::Good)
            out.classLayer[i] = static_cast<signed char>(klass);
        if (klass == quality::MoveClass::Inaccuracy
            || klass == quality::MoveClass::Mistake
            || klass == quality::MoveClass::Blunder)
            out.mistakes.push_back(static_cast<int>(i));
    }
    return out;
}

// Target position after the previous/next mistake (mistakePly + 1), wrapping
// around the game; -1 when no mistakes exist.
inline int jumpMistake(const std::vector<int>& mistakes, int currentPly,
                       bool forward)
{
    if (mistakes.empty()) return -1;
    if (forward) {
        for (int ply : mistakes)
            if (ply + 1 > currentPly) return ply + 1;
        return mistakes.front() + 1;
    }
    for (auto it = mistakes.rbegin(); it != mistakes.rend(); ++it)
        if (*it + 1 < currentPly) return *it + 1;
    return mistakes.back() + 1;
}

} // namespace chess::client::review
