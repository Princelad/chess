// Unit tests for the 18.3 Swiss core: half-point scoring, the pure pairing
// pass (score groups, no repeat, lowest-score bye) and the join-window ->
// rounds -> final-table lifecycle.
#include <gtest/gtest.h>

#include <algorithm>
#include <set>

#include "swiss.h"

using namespace chess::server;
using chess::net::GameResult;

namespace {

SwissEntrant row(std::int64_t id, const std::string& name, int points,
                 bool inGame = false)
{
    SwissEntrant r;
    r.id = id;
    r.name = name;
    // Points are half-points: W=2, D=1, bye=2 (same wire encoding as arena).
    r.wins = points / 2;
    r.draws = points % 2;
    r.inGame = inGame;
    return r;
}

std::set<std::pair<std::int64_t, std::int64_t>>
pairIds(const std::vector<SwissEntrant>& idle, const SwissPairing& pairing)
{
    std::set<std::pair<std::int64_t, std::int64_t>> ids;
    for (const auto& [l, r] : pairing.pairs) {
        auto a = idle[l].id;
        auto b = idle[r].id;
        if (a > b) std::swap(a, b);
        ids.emplace(a, b);
    }
    return ids;
}

} // namespace

// ── Scoring ─────────────────────────────────────────────────────────────────

TEST(SwissPoints, WinDrawLossAndBye)
{
    SwissEntrant r;
    r.wins = 2;
    r.draws = 1;
    r.byes = 1;
    r.losses = 3;
    EXPECT_EQ(swissPoints(r), 4 + 1 + 2);
    EXPECT_EQ(swissGames(r), 2 + 1 + 3 + 1);
}

// ── swissPair ───────────────────────────────────────────────────────────────

TEST(SwissPair, PairsAdjacentWithinScoreGroups)
{
    // Sorted by points DESC: 6, 4, 2, 0 -> top two and bottom two meet.
    std::vector<SwissEntrant> idle = {row(1, "Zero", 0), row(2, "Two", 2),
                                      row(3, "Four", 4), row(4, "Six", 6)};
    const auto pairing = swissPair(idle);
    EXPECT_EQ(pairIds(idle, pairing),
              (std::set<std::pair<std::int64_t, std::int64_t>>{{3, 4}, {1, 2}}));
    EXPECT_FALSE(pairing.bye.has_value());
}

TEST(SwissPair, AvoidsRepeatWhenAlternativeExists)
{
    // All on 0 points; 1 and 2 already played. The pass routes 1-3 and 2-4.
    std::vector<SwissEntrant> idle = {row(1, "A", 0), row(2, "B", 0),
                                      row(3, "C", 0), row(4, "D", 0)};
    idle[0].opponents = {2};
    idle[1].opponents = {1};
    const auto pairing = swissPair(idle);
    EXPECT_EQ(pairIds(idle, pairing),
              (std::set<std::pair<std::int64_t, std::int64_t>>{{1, 3}, {2, 4}}));
}

TEST(SwissPair, RepeatWhenNoAlternativeExists)
{
    std::vector<SwissEntrant> idle = {row(1, "A", 0), row(2, "B", 0)};
    idle[0].opponents = {2};
    idle[1].opponents = {1};
    const auto pairing = swissPair(idle);
    ASSERT_EQ(pairing.pairs.size(), 1u);
    EXPECT_EQ(pairIds(idle, pairing).size(), 1u);
}

TEST(SwissPair, OddCountByeGoesToLowestScore)
{
    std::vector<SwissEntrant> idle = {row(1, "Four", 4), row(2, "Two", 2),
                                      row(3, "Zero", 0)};
    const auto pairing = swissPair(idle);
    ASSERT_TRUE(pairing.bye.has_value());
    EXPECT_EQ(idle[*pairing.bye].id, 3)
        << "the bye goes to the lowest-scored entrant";
    ASSERT_EQ(pairing.pairs.size(), 1u);
    EXPECT_EQ(pairIds(idle, pairing).size(), 1u);
}

TEST(SwissPair, EmptyAndSingleton)
{
    EXPECT_TRUE(swissPair({}).pairs.empty());
    const auto single = swissPair({row(1, "A", 0)});
    EXPECT_TRUE(single.pairs.empty());
    ASSERT_TRUE(single.bye.has_value());
}

TEST(SwissPair, EightPlayersPairEveryoneOnce)
{
    // Scores 8, 6, 6, 4, 4, 2, 2, 0: every entrant pairs exactly once with no
    // bye (score adjacency, not same-score groups).
    std::vector<SwissEntrant> idle = {row(1, "A", 8), row(2, "B", 6),
                                      row(3, "C", 6), row(4, "D", 4),
                                      row(5, "E", 4), row(6, "F", 2),
                                      row(7, "G", 2), row(8, "H", 0)};
    const auto pairing = swissPair(idle);
    EXPECT_FALSE(pairing.bye.has_value());
    ASSERT_EQ(pairing.pairs.size(), 4u);
    std::set<std::int64_t> seen;
    for (const auto& [l, r] : pairing.pairs) {
        seen.insert(idle[l].id);
        seen.insert(idle[r].id);
    }
    EXPECT_EQ(seen.size(), 8u);
    // Score groups, adjacent pairing: 8v6, 6v4, 4v2, 2v0.
    EXPECT_EQ(pairIds(idle, pairing),
              (std::set<std::pair<std::int64_t, std::int64_t>>{
                  {1, 2}, {3, 4}, {5, 6}, {7, 8}}));
}

TEST(SwissPair, Deterministic)
{
    std::vector<SwissEntrant> idle = {row(4, "D", 3), row(1, "A", 0),
                                      row(3, "C", 2), row(2, "B", 2)};
    EXPECT_EQ(swissPair(idle).pairs, swissPair(idle).pairs);
}

// ── Lifecycle ───────────────────────────────────────────────────────────────

TEST(SwissTournament, JoinOnlyWhileJoining)
{
    SwissTournament t("swiss|5+0||3", 3);
    std::string err;
    ASSERT_TRUE(t.join("Alice", err).has_value());
    t.startEvent();
    EXPECT_EQ(t.phase(), SwissPhase::Playing);
    EXPECT_FALSE(t.join("Bruno", err).has_value());
    EXPECT_FALSE(err.empty());
    EXPECT_EQ(t.entrants().size(), 1u);
}

TEST(SwissTournament, DuplicateNameAndCapacity)
{
    SwissTournament t("", 3);
    std::string err;
    ASSERT_TRUE(t.join("Alice", err).has_value());
    EXPECT_FALSE(t.join("Alice", err).has_value());
    EXPECT_EQ(t.entrants().size(), 1u);
}

TEST(SwissTournament, LeaveDrops)
{
    SwissTournament t("", 3);
    std::string err;
    auto id = *t.join("Alice", err);
    EXPECT_TRUE(t.leave(id));
    EXPECT_FALSE(t.has(id));
    EXPECT_TRUE(t.join("Alice", err).has_value());
}

TEST(SwissTournament, AdvanceWaitsForEveryGame)
{
    SwissTournament t("", 2);
    std::string err;
    auto a = *t.join("Alice", err);
    auto b = *t.join("Bruno", err);
    auto c = *t.join("Cara", err);
    auto d = *t.join("Dan", err);
    t.startEvent();
    EXPECT_EQ(t.round(), 1);

    t.markPlaying(a, true);
    t.markPlaying(b, true);
    t.markPlaying(c, true);
    t.markPlaying(d, true);
    EXPECT_FALSE(t.roundComplete());
    EXPECT_FALSE(t.advance());

    ASSERT_TRUE(t.applyResult("Alice", "Bruno", GameResult::WhiteWins));
    EXPECT_FALSE(t.roundComplete()) << "Cara and Dan still play";
    ASSERT_TRUE(t.applyResult("Cara", "Dan", GameResult::Draw));
    EXPECT_TRUE(t.roundComplete());

    ASSERT_TRUE(t.advance());
    EXPECT_EQ(t.round(), 2);
    EXPECT_EQ(t.phase(), SwissPhase::Playing);

    t.markPlaying(a, true);
    t.markPlaying(b, true);
    t.markPlaying(c, true);
    t.markPlaying(d, true);
    ASSERT_TRUE(t.applyResult("Alice", "Cara", GameResult::WhiteWins));
    ASSERT_TRUE(t.applyResult("Bruno", "Dan", GameResult::WhiteWins));
    ASSERT_TRUE(t.advance());
    EXPECT_EQ(t.phase(), SwissPhase::Finished);
    EXPECT_EQ(t.round(), 2);
}

TEST(SwissTournament, ByeCountsAsRoundAndPoint)
{
    SwissTournament t("", 2);
    std::string err;
    auto a = *t.join("Alice", err);
    auto b = *t.join("Bruno", err);
    auto c = *t.join("Cara", err);
    t.startEvent();

    t.giveBye(c);
    EXPECT_EQ(t.entrant(c)->byes, 1);
    EXPECT_EQ(swissPoints(*t.entrant(c)), 2);
    EXPECT_EQ(swissGames(*t.entrant(c)), 1);
    EXPECT_FALSE(t.entrant(c)->inGame);

    t.markPlaying(a, true);
    t.markPlaying(b, true);
    EXPECT_FALSE(t.roundComplete());
    ASSERT_TRUE(t.applyResult("Alice", "Bruno", GameResult::WhiteWins));
    EXPECT_TRUE(t.roundComplete());
    ASSERT_TRUE(t.advance());
    EXPECT_EQ(t.round(), 2);
}

TEST(SwissTournament, AbortChangesNoScoresButUnseats)
{
    SwissTournament t("", 1);
    std::string err;
    auto a = *t.join("Alice", err);
    auto b = *t.join("Bruno", err);
    t.startEvent();
    t.markPlaying(a, true);
    t.markPlaying(b, true);
    ASSERT_TRUE(t.applyResult("Alice", "Bruno", GameResult::Abort));
    EXPECT_EQ(swissPoints(*t.entrant(a)), 0);
    EXPECT_EQ(swissPoints(*t.entrant(b)), 0);
    EXPECT_FALSE(t.entrant(a)->inGame);
    EXPECT_TRUE(t.roundComplete());
    ASSERT_TRUE(t.advance());
    EXPECT_EQ(t.phase(), SwissPhase::Finished);
}

TEST(SwissTournament, SurvivorScoresWhenOpponentRowReaped)
{
    SwissTournament t("", 1);
    std::string err;
    auto a = *t.join("Alice", err);
    t.join("Bruno", err);
    t.startEvent();
    t.markPlaying(a, true);
    t.leave(t.findByName("Bruno"));
    ASSERT_TRUE(t.applyResult("Alice", "Bruno", GameResult::WhiteWins));
    EXPECT_EQ(swissPoints(*t.entrant(a)), 2);
    EXPECT_TRUE(t.roundComplete());
}

TEST(SwissTournament, FinishedEventReopensOnJoin)
{
    SwissTournament t("", 1);
    std::string err;
    auto a = *t.join("Alice", err);
    auto b = *t.join("Bruno", err);
    t.startEvent();
    t.markPlaying(a, true);
    t.markPlaying(b, true);
    ASSERT_TRUE(t.applyResult("Alice", "Bruno", GameResult::WhiteWins));
    ASSERT_TRUE(t.advance());
    ASSERT_EQ(t.phase(), SwissPhase::Finished);

    auto rejoin = t.join("Alice", err);
    ASSERT_TRUE(rejoin.has_value());
    EXPECT_EQ(t.phase(), SwissPhase::Joining);
    EXPECT_EQ(t.round(), 0);
    EXPECT_EQ(t.entrants().size(), 1u);
    EXPECT_EQ(t.entrant(*rejoin)->wins, 0);
    EXPECT_EQ(t.findByName("Bruno"), 0);
}

TEST(SwissTournament, RoundsClampToOne)
{
    SwissTournament t("", 0);
    EXPECT_EQ(t.rounds(), 1);
    SwissTournament neg("", -3);
    EXPECT_EQ(neg.rounds(), 1);
}
