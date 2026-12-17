#include "daily_games.h"

#include <chess/uci_move.h>

#include <gtest/gtest.h>

using namespace chess;
using namespace chess::client::dailygames;
namespace net = chess::net;

namespace {

net::DailyGameRowMsg makeRow(std::int64_t id, bool yourTurn, bool finished,
                             const std::string& black = "Bob")
{
    net::DailyGameRowMsg row;
    row.id = id;
    row.whiteName = "Ada";
    row.blackName = black;
    row.daysPerMove = 3;
    row.yourColor = 0;
    row.finished = finished;
    row.yourTurn = yourTurn;
    if (finished) {
        row.result = static_cast<int>(net::GameResult::WhiteWins);
        row.reason = static_cast<int>(net::GameOverReason::Checkmate);
    }
    return row;
}

} // namespace

TEST(DailyGames, SortPutsYourMoveFirstThenLiveThenFinishedStable)
{
    // Server order is newest-first; within each band it must survive.
    std::vector<net::DailyGameRowMsg> rows = {
        makeRow(1, false, true),
        makeRow(2, false, false),
        makeRow(3, true, false),
        makeRow(4, true, false),
        makeRow(5, false, true),
        makeRow(6, false, false, ""),
        makeRow(7, true, false),
    };
    const auto sorted = sortRows(rows);
    ASSERT_EQ(sorted.size(), rows.size());
    EXPECT_EQ(sorted[0].id, 3);
    EXPECT_EQ(sorted[1].id, 4);
    EXPECT_EQ(sorted[2].id, 7);
    EXPECT_EQ(sorted[3].id, 2);
    EXPECT_EQ(sorted[4].id, 6); // waiting game stays in the live band
    EXPECT_EQ(sorted[5].id, 1);
    EXPECT_EQ(sorted[6].id, 5);
}

TEST(DailyGames, RowLabelMarksYourMoveWaitingAndFinished)
{
    auto yourMove = makeRow(1, true, false);
    yourMove.nextDeadline = 1000 + 3 * 86400 + 2 * 3600; // 3d 2h from now
    EXPECT_NE(rowLabel(yourMove, 1000).find("YOUR MOVE"), std::string::npos);
    EXPECT_NE(rowLabel(yourMove, 1000).find("3d 2h left"), std::string::npos);

    auto waiting = makeRow(2, false, false, "");
    EXPECT_NE(rowLabel(waiting, 1000).find("waiting for opponent"),
              std::string::npos);
    EXPECT_EQ(rowLabel(waiting, 1000).find("YOUR MOVE"), std::string::npos);

    auto opponent = makeRow(3, false, false);
    EXPECT_NE(rowLabel(opponent, 1000).find("opponent's move"),
              std::string::npos);
    EXPECT_EQ(rowLabel(opponent, 1000).find("YOUR MOVE"), std::string::npos);

    auto finished = makeRow(4, false, true);
    EXPECT_NE(rowLabel(finished, 1000).find("White wins (1-0)"),
              std::string::npos);
}

TEST(DailyGames, RowLabelMarksDrawOffersBySeat)
{
    auto row = makeRow(1, true, false);
    row.drawOfferBy = 1; // White = ourColor 0
    EXPECT_TRUE(isOwnDrawOffer(row));
    EXPECT_FALSE(isOpponentDrawOffer(row));
    EXPECT_NE(rowLabel(row, 1000).find("draw offered"), std::string::npos);

    row.drawOfferBy = 2;
    EXPECT_TRUE(isOpponentDrawOffer(row));
    EXPECT_FALSE(isOwnDrawOffer(row));
    EXPECT_NE(rowLabel(row, 1000).find("DRAW OFFER"), std::string::npos);

    // Black seat flips the seat mapping.
    auto black = makeRow(2, true, false);
    black.yourColor = 1;
    black.drawOfferBy = 2;
    EXPECT_TRUE(isOwnDrawOffer(black));
}

TEST(DailyGames, BuildReplayChainsSanOverStartPosition)
{
    net::DailyStateMsg state;
    state.row = makeRow(1, false, false);
    state.sanMoves = "e4 e5 Nf3";
    auto replay = buildReplay(state);
    ASSERT_TRUE(replay.has_value());
    ASSERT_EQ(replay->sans.size(), 3u);
    ASSERT_EQ(replay->moves.size(), 3u);

    Board final = replay->initialBoard;
    for (const auto& move : replay->moves)
        final.makeMove(move);
    EXPECT_EQ(final.sideToMove(), Color::Black);
    EXPECT_EQ(final.pieceAt(squareOf(5, 2)),
              Piece::of(Color::White, PieceType::Knight));

    // Start position and variant are stamped onto the replay origin.
    net::DailyStateMsg chess960 = state;
    chess960.row.variant = "chess960";
    auto frc = buildReplay(chess960);
    ASSERT_TRUE(frc.has_value());
    EXPECT_EQ(frc->initialBoard.variant(), Variant::Chess960);
}

TEST(DailyGames, BuildReplayRefusesUnparsableChainWhole)
{
    net::DailyStateMsg state;
    state.row = makeRow(1, false, false);
    state.sanMoves = "e4 not-a-move e5";
    EXPECT_FALSE(buildReplay(state).has_value());

    net::DailyStateMsg badFen = state;
    badFen.startFen = "junk";
    EXPECT_FALSE(buildReplay(badFen).has_value());
}

TEST(DailyGames, ParseGameIdAcceptsPositiveDigitsOnly)
{
    EXPECT_EQ(parseGameId("42"), std::optional<std::int64_t>(42));
    EXPECT_EQ(parseGameId("007"), std::optional<std::int64_t>(7));
    EXPECT_FALSE(parseGameId("0").has_value());
    EXPECT_FALSE(parseGameId("").has_value());
    EXPECT_FALSE(parseGameId("-3").has_value());
    EXPECT_FALSE(parseGameId("12x").has_value());
    EXPECT_FALSE(parseGameId("1234567890123456789").has_value());
}

TEST(DailyGames, MoveMessageCarriesCanonicalSan)
{
    Board board = Board::fromStartPos();
    auto e4 = fromUci(board, "e2e4");
    ASSERT_TRUE(e4.has_value());
    const auto msg = moveMessage(11, board, *e4);
    EXPECT_EQ(msg.id, 11);
    EXPECT_EQ(msg.san, "e4");

    // Promotion SAN uses the '=' form the server accepts.
    auto promoBoard = Board::fromFen("8/4P2k/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(promoBoard.has_value());
    auto promote = fromUci(*promoBoard, "e7e8q");
    ASSERT_TRUE(promote.has_value());
    EXPECT_EQ(moveMessage(12, *promoBoard, *promote).san, "e8=Q");

    const auto decline = drawAnswerMessage(11, false);
    EXPECT_EQ(decline.id, 11);
    EXPECT_FALSE(decline.accept);
}
