#include "board_edit.h"

#include <chess/board.h>
#include <chess/movegen.h>
#include <chess/variant.h>

#include <gtest/gtest.h>

using namespace chess;
using namespace chess::client::boardedit;

TEST(BoardEdit, ParseFenTrimsAndStampsVariant)
{
    const std::string start = Board::fromStartPos().toFen();
    auto parsed = parseFen("  \t" + start + "\r\n", Variant::ThreeCheck);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->variant(), Variant::ThreeCheck);
    EXPECT_EQ(parsed->toFen(), start);
}

TEST(BoardEdit, ParseFenRefusesEmptyAndJunk)
{
    EXPECT_FALSE(parseFen("").has_value());
    EXPECT_FALSE(parseFen("   \n\t ").has_value());
    EXPECT_FALSE(parseFen("not-a-fen").has_value());
    EXPECT_FALSE(parseFen("8/8/8/8/8/8/8 w - - 0 1").has_value());
}

TEST(BoardEdit, LinePlaysLegalMovesAndRecordsSan)
{
    Line line;
    EXPECT_FALSE(line.active());
    EXPECT_TRUE(line.atRoot());
    EXPECT_EQ(line.size(), 0);

    line.start(Board::fromStartPos());
    ASSERT_TRUE(line.active());
    EXPECT_TRUE(line.atRoot());

    auto legal = generateLegalMoves(line.board());
    Move e2e4;
    for (const auto& m : legal)
        if (toUci(m) == "e2e4") e2e4 = m;
    ASSERT_TRUE(line.play(e2e4));
    EXPECT_EQ(line.size(), 1);
    EXPECT_EQ(line.sans().back(), "e4");
    EXPECT_EQ(line.board().sideToMove(), Color::Black);
    EXPECT_FALSE(line.atRoot());

    // An illegal move (same white pawn move again) is refused.
    EXPECT_FALSE(line.play(e2e4));
    EXPECT_EQ(line.size(), 1);
}

TEST(BoardEdit, LineUndoResetClearKeepRoot)
{
    const Board root = Board::fromStartPos();
    Line line;
    line.start(root);
    for (const std::string& uci : {"e2e4", "e7e5", "g1f3"}) {
        std::optional<Move> found;
        for (const auto& m : generateLegalMoves(line.board()))
            if (toUci(m) == uci) found = m;
        ASSERT_TRUE(found.has_value()) << uci;
        ASSERT_TRUE(line.play(*found)) << uci;
    }
    ASSERT_EQ(line.size(), 3);
    EXPECT_EQ(line.sans().size(), 3u);

    EXPECT_TRUE(line.undo());
    EXPECT_EQ(line.size(), 2);
    EXPECT_EQ(line.board().toFen(),
              std::string(Board::fromFen(
                  "rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w KQkq e6 0 2")
                  .value().toFen()));
    EXPECT_FALSE(line.undo() && line.undo() && line.undo());
    EXPECT_TRUE(line.atRoot());

    ASSERT_TRUE(line.play(*([] {
        Board b = Board::fromStartPos();
        std::vector<Move> moves = generateLegalMoves(b);
        for (const auto& m : moves)
            if (toUci(m) == "d2d4") return std::optional<Move>(m);
        return std::optional<Move>{};
    }())));
    EXPECT_EQ(line.size(), 1);

    line.reset();
    EXPECT_TRUE(line.active());
    EXPECT_TRUE(line.atRoot());
    EXPECT_TRUE(line.sans().empty());
    EXPECT_EQ(line.board().toFen(), root.toFen());

    line.clear();
    EXPECT_FALSE(line.active());
}

TEST(BoardEdit, LineRetainsPromotion)
{
    auto board = Board::fromFen("4k3/P7/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    Line line;
    line.start(*board);

    std::optional<Move> promo;
    for (const auto& m : generateLegalMoves(line.board()))
        if (m.isPromotion() && m.promotion == PieceType::Queen) promo = m;
    ASSERT_TRUE(promo.has_value());
    ASSERT_TRUE(line.play(*promo));
    EXPECT_EQ(line.sans().back(), "a8=Q+");
    const Piece p = line.board().pieceAt(squareOf(0, 7));
    EXPECT_EQ(p.type, PieceType::Queen);
    EXPECT_EQ(p.color, Color::White);
}
