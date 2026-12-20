#include <chess/db/moderation_store.h>

#include <chess/db/game_store.h>
#include <chess/db/player_store.h>

#include <gtest/gtest.h>

namespace chess::db {
namespace {

TEST(ModerationStore, ReportRoundTrip)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    const auto alice = players.registerPlayer("Alice", "pw");
    ASSERT_TRUE(alice.has_value());

    ModerationStore moderation(db);
    ASSERT_TRUE(moderation.addReport(alice->id, "Bob", 42, "engine suspected",
                                     1000));
    ASSERT_TRUE(moderation.addReport(std::nullopt, "Carol", 0, "stalling",
                                     2000));

    const auto rows = moderation.listReports();
    ASSERT_EQ(rows.size(), 2u);
    // Newest first.
    EXPECT_EQ(rows[0].reporter, "");
    EXPECT_EQ(rows[0].playerId, 0);
    EXPECT_EQ(rows[0].target, "Carol");
    EXPECT_EQ(rows[0].reason, "stalling");
    EXPECT_EQ(rows[0].createdAt, 2000);
    EXPECT_EQ(rows[1].playerId, alice->id);
    EXPECT_EQ(rows[1].reporter, "Alice");
    EXPECT_EQ(rows[1].target, "Bob");
    EXPECT_EQ(rows[1].gameId, 42);
    EXPECT_EQ(rows[1].reason, "engine suspected");
    EXPECT_EQ(rows[1].createdAt, 1000);
}

TEST(ModerationStore, BanRoundTripAndExpiry)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    PlayerStore players(db);
    const auto alice = players.registerPlayer("Alice", "pw");
    ASSERT_TRUE(alice.has_value());

    ModerationStore moderation(db);
    EXPECT_FALSE(moderation.isBanned(alice->id, 1000));
    EXPECT_FALSE(moderation.activeBan(alice->id, 1000).has_value());

    // Timed ban: active before `until`, expired at/after it.
    ASSERT_TRUE(moderation.banPlayer(alice->id, 5000, "cheating"));
    auto active = moderation.activeBan(alice->id, 4999);
    ASSERT_TRUE(active.has_value());
    EXPECT_EQ(active->name, "Alice");
    EXPECT_EQ(active->until, 5000);
    EXPECT_EQ(active->reason, "cheating");
    EXPECT_TRUE(moderation.isBanned(alice->id, 4999));
    EXPECT_FALSE(moderation.isBanned(alice->id, 5000));
    EXPECT_FALSE(moderation.isBanned(alice->id, 9000));

    // Replacement + permanent (until = 0 means no expiry).
    ASSERT_TRUE(moderation.banPlayer(alice->id, 0, "permanent"));
    auto permanent = moderation.activeBan(alice->id, 999999999);
    ASSERT_TRUE(permanent.has_value());
    EXPECT_EQ(permanent->until, 0);
    EXPECT_EQ(permanent->reason, "permanent");

    // Unknown account violates the FK.
    EXPECT_FALSE(moderation.banPlayer(987654, 0, "nobody"));
}

TEST(ModerationStore, FlaggedArchiveRowRoundTrip)
{
    Database db;
    ASSERT_TRUE(db.open(":memory:"));
    GameStore games(db);
    Game clean;
    clean.whiteName = "Ada";
    clean.blackName = "Bob";
    clean.sanMoves = "e4 e5";
    clean.playedAt = 100;
    Game flagged = clean;
    flagged.flagged = true;
    ASSERT_TRUE(games.insert(clean).has_value());
    const auto flaggedId = games.insert(flagged);
    ASSERT_TRUE(flaggedId.has_value());

    const auto rows = games.flagged(10);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].id, *flaggedId);
    EXPECT_TRUE(rows[0].flagged);
    auto storedClean = games.byId(*flaggedId - 1);
    ASSERT_TRUE(storedClean.has_value());
    EXPECT_FALSE(storedClean->flagged);
}

} // namespace
} // namespace chess::db
