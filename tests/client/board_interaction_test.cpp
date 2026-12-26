#include "board_interaction.h"
#include "boardview.h"

#include <chess/move.h>
#include <chess/types.h>

#include <gtest/gtest.h>

namespace chess::client {
namespace {

TEST(BoardAnnotations, AddArrowDeduplicates)
{
    BoardAnnotations ann;
    ann.addArrow(0, 0, 1, 1);
    ann.addArrow(0, 0, 1, 1);
    EXPECT_EQ(ann.arrows().size(), 1u);
    EXPECT_FALSE(ann.empty());

    ann.addArrow(2, 2, 3, 3);
    EXPECT_EQ(ann.arrows().size(), 2u);
}

TEST(BoardAnnotations, ToggleCircleAddsThenRemoves)
{
    BoardAnnotations ann;
    ann.toggleCircle(4, 4);
    ASSERT_EQ(ann.circles().size(), 1u);
    EXPECT_EQ(ann.circles()[0], std::make_pair(4, 4));
    EXPECT_FALSE(ann.empty());

    ann.toggleCircle(4, 4);
    EXPECT_TRUE(ann.circles().empty());
    EXPECT_TRUE(ann.empty());
}

TEST(BoardAnnotations, ClearRemovesEverything)
{
    BoardAnnotations ann;
    ann.addArrow(0, 0, 7, 7);
    ann.toggleCircle(3, 3);
    ann.clear();
    EXPECT_TRUE(ann.empty());
    EXPECT_TRUE(ann.arrows().empty());
    EXPECT_TRUE(ann.circles().empty());
}

TEST(DragTracker, ThresholdTransitions)
{
    DragTracker drag(8.f);
    EXPECT_EQ(drag.phase(), DragPhase::Idle);

    drag.press(100.f, 100.f);
    EXPECT_EQ(drag.phase(), DragPhase::Tracking);

    drag.move(104.f, 102.f); // displacement ~4.5 < 8
    EXPECT_EQ(drag.phase(), DragPhase::Tracking);

    drag.move(110.f, 100.f); // displacement 10 >= 8
    EXPECT_EQ(drag.phase(), DragPhase::Dragging);
    EXPECT_TRUE(drag.isDragging());

    EXPECT_TRUE(drag.release());
    EXPECT_EQ(drag.phase(), DragPhase::Idle);
}

TEST(DragTracker, SimpleClickIsNotDrag)
{
    DragTracker drag(8.f);
    drag.press(50.f, 50.f);
    EXPECT_FALSE(drag.release());
    EXPECT_EQ(drag.phase(), DragPhase::Idle);
}

TEST(DragTracker, CancelResets)
{
    DragTracker drag(8.f);
    drag.press(0.f, 0.f);
    drag.move(30.f, 0.f);
    EXPECT_TRUE(drag.isDragging());
    drag.cancel();
    EXPECT_EQ(drag.phase(), DragPhase::Idle);
    EXPECT_FALSE(drag.isActive());
}

TEST(BoardView, PixelToSquareRoundTrip)
{
    BoardView unflipped(960.f, 640.f, Color::White);
    BoardView flipped(960.f, 640.f, Color::Black);

    for (int file = 0; file < 8; ++file) {
        for (int rank = 0; rank < 8; ++rank) {
            auto expected = std::make_pair(file, rank);
            EXPECT_EQ(unflipped.pixelToSquare(unflipped.squareCenter(file, rank)),
                      expected);
            EXPECT_EQ(flipped.pixelToSquare(flipped.squareCenter(file, rank)),
                      expected);
        }
    }
}

TEST(BoardView, TopLeftCornerMapsToA8Unflipped)
{
    BoardView unflipped(960.f, 640.f, Color::White);
    EXPECT_EQ(unflipped.pixelToSquare(unflipped.boardOrigin()),
              std::make_pair(0, 7));

    BoardView flipped(960.f, 640.f, Color::Black);
    EXPECT_EQ(flipped.pixelToSquare(flipped.boardOrigin()),
              std::make_pair(7, 0));
}

TEST(BoardView, ToggleFlipChangesMapping)
{
    BoardView view(960.f, 640.f, Color::White);
    EXPECT_EQ(view.isFlipped(), false);
    EXPECT_EQ(view.pixelToSquare(view.boardOrigin()), std::make_pair(0, 7));

    view.toggleFlipped();
    EXPECT_EQ(view.isFlipped(), true);
    EXPECT_EQ(view.pixelToSquare(view.boardOrigin()), std::make_pair(7, 0));

    view.toggleFlipped();
    EXPECT_EQ(view.isFlipped(), false);
    EXPECT_EQ(view.pixelToSquare(view.boardOrigin()), std::make_pair(0, 7));

    view.setFlipped(true);
    EXPECT_EQ(view.isFlipped(), true);
}

TEST(AutoQueenMove, ResolvesQueenCandidate)
{
    chess::Move mq(chess::squareOf(4, 6), chess::squareOf(4, 7),
                   chess::MoveFlag::Promotion);
    mq.promotion = PieceType::Queen;
    chess::Move mr(chess::squareOf(4, 6), chess::squareOf(4, 7),
                   chess::MoveFlag::Promotion);
    mr.promotion = PieceType::Rook;

    auto qm = autoQueenMove({ mr, mq });
    ASSERT_TRUE(qm.has_value());
    EXPECT_EQ(qm->promotion, PieceType::Queen);
}

TEST(AutoQueenMove, EmptyOrNoQueenReturnsNullopt)
{
    EXPECT_FALSE(autoQueenMove({}).has_value());

    chess::Move mr(chess::squareOf(4, 6), chess::squareOf(4, 7),
                   chess::MoveFlag::Promotion);
    mr.promotion = PieceType::Rook;
    EXPECT_FALSE(autoQueenMove({ mr }).has_value());
}

TEST(SelfCastleMove, FindsKingAlreadyOnLandingSquare)
{
    auto board = chess::Board::fromFen("8/8/8/8/8/8/8/6KR w K - 0 1");
    ASSERT_TRUE(board.has_value());
    auto move = selfCastleMove(*board, chess::squareOf(6, 0));
    ASSERT_TRUE(move.has_value());
    EXPECT_TRUE(move->isCastle());
    EXPECT_EQ(move->from, chess::squareOf(6, 0));
    EXPECT_EQ(move->to, chess::squareOf(6, 0));

    auto noRights = chess::Board::fromFen("8/8/8/8/8/8/8/6KR w - - 0 1");
    ASSERT_TRUE(noRights.has_value());
    EXPECT_FALSE(selfCastleMove(*noRights, chess::squareOf(6, 0)).has_value());
}

TEST(SelfCastleMove, NoSelfCastleForOrdinaryKing)
{
    auto board = chess::Board::fromStartPos();
    EXPECT_FALSE(selfCastleMove(board, chess::squareOf(4, 0)).has_value());
}

TEST(FindDropMove, ResolvesLegalDropAndRefusesBadSquares)
{
    auto board = chess::Board::fromStartPos();
    board.setVariant(chess::Variant::Crazyhouse);
    board.setPocketCount(Color::White, PieceType::Knight, 1);
    board.setPocketCount(Color::White, PieceType::Pawn, 1);

    auto knight = findDropMove(board, PieceType::Knight, 5, 2); // N@f3
    ASSERT_TRUE(knight.has_value());
    EXPECT_TRUE(knight->isDrop());
    EXPECT_EQ(knight->to, chess::squareOf(5, 2));
    EXPECT_EQ(knight->promotion, PieceType::Knight);

    // Pawns cannot drop on the first or eighth rank; occupied squares refuse.
    EXPECT_FALSE(findDropMove(board, PieceType::Pawn, 0, 0).has_value());
    EXPECT_FALSE(findDropMove(board, PieceType::Pawn, 4, 1).has_value());
    // A type with an empty pocket has no drop move.
    EXPECT_FALSE(findDropMove(board, PieceType::Queen, 5, 2).has_value());
}

} // namespace
} // namespace chess::client