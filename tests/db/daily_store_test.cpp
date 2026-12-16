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

TEST(DailyStore, OpenSeatJoinStartsTheGame)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    const auto white = players.registerPlayer("Alice", "pw");
    const auto black = players.registerPlayer("Bob", "pw");
    ASSERT_TRUE(white && black);

    DailyStore store(db);
    DailyGame game = makeDaily(white->id, 0);
    game.blackId = std::nullopt;
    game.blackName.clear();
    game.rated = false;
    game.nextDeadline = 0;
    const auto id = store.create(game);
    ASSERT_TRUE(id.has_value());

    auto row = store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_FALSE(row->blackId.has_value());
    EXPECT_TRUE(row->blackName.empty());
    EXPECT_EQ(row->nextDeadline, 0);
    EXPECT_FALSE(row->rated);

    EXPECT_TRUE(store.join(*id, black->id, "Bob", true, 5000));
    row = store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_EQ(row->blackId, black->id);
    EXPECT_EQ(row->blackName, "Bob");
    EXPECT_TRUE(row->rated);
    EXPECT_EQ(row->nextDeadline, 5000);
    // The seat is taken now: a second join must not overwrite it.
    EXPECT_FALSE(store.join(*id, white->id, "Alice", true, 9000));
}

TEST(DailyStore, ListForPlayerFiltersBySeat)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    const auto alice = players.registerPlayer("Alice", "pw");
    const auto bob = players.registerPlayer("Bob", "pw");
    const auto carol = players.registerPlayer("Carol", "pw");
    ASSERT_TRUE(alice && bob && carol);

    DailyStore store(db);
    std::vector<std::int64_t> ids;
    ids.push_back(*store.create(makeDaily(alice->id, bob->id)));
    ids.push_back(*store.create(makeDaily(alice->id, carol->id)));
    ids.push_back(*store.create(makeDaily(bob->id, carol->id)));

    const auto aliceRows = store.listForPlayer(alice->id);
    ASSERT_EQ(aliceRows.size(), 2u);
    EXPECT_EQ(aliceRows[0].id, ids[1]); // newest first
    EXPECT_EQ(aliceRows[1].id, ids[0]);
    EXPECT_EQ(store.listForPlayer(bob->id).size(), 2u);
    EXPECT_EQ(store.listForPlayer(carol->id).size(), 2u);
    EXPECT_TRUE(store.listForPlayer(9999).empty());
}

TEST(DailyStore, DrawOfferPersistsAndClearsOnMove)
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
    EXPECT_EQ(store.byId(*id)->drawOfferBy, 0);

    ASSERT_TRUE(store.setDrawOffer(*id, 1, 7000));
    auto row = store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_EQ(row->drawOfferBy, 1);
    EXPECT_EQ(row->drawOfferAt, 7000);

    DailyMoveWrite move;
    move.san = "e4";
    move.lastMoveAt = 8000;
    move.nextDeadline = 9000;
    ASSERT_TRUE(store.recordMove(*id, move));
    row = store.byId(*id);
    EXPECT_EQ(row->drawOfferBy, 0);
    EXPECT_EQ(row->drawOfferAt, 0);

    ASSERT_TRUE(store.setDrawOffer(*id, 2, 10000));
    ASSERT_TRUE(store.finish(*id, int(chess::net::GameResult::Draw),
                             int(chess::net::GameOverReason::AgreedDraw)));
    row = store.byId(*id);
    EXPECT_EQ(row->drawOfferBy, 0);
    EXPECT_FALSE(store.setDrawOffer(*id, 1, 11000));
}

} // namespace
} // namespace chess::db
