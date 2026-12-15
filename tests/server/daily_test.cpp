#include "../../server/src/daily.h"

#include <chess/db/daily_store.h>
#include <chess/db/player_store.h>

#include <filesystem>
#include <random>
#include <string>

#include <gtest/gtest.h>

namespace chess::server {
namespace {

std::filesystem::path tempPath(const std::string& tag)
{
    static std::mt19937 rng(9876);
    std::string name = "chess_daily_test_" + tag + "_" + std::to_string(rng());
    return std::filesystem::temp_directory_path() / name;
}

struct Fixture {
    chess::db::Database db;
    chess::db::PlayerStore players{db};
    chess::db::DailyStore store{db};
    chess::db::Player alice;
    chess::db::Player bob;

    bool open(const std::string& path = ":memory:")
    {
        if (!db.open(path))
            return false;
        // A restart reopens accounts that already exist.
        auto a = players.byName("Alice");
        if (!a)
            a = players.registerPlayer("Alice", "pw");
        auto b = players.byName("Bob");
        if (!b)
            b = players.registerPlayer("Bob", "pw");
        if (!a || !b)
            return false;
        alice = *a;
        bob = *b;
        return true;
    }
};

DailyCreateRequest request(std::int64_t whiteId, std::int64_t blackId)
{
    DailyCreateRequest req;
    req.whiteName = "Alice";
    req.blackName = "Bob";
    req.whiteId = whiteId;
    req.blackId = blackId;
    req.daysPerMove = 1;
    return req;
}

TEST(DailyManager, CreateValidatesAccountsTermsAndFen)
{
    Fixture f;
    ASSERT_TRUE(f.open());
    DailyManager manager(f.store, &f.players);

    std::string error;
    EXPECT_FALSE(manager.create(request(0, f.bob.id), 0, &error).has_value());
    EXPECT_FALSE(error.empty());

    auto req = request(f.alice.id, f.bob.id);
    req.daysPerMove = 0;
    EXPECT_FALSE(manager.create(req, 0).has_value());

    req = request(f.alice.id, f.bob.id);
    req.daysPerMove = 15; // past the wire's 1..14 range
    EXPECT_FALSE(manager.create(req, 0).has_value());

    req = request(f.alice.id, f.bob.id);
    req.startFen = "not a fen";
    EXPECT_FALSE(manager.create(req, 0).has_value());

    req = request(f.alice.id, f.bob.id);
    const auto id = manager.create(req, 0);
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(manager.openCount(), 1u);
    const auto row = f.store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_TRUE(row->rated);
    EXPECT_EQ(row->nextDeadline, 86400);
}

TEST(DailyManager, PlaysAlternatingMovesAndRefusesJunk)
{
    Fixture f;
    ASSERT_TRUE(f.open());
    DailyManager manager(f.store, &f.players);
    const auto id = manager.create(request(f.alice.id, f.bob.id), 100);
    ASSERT_TRUE(id.has_value());

    EXPECT_EQ(manager.playMove(*id, f.alice.id, "e4", 200),
              DailyMoveResult::Ok);
    EXPECT_EQ(manager.playMove(*id, f.alice.id, "e5", 300),
              DailyMoveResult::NotYourTurn);
    EXPECT_EQ(manager.playMove(*id, f.bob.id, "Zz9", 300),
              DailyMoveResult::IllegalMove);
    EXPECT_EQ(manager.playMove(*id, f.bob.id, "e5", 400),
              DailyMoveResult::Ok);

    const auto row = f.store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_EQ(row->sanMoves, "e4 e5");
    EXPECT_EQ(row->lastMoveAt, 400);
    EXPECT_EQ(row->nextDeadline, 400 + 86400);
    EXPECT_FALSE(row->finished);
    EXPECT_EQ(manager.playMove(999, f.alice.id, "d4", 500),
              DailyMoveResult::NotFound);
}

TEST(DailyManager, RestartRecoveryResumesChain)
{
    const auto path = tempPath("restart");
    std::filesystem::remove(path);
    std::int64_t aliceId = 0;
    std::int64_t bobId = 0;
    std::int64_t gameId = 0;
    {
        Fixture f;
        ASSERT_TRUE(f.open(path.string()));
        aliceId = f.alice.id;
        bobId = f.bob.id;
        DailyManager manager(f.store, &f.players);
        const auto id = manager.create(request(aliceId, bobId), 1000);
        ASSERT_TRUE(id.has_value());
        gameId = *id;
        ASSERT_EQ(manager.playMove(gameId, aliceId, "e4", 2000),
                  DailyMoveResult::Ok);
    }
    {
        Fixture f;
        ASSERT_TRUE(f.open(path.string()));
        ASSERT_EQ(f.alice.id, aliceId);
        DailyManager manager(f.store, &f.players);
        EXPECT_EQ(manager.load(), 1);
        EXPECT_EQ(manager.openCount(), 1u);
        EXPECT_EQ(manager.playMove(gameId, bobId, "e5", 3000),
                  DailyMoveResult::Ok);
        const auto row = f.store.byId(gameId);
        ASSERT_TRUE(row.has_value());
        EXPECT_EQ(row->sanMoves, "e4 e5");
    }
    std::filesystem::remove(path);
}

TEST(DailyManager, CheckmateFinishesAndRatesDailyClass)
{
    Fixture f;
    ASSERT_TRUE(f.open());
    DailyManager manager(f.store, &f.players);
    const auto id = manager.create(request(f.alice.id, f.bob.id), 0);
    ASSERT_TRUE(id.has_value());

    ASSERT_EQ(manager.playMove(*id, f.alice.id, "f3", 10), DailyMoveResult::Ok);
    ASSERT_EQ(manager.playMove(*id, f.bob.id, "e5", 20), DailyMoveResult::Ok);
    ASSERT_EQ(manager.playMove(*id, f.alice.id, "g4", 30), DailyMoveResult::Ok);
    ASSERT_EQ(manager.playMove(*id, f.bob.id, "Qh4#", 40), DailyMoveResult::Ok);

    const auto row = f.store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_TRUE(row->finished);
    EXPECT_EQ(row->result, int(chess::net::GameResult::BlackWins));
    EXPECT_EQ(row->reason, int(chess::net::GameOverReason::Checkmate));
    EXPECT_EQ(row->sanMoves, "f3 e5 g4 Qh4#");
    EXPECT_EQ(manager.openCount(), 0u);
    EXPECT_TRUE(f.store.openGames().empty());

    const auto whiteDaily = f.players.classRatingFor(f.alice.id, "1d");
    const auto blackDaily = f.players.classRatingFor(f.bob.id, "1d");
    ASSERT_TRUE(whiteDaily.has_value());
    ASSERT_TRUE(blackDaily.has_value());
    EXPECT_LT(whiteDaily->rating, 1500.0);
    EXPECT_GT(blackDaily->rating, 1500.0);
    EXPECT_EQ(whiteDaily->losses, 1);
    EXPECT_EQ(blackDaily->wins, 1);

    // A move after the finish is refused and never revives the game.
    EXPECT_EQ(manager.playMove(*id, f.alice.id, "Nf3", 50),
              DailyMoveResult::NotFound);
}

TEST(DailyManager, SweepFlagsTheSideToMove)
{
    Fixture f;
    ASSERT_TRUE(f.open());
    DailyManager manager(f.store, &f.players);
    const auto id = manager.create(request(f.alice.id, f.bob.id), 0);
    ASSERT_TRUE(id.has_value());
    ASSERT_EQ(manager.playMove(*id, f.alice.id, "e4", 10),
              DailyMoveResult::Ok);

    const auto deadline = f.store.byId(*id)->nextDeadline;
    EXPECT_EQ(manager.sweep(deadline - 1), 0);
    EXPECT_EQ(manager.openCount(), 1u);

    EXPECT_EQ(manager.sweep(deadline), 1);
    EXPECT_EQ(manager.openCount(), 0u);
    const auto row = f.store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_TRUE(row->finished);
    // Black was to move when the clock lapsed.
    EXPECT_EQ(row->result, int(chess::net::GameResult::WhiteWins));
    EXPECT_EQ(row->reason, int(chess::net::GameOverReason::Timeout));

    const auto whiteDaily = f.players.classRatingFor(f.alice.id, "1d");
    const auto blackDaily = f.players.classRatingFor(f.bob.id, "1d");
    ASSERT_TRUE(whiteDaily.has_value());
    ASSERT_TRUE(blackDaily.has_value());
    EXPECT_EQ(whiteDaily->wins, 1);
    EXPECT_EQ(blackDaily->losses, 1);
}

TEST(DailyManager, MultiDayDeadlineAndSweepUseWholeDays)
{
    Fixture f;
    ASSERT_TRUE(f.open());
    DailyManager manager(f.store, &f.players);
    auto req = request(f.alice.id, f.bob.id);
    req.daysPerMove = 3; // the "3d" wire pacing
    const auto id = manager.create(req, 1000);
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(f.store.byId(*id)->nextDeadline, 1000 + 3 * 86400);

    ASSERT_EQ(manager.playMove(*id, f.alice.id, "e4", 5000),
              DailyMoveResult::Ok);
    const auto deadline = 5000 + 3 * 86400;
    EXPECT_EQ(f.store.byId(*id)->nextDeadline, deadline);

    // The pass flags exactly at the deadline, never a second before.
    EXPECT_EQ(manager.sweep(deadline - 1), 0);
    EXPECT_EQ(manager.sweep(deadline), 1);
    const auto row = f.store.byId(*id);
    ASSERT_TRUE(row.has_value());
    EXPECT_TRUE(row->finished);
    EXPECT_EQ(row->result, int(chess::net::GameResult::WhiteWins));
    EXPECT_EQ(row->reason, int(chess::net::GameOverReason::Timeout));
    EXPECT_EQ(row->nextDeadline, 0);
}

TEST(DailyManager, ConcurrentGamesKeepSeparateBoards)
{
    Fixture f;
    ASSERT_TRUE(f.open());
    DailyManager manager(f.store, &f.players);
    const auto first = manager.create(request(f.alice.id, f.bob.id), 0);
    const auto second = manager.create(request(f.alice.id, f.bob.id), 0);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(manager.openCount(), 2u);

    ASSERT_EQ(manager.playMove(*first, f.alice.id, "e4", 10),
              DailyMoveResult::Ok);
    ASSERT_EQ(manager.playMove(*second, f.alice.id, "d4", 10),
              DailyMoveResult::Ok);
    ASSERT_EQ(manager.playMove(*first, f.bob.id, "e5", 20),
              DailyMoveResult::Ok);
    ASSERT_EQ(manager.playMove(*second, f.bob.id, "d5", 20),
              DailyMoveResult::Ok);

    EXPECT_EQ(f.store.byId(*first)->sanMoves, "e4 e5");
    EXPECT_EQ(f.store.byId(*second)->sanMoves, "d4 d5");
}

TEST(DailyManager, CorruptStoredChainIsAbortedOnLoad)
{
    Fixture f;
    ASSERT_TRUE(f.open());
    chess::db::DailyGame row;
    row.whiteId = f.alice.id;
    row.blackId = f.bob.id;
    row.whiteName = "Alice";
    row.blackName = "Bob";
    row.daysPerMove = 3;
    row.rated = true;
    row.createdAt = 10;
    row.lastMoveAt = 10;
    row.nextDeadline = 10 + 3 * 86400;
    row.sanMoves = "e4 Zz9";
    const auto id = f.store.create(row);
    ASSERT_TRUE(id.has_value());

    DailyManager manager(f.store, &f.players);
    EXPECT_EQ(manager.load(), 0);
    EXPECT_EQ(manager.openCount(), 0u);
    EXPECT_TRUE(f.store.openGames().empty());
    const auto stored = f.store.byId(*id);
    ASSERT_TRUE(stored.has_value());
    EXPECT_TRUE(stored->finished);
    EXPECT_EQ(stored->result, int(chess::net::GameResult::Abort));
}

} // namespace
} // namespace chess::server
