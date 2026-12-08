#include <gtest/gtest.h>

#include <chess/board.h>
#include <chess/movegen.h>
#include <chess/san.h>
#include <chess/variant.h>

using namespace chess;

namespace {

Board variantBoard(const char* fen, Variant variant)
{
    auto board = Board::fromFen(fen);
    EXPECT_TRUE(board.has_value()) << fen;
    if (!board.has_value())
        return Board::fromStartPos();
    board->setVariant(variant);
    return *board;
}

bool hasMove(const std::vector<Move>& moves, Square from, Square to)
{
    for (const auto& m : moves) {
        if (m.from == from && m.to == to)
            return true;
    }
    return false;
}

} // namespace

// ── Wire tags ───────────────────────────────────────────────────────────────

TEST(VariantTagTest, TagsRoundTrip)
{
    EXPECT_EQ(variantTag(Variant::Standard), "");
    EXPECT_EQ(variantFromTag(""), Variant::Standard);
    for (Variant v : {Variant::Chess960, Variant::KingOfTheHill,
                      Variant::ThreeCheck, Variant::Antichess,
                      Variant::Crazyhouse}) {
        auto parsed = variantFromTag(variantTag(v));
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(*parsed, v);
    }
}

TEST(VariantTagTest, UnknownTagIsRejected)
{
    EXPECT_FALSE(variantFromTag("kingofthehillx").has_value());
    EXPECT_FALSE(variantFromTag("Chess960").has_value());
    EXPECT_FALSE(variantFromTag("standard").has_value());
}

TEST(VariantTagTest, OnlyStandardAndChess960AreRated)
{
    EXPECT_TRUE(variantIsRated(Variant::Standard));
    EXPECT_TRUE(variantIsRated(Variant::Chess960));
    EXPECT_FALSE(variantIsRated(Variant::KingOfTheHill));
    EXPECT_FALSE(variantIsRated(Variant::ThreeCheck));
    EXPECT_FALSE(variantIsRated(Variant::Antichess));
    EXPECT_FALSE(variantIsRated(Variant::Crazyhouse));
}

TEST(VariantTagTest, DisplayNamesAndEngineSupport)
{
    EXPECT_EQ(variantDisplayName(Variant::KingOfTheHill), "King of the Hill");
    EXPECT_EQ(variantDisplayName(Variant::ThreeCheck), "Three-check");
    EXPECT_TRUE(variantEnginePlayable(Variant::Standard));
    EXPECT_TRUE(variantEnginePlayable(Variant::Chess960));
    EXPECT_FALSE(variantEnginePlayable(Variant::Antichess));
    EXPECT_FALSE(variantEnginePlayable(Variant::Crazyhouse));
}

// ── King of the Hill ────────────────────────────────────────────────────────

TEST(KingOfTheHillTest, KingLandingOnCenterWins)
{
    Board board = variantBoard("7k/8/8/8/8/3K4/8/8 w - - 0 1",
                               Variant::KingOfTheHill);
    auto m = san::fromSan(board, "Kd4");
    ASSERT_TRUE(m.has_value());
    board.makeMove(*m);

    EXPECT_EQ(evaluateGameState(board), GameState::KingToCenter);
    ASSERT_TRUE(variantWinner(board).has_value());
    EXPECT_EQ(*variantWinner(board), Color::White);
}

TEST(KingOfTheHillTest, MovingWithoutReachingCenterDoesNotWin)
{
    Board board = variantBoard("7k/7p/8/8/8/3K4/8/P7 w - - 0 1",
                               Variant::KingOfTheHill);
    auto m = san::fromSan(board, "Kc3");
    ASSERT_TRUE(m.has_value());
    board.makeMove(*m);

    EXPECT_EQ(evaluateGameState(board), GameState::Ongoing);
    EXPECT_FALSE(variantWinner(board).has_value());
}

TEST(KingOfTheHillTest, OnlyTheMoverCanWin)
{
    // Black's king sits on d5, but Black is not the side that just moved.
    Board board = variantBoard("7p/8/8/3k4/8/8/8/K7 w - - 0 1",
                               Variant::KingOfTheHill);
    auto m = san::fromSan(board, "Kb1");
    ASSERT_TRUE(m.has_value());
    board.makeMove(*m);

    EXPECT_EQ(evaluateGameState(board), GameState::Ongoing);
}

// ── Three-check ─────────────────────────────────────────────────────────────

TEST(ThreeCheckTest, ChecksAccumulatePerSide)
{
    Board board = variantBoard("7k/8/8/8/8/8/8/R6K w - - 0 1",
                               Variant::ThreeCheck);
    auto m = san::fromSan(board, "Ra8+");
    ASSERT_TRUE(m.has_value());
    board.makeMove(*m);

    EXPECT_EQ(board.checksDelivered(Color::White), 1);
    EXPECT_EQ(board.checksDelivered(Color::Black), 0);
    EXPECT_EQ(evaluateGameState(board), GameState::Ongoing);
}

TEST(ThreeCheckTest, ThirdCheckWins)
{
    Board board = variantBoard("7k/8/8/8/8/8/8/R6K w - - 0 1",
                               Variant::ThreeCheck);
    for (const char* san : {"Ra8+", "Kg7", "Ra7+", "Kg6", "Ra6+"}) {
        auto m = san::fromSan(board, san);
        ASSERT_TRUE(m.has_value()) << san;
        board.makeMove(*m);
    }

    EXPECT_EQ(board.checksDelivered(Color::White), 3);
    EXPECT_EQ(evaluateGameState(board), GameState::ThreeChecks);
    ASSERT_TRUE(variantWinner(board).has_value());
    EXPECT_EQ(*variantWinner(board), Color::White);
}

// ── Antichess ───────────────────────────────────────────────────────────────

TEST(AntichessTest, CapturesAreMandatory)
{
    Board board = variantBoard("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1",
                               Variant::Antichess);
    auto moves = generateLegalMoves(board);
    ASSERT_FALSE(moves.empty());
    for (const auto& m : moves) {
        EXPECT_TRUE(m.isCapture()) << toUci(m);
    }
    EXPECT_TRUE(hasMove(moves, squareOf(4, 3), squareOf(3, 4)));
}

TEST(AntichessTest, KingMayMoveIntoCheck)
{
    Board board = variantBoard("4r2k/8/8/8/8/8/8/4K3 w - - 0 1",
                               Variant::Antichess);
    auto moves = generateLegalMoves(board);
    EXPECT_TRUE(hasMove(moves, squareOf(4, 0), squareOf(4, 1)));
}

TEST(AntichessTest, CapturingTheKingLosesTheGame)
{
    // Losing chess is inverted: the side left with no pieces wins, so White
    // capturing the black king hands Black the game.
    Board board = variantBoard("4k3/8/8/8/8/8/8/4RK2 w - - 0 1",
                               Variant::Antichess);
    auto moves = generateLegalMoves(board);
    ASSERT_TRUE(hasMove(moves, squareOf(4, 0), squareOf(4, 7)));
    board.makeMove(move(squareOf(4, 0), squareOf(4, 7)));

    EXPECT_EQ(evaluateGameState(board), GameState::AntichessWin);
    ASSERT_TRUE(variantWinner(board).has_value());
    EXPECT_EQ(*variantWinner(board), Color::Black);
}

TEST(AntichessTest, CastlingIsNotOffered)
{
    Board board = Board::fromStartPos();
    board.setVariant(Variant::Antichess);
    for (const auto& m : generateLegalMoves(board)) {
        EXPECT_FALSE(m.isCastle()) << toUci(m);
    }
}

TEST(AntichessTest, CheckmateDoesNotEndTheGame)
{
    Board board = variantBoard(
        "rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3",
        Variant::Antichess);
    EXPECT_NE(evaluateGameState(board), GameState::Checkmate);
    EXPECT_NE(evaluateGameState(board), GameState::Stalemate);
}

TEST(AntichessTest, InsufficientMaterialIsNotADraw)
{
    Board board = variantBoard("7k/8/8/8/8/8/8/K7 w - - 0 1",
                               Variant::Antichess);
    EXPECT_NE(evaluateGameState(board), GameState::Draw);
}

TEST(VariantTagTest, CrazyhouseTagRoundTrips)
{
    EXPECT_EQ(variantTag(Variant::Crazyhouse), "crazyhouse");
    auto back = variantFromTag("crazyhouse");
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(*back, Variant::Crazyhouse);
    EXPECT_EQ(variantDisplayName(Variant::Crazyhouse), "Crazyhouse");
}

TEST(VariantTagTest, CrazyhouseIsUnratedAndEngineBlind)
{
    EXPECT_FALSE(variantIsRated(Variant::Crazyhouse));
    EXPECT_FALSE(variantEnginePlayable(Variant::Crazyhouse));
}

// ── Crazyhouse (20.3) ───────────────────────────────────────────────────────

TEST(CrazyhouseTest, DropsUseEveryEmptySquareAndSkipPawnRanks)
{
    Board board = variantBoard("4k3/8/8/8/8/8/8/4K3 w - - 0 1",
                               Variant::Crazyhouse);
    board.setPocketCount(Color::White, PieceType::Knight, 1);
    board.setPocketCount(Color::White, PieceType::Pawn, 1);

    int knightDrops = 0, pawnDrops = 0;
    for (const auto& m : generateLegalMoves(board)) {
        if (!m.isDrop()) continue;
        if (m.promotion == PieceType::Knight) ++knightDrops;
        if (m.promotion == PieceType::Pawn) {
            ++pawnDrops;
            EXPECT_NE((m.to >> 4) & 7, 0);
            EXPECT_NE((m.to >> 4) & 7, 7);
        }
        EXPECT_TRUE(board.isEmpty(m.to));
    }
    EXPECT_EQ(knightDrops, 62);  // every empty square (64 minus the two kings)
    EXPECT_EQ(pawnDrops, 48);    // 6 allowed ranks x 8 files
}

TEST(CrazyhouseTest, DropMustBlockACheckToBeLegal)
{
    Board board = variantBoard("k3r3/8/8/8/8/8/8/4K3 w - - 0 1",
                               Variant::Crazyhouse);
    board.setPocketCount(Color::White, PieceType::Rook, 1);

    int totalDrops = 0;
    for (const auto& m : generateLegalMoves(board)) {
        if (!m.isDrop()) continue;
        ++totalDrops;
        EXPECT_EQ(m.to & 7, 4);  // e-file only: e2..e7 block the check
    }
    EXPECT_EQ(totalDrops, 6);
}
TEST(CrazyhouseTest, PocketPiecesKeepTheGameAliveOnABareBoard)
{
    Board board = variantBoard("4k3/8/8/8/8/8/8/4K3 w - - 0 1",
                               Variant::Crazyhouse);
    EXPECT_EQ(evaluateGameState(board), GameState::Draw);  // nothing to drop
    board.setPocketCount(Color::White, PieceType::Rook, 1);
    EXPECT_EQ(evaluateGameState(board), GameState::Ongoing);
}
