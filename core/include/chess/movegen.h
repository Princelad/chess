#pragma once

#include <cstdint>
#include <vector>

#include <chess/board.h>
#include <chess/move.h>

namespace chess {

enum class MoveFilter { All, CapturesOnly };

enum class GameState { Ongoing, Checkmate, Stalemate, Draw, KingToCenter, ThreeChecks, AntichessWin };

std::vector<Move> generateMoves(const Board& board, MoveFilter filter = MoveFilter::All);
std::vector<Move> generateLegalMoves(const Board& board, MoveFilter filter = MoveFilter::All);

GameState evaluateGameState(const Board& board);

// Decisive variant result: the side that wins the evaluated position.
std::optional<Color> variantWinner(const Board& board);

bool threefoldRepetition(const Board& board);

bool fiftyMoveRule(const Board& board);

bool insufficientMaterial(const Board& board);

bool isAttacked(const Board& board, Square sq, Color byColor);
bool inCheck(const Board& board, Color color);

bool isLegalMove(const Board& board, const Move& m);

uint64_t perft(Board& board, int depth);

} // namespace chess
