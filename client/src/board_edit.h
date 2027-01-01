#pragma once

#include <chess/board.h>
#include <chess/move.h>
#include <chess/movegen.h>
#include <chess/san.h>
#include <chess/variant.h>

#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace chess::client::boardedit {

// Trims ASCII whitespace and parses through Board::fromFen; a FEN carries no
// variant tag, so the caller's rules apply (same convention as studies).
inline std::optional<Board> parseFen(std::string_view text,
                                     Variant variant = Variant::Standard)
{
    auto isSpace = [](char c) {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    };
    while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);
    if (text.empty()) return std::nullopt;
    auto board = Board::fromFen(text);
    if (!board) return std::nullopt;
    board->setVariant(variant);
    return board;
}

// One free-play scratch line: a root position plus a validated move chain.
// Used by free play, explorer row clicks and Multi-PV previews on Analysis.
class Line {
public:
    void start(const Board& root)
    {
        active_ = true;
        root_ = root;
        board_ = root;
        moves_.clear();
        sans_.clear();
    }

    void clear()
    {
        active_ = false;
        root_ = Board::fromStartPos();
        board_ = root_;
        moves_.clear();
        sans_.clear();
    }

    bool play(const Move& move)
    {
        if (!active_) return false;
        const auto legal = generateLegalMoves(board_);
        bool found = false;
        for (const auto& m : legal) {
            if (m == move) {
                found = true;
                break;
            }
        }
        if (!found) return false;
        sans_.push_back(san::toSan(board_, move));
        moves_.push_back(move);
        board_.makeMove(move);
        return true;
    }

    bool undo()
    {
        if (moves_.empty()) return false;
        moves_.pop_back();
        sans_.pop_back();
        board_ = root_;
        for (const auto& m : moves_) board_.makeMove(m);
        return true;
    }

    void reset()
    {
        moves_.clear();
        sans_.clear();
        board_ = root_;
    }

    bool active() const { return active_; }
    bool atRoot() const { return moves_.empty(); }
    int size() const { return static_cast<int>(moves_.size()); }
    const Board& root() const { return root_; }
    const Board& board() const { return board_; }
    const std::vector<Move>& moves() const { return moves_; }
    const std::vector<std::string>& sans() const { return sans_; }

private:
    bool active_ = false;
    Board root_ = Board::fromStartPos();
    Board board_ = Board::fromStartPos();
    std::vector<Move> moves_;
    std::vector<std::string> sans_;
};

} // namespace chess::client::boardedit
