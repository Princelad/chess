#include "puzzles.h"

#include <chess/fen.h>
#include <chess/movegen.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace chess::client {

std::optional<Puzzle> puzzleFromPgn(const chess::PgnGame& game)
{
    // The set is composed positions: without the FEN header this is a
    // regular game dump, not a puzzle.
    std::string startFen;
    for (const auto& [key, value] : game.headers) {
        if (key == "FEN" && !value.empty()) {
            startFen = value;
            break;
        }
    }
    if (startFen.empty() || game.moves.empty())
        return std::nullopt;

    auto startBoard = chess::Board::fromFen(startFen);
    if (!startBoard)
        return std::nullopt;

    // parsePgn already resolved the SAN chain against the FEN header, so an
    // admitted game holds a fully legal line from here; replaying it makes
    // the end position inspectable.
    chess::Board board = *startBoard;
    for (const auto& move : game.moves)
        board.makeMove(move);

    // A puzzle is always delivered: the line ends in checkmate and the
    // solver — the start position's side to move — played the final move.
    if (chess::evaluateGameState(board) != chess::GameState::Checkmate)
        return std::nullopt;

    Puzzle puzzle;
    puzzle.startFen = startFen;
    puzzle.solution = game.moves;
    puzzle.solverColor = startBoard->sideToMove();
    if (chess::opposite(board.sideToMove()) != puzzle.solverColor)
        return std::nullopt;

    for (const auto& [key, value] : game.headers) {
        if (key != "Theme" || value.empty())
            continue;
        if (std::find(puzzle.themes.begin(), puzzle.themes.end(), value)
            == puzzle.themes.end())
            puzzle.themes.push_back(value);
    }

    return puzzle;
}

std::vector<Puzzle> puzzlesFromPgn(const std::vector<chess::PgnGame>& games)
{
    std::vector<Puzzle> puzzles;
    puzzles.reserve(games.size());
    for (const auto& game : games) {
        if (auto puzzle = puzzleFromPgn(game))
            puzzles.push_back(std::move(*puzzle));
    }
    return puzzles;
}

std::vector<Puzzle> loadPuzzlesFromDirs(const std::vector<std::string>& dirs)
{
    for (const auto& dir : dirs) {
        std::ifstream file(dir + "puzzles.pgn");
        if (!file)
            continue;

        std::ostringstream buffer;
        buffer << file.rdbuf();

        return puzzlesFromPgn(chess::parsePgnMulti(buffer.str()));
    }
    return {};
}

std::vector<std::string> puzzleThemes(const std::vector<Puzzle>& puzzles)
{
    std::vector<std::string> themes;
    for (const auto& puzzle : puzzles)
        themes.insert(themes.end(), puzzle.themes.begin(), puzzle.themes.end());
    std::sort(themes.begin(), themes.end());
    themes.erase(std::unique(themes.begin(), themes.end()), themes.end());
    return themes;
}

std::vector<int> puzzleIndicesForTheme(const std::vector<Puzzle>& puzzles,
    const std::string& theme)
{
    std::vector<int> indices;
    for (int i = 0; i < static_cast<int>(puzzles.size()); ++i) {
        if (theme.empty()
            || std::find(puzzles[i].themes.begin(), puzzles[i].themes.end(),
                   theme)
                != puzzles[i].themes.end())
            indices.push_back(i);
    }
    return indices;
}

} // namespace chess::client
