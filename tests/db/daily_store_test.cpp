#include <chess/db/daily_store.h>

#include <chess/db/player_store.h>
#include <chess/net/messages.h>

#include <gtest/gtest.h>

namespace chess::db {
namespace {

DailyGame makeDaily(std::int64_t whiteId, std::int64_t blackId)
{
    DailyGame game;
    game.whiteId = whiteId;
    game.blackId = blackId;
    game.whiteName = "Alice";
    game.blackName = "Bob";
    game.daysPerMove = 3;
    game.rated = true;
    game.createdAt = 1000;
    game.lastMoveAt = 1000;
    game.nextDeadline = 1000 + 3 * 86400;
    return game;
}

TEST(DailyStore, RoundTripAndMoveTransaction)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    const auto white = players.registerPlayer("Alice", "pw");
    const auto black = players.registerPlayer("Bob", "pw");
    ASSERT_TRUE(white && black);

    DailyStore store(db);
    const auto id = store.create(makeDaily(white->id, black->id));
    ASSERT_TRUE(id.has_value());
    EXPECT_GT(*id, 0);

    auto row = store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_EQ(row->whiteId, white->id);
    EXPECT_EQ(row->blackId, black->id);
    EXPECT_EQ(row->whiteName, "Alice");
    EXPECT_EQ(row->blackName, "Bob");
    EXPECT_EQ(row->daysPerMove, 3);
    EXPECT_TRUE(row->rated);
    EXPECT_FALSE(row->finished);
    EXPECT_TRUE(row->sanMoves.empty());
    EXPECT_EQ(row->nextDeadline, 1000 + 3 * 86400);
    ASSERT_EQ(store.openGames().size(), 1u);

    DailyMoveWrite move;
    move.san = "e4";
    move.lastMoveAt = 2000;
    move.nextDeadline = 2000 + 3 * 86400;
    ASSERT_TRUE(store.recordMove(*id, move));
    row = store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_EQ(row->sanMoves, "e4");
    EXPECT_EQ(row->lastMoveAt, 2000);
    EXPECT_EQ(row->nextDeadline, 2000 + 3 * 86400);
    EXPECT_FALSE(row->finished);

    move = {"e5", 3000, 3000 + 3 * 86400, false, 0, 0};
    ASSERT_TRUE(store.recordMove(*id, move));
    EXPECT_EQ(store.byId(*id)->sanMoves, "e4 e5");

    ASSERT_TRUE(store.finish(*id,
        int(chess::net::GameResult::Draw),
        int(chess::net::GameOverReason::AgreedDraw)));
    row = store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_TRUE(row->finished);
    EXPECT_EQ(row->result, int(chess::net::GameResult::Draw));
    EXPECT_EQ(row->reason, int(chess::net::GameOverReason::AgreedDraw));
    EXPECT_EQ(row->nextDeadline, 0);
    EXPECT_EQ(row->sanMoves, "e4 e5");
    EXPECT_TRUE(store.openGames().empty());

    // A late move never revives (or rewrites) a finished game.
    move = {"Nf3", 4000, 4000 + 3 * 86400, false, 0, 0};
    EXPECT_FALSE(store.recordMove(*id, move));
    EXPECT_FALSE(store.finish(*id, int(chess::net::GameResult::WhiteWins),
        int(chess::net::GameOverReason::Checkmate)));
    EXPECT_EQ(store.byId(*id)->sanMoves, "e4 e5");
}

TEST(DailyStore, RecordMoveCanFinishInOneWrite)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    const auto white = players.registerPlayer("Alice", "pw");
    const auto black = players.registerPlayer("Bob", "pw");
    ASSERT_TRUE(white && black);

    DailyStore store(db);
    const auto id = store.create(makeDaily(white->id, black->id));
    ASSERT_TRUE(id.has_value());

    DailyMoveWrite mate;
    mate.san = "Qh4#";
    mate.lastMoveAt = 5000;
    mate.nextDeadline = 0;
    mate.finished = true;
    mate.result = int(chess::net::GameResult::BlackWins);
    mate.reason = int(chess::net::GameOverReason::Checkmate);
    ASSERT_TRUE(store.recordMove(*id, mate));

    const auto row = store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_TRUE(row->finished);
    EXPECT_EQ(row->result, int(chess::net::GameResult::BlackWins));
    EXPECT_EQ(row->reason, int(chess::net::GameOverReason::Checkmate));
    EXPECT_EQ(row->sanMoves, "Qh4#");
    EXPECT_EQ(row->nextDeadline, 0);
    EXPECT_TRUE(store.openGames().empty());
}

TEST(DailyStore, CreateRejectsUnknownPlayerId)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    DailyStore store(db);

    EXPECT_FALSE(store.create(makeDaily(9999, 9998)).has_value());
    EXPECT_FALSE(store.errorMessage().empty());
    EXPECT_FALSE(store.byId(42).has_value());

    DailyMoveWrite move;
    move.san = "e4";
    EXPECT_FALSE(store.recordMove(42, move));
}

} // namespace
} // namespace chess::db
