#include <chess/db/game_store.h>

#include <chess/db/player_store.h>
#include <chess/net/messages.h>

#include <filesystem>
#include <random>
#include <string>

#include <gtest/gtest.h>

namespace chess::db {
namespace {

std::filesystem::path tempPath(const std::string& tag)
{
    static std::mt19937 rng(4321);
    std::string name = "chess_game_store_test_" + tag + "_" + std::to_string(rng());
    return std::filesystem::temp_directory_path() / name;
}

Game makeGame(const std::string& whiteName, const std::string& blackName)
{
    Game game;
    game.whiteName = whiteName;
    game.blackName = blackName;
    game.result = int(chess::net::GameResult::BlackWins);
    game.reason = int(chess::net::GameOverReason::Checkmate);
    game.sanMoves = "e4 e5 Nf3 Nc6 Bb5";
    game.playedAt = nowSeconds();
    return game;
}

TEST(GameStore, GuestGameRoundTrip)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    Game in = makeGame("Ada", "Bob");
    const auto id = games.insert(in);
    ASSERT_TRUE(id.has_value());
    EXPECT_GT(*id, 0);

    auto stored = games.byId(*id);
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->whiteName, "Ada");
    EXPECT_EQ(stored->blackName, "Bob");
    EXPECT_FALSE(stored->whiteId.has_value());
    EXPECT_FALSE(stored->blackId.has_value());
    EXPECT_EQ(stored->result, int(chess::net::GameResult::BlackWins));
    EXPECT_EQ(stored->reason, int(chess::net::GameOverReason::Checkmate));
    EXPECT_EQ(stored->sanMoves, "e4 e5 Nf3 Nc6 Bb5");
    EXPECT_EQ(stored->timeControl, "");
    EXPECT_EQ(stored->startFen, "");
    EXPECT_EQ(stored->playedAt, in.playedAt);
}

TEST(GameStore, RegisteredPlayersRoundTrip)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    GameStore games(db);

    const auto white = players.registerPlayer("Alice", "pw");
    const auto black = players.registerPlayer("Bob", "pw");
    ASSERT_TRUE(white.has_value() && black.has_value());

    Game in = makeGame("Alice", "Bob");
    in.whiteId = white->id;
    in.blackId = black->id;
    in.timeControl = "900+30"; // placeholder value until 11.1 presets exist
    in.startFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    in.variant = "kingofthehill";

    const auto id = games.insert(in);
    ASSERT_TRUE(id.has_value());
    auto stored = games.byId(*id);
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->whiteId, white->id);
    EXPECT_EQ(stored->blackId, black->id);
    EXPECT_EQ(stored->timeControl, "900+30");
    EXPECT_EQ(stored->startFen, in.startFen);
    EXPECT_EQ(stored->variant, "kingofthehill");
}

TEST(GameStore, UnknownPlayerIdViolatesForeignKey)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    Game in = makeGame("Ada", "Bob");
    in.whiteId = 998877; // no such account
    EXPECT_FALSE(games.insert(in).has_value());
}

TEST(GameStore, LatestOrdersNewestFirst)
{
    const auto path = tempPath("latest");
    {
        Database db;
        ASSERT_TRUE(db.open(path.string()));
        GameStore games(db);
        const auto id0 = games.insert(makeGame("One", "Two"));
        const auto id1 = games.insert(makeGame("Three", "Four"));
        const auto id2 = games.insert(makeGame("Five", "Six"));
        ASSERT_TRUE(id0 && id1 && id2);
    }
    Database db;
    ASSERT_TRUE(db.open(path.string()));
    GameStore games(db);

    auto recent = games.latest(2);
    ASSERT_EQ(recent.size(), 2u);
    EXPECT_EQ(recent[0].whiteName, "Five"); // newest first
    EXPECT_EQ(recent[1].whiteName, "Three");

    EXPECT_TRUE(games.latest(0).empty());
    std::filesystem::remove(path);
}

TEST(GameStore, LatestForPlayerFiltersBothColors)
{
    const auto path = tempPath("forplayer");
    {
        Database db;
        ASSERT_TRUE(db.open(path.string()));
        PlayerStore players(db);
        auto ada = players.registerPlayer("Ada", "pw");
        auto bob = players.registerPlayer("Bob", "pw");
        ASSERT_TRUE(ada && bob);

        GameStore games(db);
        auto asWhite = makeGame("Ada", "Bob");
        asWhite.whiteId = ada->id;
        asWhite.blackId = bob->id;
        auto asBlack = makeGame("Bob", "Ada");
        asBlack.whiteId = bob->id;
        asBlack.blackId = ada->id;
        auto other = makeGame("Eve", "Mallory");
        ASSERT_TRUE(games.insert(other).has_value());
        ASSERT_TRUE(games.insert(asWhite).has_value());
        ASSERT_TRUE(games.insert(asBlack).has_value());
    }
    Database db;
    ASSERT_TRUE(db.open(path.string()));
    PlayerStore players(db);
    GameStore games(db);
    const auto ada = players.byName("ada");
    ASSERT_TRUE(ada.has_value());

    auto hers = games.latestForPlayer(ada->id, 10);
    ASSERT_EQ(hers.size(), 2u);
    // Newest first: the game where she played black is stored later.
    EXPECT_EQ(hers[0].whiteName, "Bob");
    EXPECT_EQ(hers[1].whiteName, "Ada");

    EXPECT_TRUE(games.latestForPlayer(424242, 10).empty());
    EXPECT_TRUE(games.latestForPlayer(ada->id, 0).empty());
    std::filesystem::remove(path);
}

TEST(GameStore, LatestForNameMatchesEitherSeatCaseInsensitively)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    ASSERT_TRUE(games.insert(makeGame("Zed", "Amy")).has_value());
    ASSERT_TRUE(games.insert(makeGame("Bob", "zed")).has_value());
    ASSERT_TRUE(games.insert(makeGame("Eve", "Mallory")).has_value());

    auto zed = games.latestForName("ZED", 10);
    ASSERT_EQ(zed.size(), 2u);
    EXPECT_EQ(zed[0].whiteName, "Bob") << "newest first, black seat matches";
    EXPECT_EQ(zed[1].whiteName, "Zed");

    EXPECT_EQ(games.latestForName("zed", 1).size(), 1u);
    EXPECT_TRUE(games.latestForName("zed", 0).empty());
    EXPECT_TRUE(games.latestForName("", 10).empty());
    EXPECT_TRUE(games.latestForName("Nobody", 10).empty());
}

TEST(GameStore, MissingRowsReportedCleanly)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);
    EXPECT_FALSE(games.byId(424242).has_value());
}

// ── Opening explorer (21.1) ────────────────────────────────────────────────

namespace {
constexpr const char* StartKey =
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq -";
}

TEST(GameStore, ExplorerIndexesEveryPlyFromItsOwnPosition)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    ASSERT_TRUE(games.insert(makeGame("Ada", "Bob")).has_value());

    auto rows = games.explore(StartKey, 10);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].san, "e4");
    EXPECT_EQ(rows[0].games, 1);

    // After 1.e4 the reply was e5; the key rides the position, not the ply.
    const auto afterE4 = games.explore(
        "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3", 10);
    ASSERT_EQ(afterE4.size(), 1u);
    EXPECT_EQ(afterE4[0].san, "e5");
}

TEST(GameStore, ExplorerKeyIgnoresClockFields)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);
    ASSERT_TRUE(games.insert(makeGame("Ada", "Bob")).has_value());

    // Same position, different halfmove/fullmove counters: one key.
    EXPECT_EQ(games.explore(std::string(StartKey) + " 0 1", 10).size(), 1u);
    EXPECT_EQ(games.explore(std::string(StartKey) + " 17 42", 10).size(), 1u);
    EXPECT_TRUE(games.explore("", 10).empty());
    EXPECT_TRUE(games.explore("8/8/8/8/8/8/8/8 w - -", 10).empty());
}

TEST(GameStore, ExplorerAggregatesResultsAndMoverRating)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    GameStore games(db);

    const auto ada = players.registerPlayer("Ada", "pw");
    const auto bob = players.registerPlayer("Bob", "pw");
    ASSERT_TRUE(ada.has_value() && bob.has_value());
    ASSERT_TRUE(db.exec("UPDATE players SET rating = 1800.0 WHERE id = "
        + std::to_string(ada->id)));

    Game first = makeGame("Ada", "Bob");
    first.whiteId = ada->id;
    first.blackId = bob->id;
    first.result = int(chess::net::GameResult::WhiteWins);
    ASSERT_TRUE(games.insert(first).has_value());

    Game second = makeGame("Ada", "Bob");
    second.whiteId = ada->id;
    second.blackId = bob->id;
    second.result = int(chess::net::GameResult::Draw);
    ASSERT_TRUE(games.insert(second).has_value());

    auto rows = games.explore(StartKey, 10);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].games, 2);
    EXPECT_EQ(rows[0].whiteWins, 1);
    EXPECT_EQ(rows[0].draws, 1);
    EXPECT_EQ(rows[0].blackWins, 0);
    // The mover (white) reads the account's current rating.
    EXPECT_DOUBLE_EQ(rows[0].avgRating, 1800.0);
}

TEST(GameStore, ExplorerOrdersByGameCountAndHonoursLimit)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    Game d4 = makeGame("Ada", "Bob");
    d4.sanMoves = "d4 d5";
    ASSERT_TRUE(games.insert(d4).has_value());
    ASSERT_TRUE(games.insert(makeGame("Ada", "Bob")).has_value());
    ASSERT_TRUE(games.insert(makeGame("Ada", "Bob")).has_value());

    auto rows = games.explore(StartKey, 10);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].san, "e4") << "two games beat one";
    EXPECT_EQ(rows[1].san, "d4");
    EXPECT_EQ(games.explore(StartKey, 1).size(), 1u);
}

TEST(GameStore, ExplorerSkipsUnreplayableChainsButKeepsTheArchiveRow)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    Game junk = makeGame("Ada", "Bob");
    junk.sanMoves = "e4 Zx9";
    const auto id = games.insert(junk);
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(games.byId(*id).has_value());
    EXPECT_TRUE(games.explore(StartKey, 10).empty());
}

TEST(GameStore, ExplorerCountsOnlyStandardRulesGames)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    ASSERT_TRUE(games.insert(makeGame("Ada", "Bob")).has_value());

    // Chess960 shares the rules; a rule-changing variant at the same start
    // FEN must not pad standard stats.
    Game chess960 = makeGame("Ada", "Bob");
    chess960.variant = "chess960";
    chess960.sanMoves = "e4";
    ASSERT_TRUE(games.insert(chess960).has_value());

    Game antichess = makeGame("Ada", "Bob");
    antichess.variant = "antichess";
    antichess.sanMoves = "e4";
    ASSERT_TRUE(games.insert(antichess).has_value());

    auto rows = games.explore(StartKey, 10);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].games, 2);
}

TEST(GameStore, ExplorerIgnoresAbortedGames)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    Game aborted = makeGame("Ada", "Bob");
    aborted.result = int(chess::net::GameResult::Abort);
    ASSERT_TRUE(games.insert(aborted).has_value());

    EXPECT_TRUE(games.explore(StartKey, 10).empty());
}

TEST(GameStore, BackfillMoveIndexIsIdempotent)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    ASSERT_TRUE(games.insert(makeGame("Ada", "Bob")).has_value());
    // Simulate a row archived before the explorer existed.
    ASSERT_TRUE(db.exec("DELETE FROM game_moves"));

    EXPECT_EQ(games.backfillMoveIndex(), 1);
    EXPECT_EQ(games.backfillMoveIndex(), 0) << "already indexed games are skipped";
    ASSERT_EQ(games.explore(StartKey, 10).size(), 1u);
}

// Audit 13: the batched backfill walks past a full batch of unreplayable
// rows without losing the indexable game behind them.
TEST(GameStore, BackfillIndexesPastUnreplayableRows)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);

    for (int i = 0; i < 64; ++i) {
        Game junk = makeGame("Junk", "Row");
        junk.sanMoves = "e4 Zx9";
        ASSERT_TRUE(games.insert(junk).has_value());
    }
    ASSERT_TRUE(games.insert(makeGame("Cy", "Di")).has_value());
    ASSERT_TRUE(db.exec("DELETE FROM game_moves"));

    EXPECT_EQ(games.backfillMoveIndex(), 1);
    ASSERT_EQ(games.explore(StartKey, 10).size(), 1u);
}

} // namespace
} // namespace chess::db
