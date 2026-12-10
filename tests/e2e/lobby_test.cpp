#include <gtest/gtest.h>

#include <string>

#include "harness.h"

namespace chess {
namespace e2e {
namespace {

// 18.2 e2e: the lobby snapshot lists the waiting queue and the live games,
// and a directed pairing seats the waiting player White on the row's terms.
class LobbyE2eTest : public E2eHarness {};

TEST_F(LobbyE2eTest, SnapshotListsWaitingPlayersAndLiveGames)
{
    auto waiter = connectClient();
    sendMsg(waiter, chess::net::JoinMsg{"Waiter", "3+2", ""});
    // In-order processing barrier (v2.0.3): the solo join has no ack, so the
    // snapshot must not race it.
    sendMsg(waiter, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(waiter).has_value());

    auto viewer = connectClient();
    sendMsg(viewer, chess::net::LobbyRequestMsg{});
    auto list = await<chess::net::LobbyListMsg>(viewer);
    ASSERT_TRUE(list.has_value());
    ASSERT_EQ(list->waiting.size(), 1u);
    EXPECT_EQ(list->waiting[0].name, "Waiter");
    EXPECT_EQ(list->waiting[0].timeControl, "3+2");
    EXPECT_EQ(list->waiting[0].variant, "");
    EXPECT_DOUBLE_EQ(list->waiting[0].rating, 1500.0); // guest
    EXPECT_TRUE(list->games.empty());

    // A live game appears with both names, its terms and a watcher count.
    auto white = connectClient();
    auto black = connectClient();
    sendMsg(white, chess::net::JoinMsg{"White", "1+0", ""});
    sendMsg(black, chess::net::JoinMsg{"Black", "1+0", ""});
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(white).has_value());
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(black).has_value());

    sendMsg(viewer, chess::net::LobbyRequestMsg{});
    auto list2 = await<chess::net::LobbyListMsg>(viewer);
    ASSERT_TRUE(list2.has_value());
    ASSERT_EQ(list2->games.size(), 1u);
    EXPECT_EQ(list2->games[0].whiteName, "White");
    EXPECT_EQ(list2->games[0].blackName, "Black");
    EXPECT_EQ(list2->games[0].timeControl, "1+0");
    EXPECT_EQ(list2->games[0].spectators, 0);

    // Binding as a watcher refreshes the count on the next snapshot.
    sendMsg(viewer, chess::net::SpectateMsg{"White"});
    ASSERT_TRUE(await<chess::net::SpectateStateMsg>(viewer).has_value());
    sendMsg(viewer, chess::net::LobbyRequestMsg{});
    auto list3 = await<chess::net::LobbyListMsg>(viewer);
    ASSERT_TRUE(list3.has_value());
    ASSERT_EQ(list3->games.size(), 1u);
    EXPECT_EQ(list3->games[0].spectators, 1);
}

TEST_F(LobbyE2eTest, LiveGameRowCarriesItsRulesVariant)
{
    // Phase 20: a live game's row must report its real variant, not
    // "standard unless the start FEN says Chess960".
    auto white = connectClient();
    auto black = connectClient();
    sendMsg(white, chess::net::JoinMsg{"White", "1+0", "crazyhouse"});
    sendMsg(black, chess::net::JoinMsg{"Black", "1+0", "crazyhouse"});
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(white).has_value());
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(black).has_value());

    auto viewer = connectClient();
    sendMsg(viewer, chess::net::LobbyRequestMsg{});
    auto list = await<chess::net::LobbyListMsg>(viewer);
    ASSERT_TRUE(list.has_value());
    ASSERT_EQ(list->games.size(), 1u);
    EXPECT_EQ(list->games[0].variant, "crazyhouse");
}

TEST_F(LobbyE2eTest, DirectedPairingSeatsTheWaitingPlayerWhite)
{
    auto waiter = connectClient();
    sendMsg(waiter, chess::net::JoinMsg{"Waiter", "5+3", ""});
    sendMsg(waiter, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(waiter).has_value());

    auto viewer = connectClient();
    sendMsg(viewer, chess::net::LobbyRequestMsg{});
    auto list = await<chess::net::LobbyListMsg>(viewer);
    ASSERT_TRUE(list.has_value());
    ASSERT_EQ(list->waiting.size(), 1u);

    sendMsg(viewer, chess::net::PairWithMsg{"Waiter", "5+3", "", "Clicker"});
    auto waiterWelcome = await<chess::net::WelcomeMsg>(waiter);
    auto viewerWelcome = await<chess::net::WelcomeMsg>(viewer);
    ASSERT_TRUE(waiterWelcome.has_value());
    ASSERT_TRUE(viewerWelcome.has_value());
    EXPECT_EQ(waiterWelcome->color, chess::Color::White);
    EXPECT_EQ(waiterWelcome->opponent, "Clicker");
    EXPECT_EQ(waiterWelcome->timeControl, "5+3");
    EXPECT_FALSE(waiterWelcome->rated); // both guests
    EXPECT_EQ(viewerWelcome->color, chess::Color::Black);
    EXPECT_EQ(viewerWelcome->opponent, "Waiter");
    EXPECT_EQ(viewerWelcome->timeControl, "5+3");

    // The queue emptied; a stale click is refused.
    auto late = connectClient();
    sendMsg(late, chess::net::PairWithMsg{"Waiter", "5+3", "", "Late"});
    auto err = await<chess::net::ErrorMsg>(late);
    ASSERT_TRUE(err.has_value());
    EXPECT_EQ(err->message, "That player is no longer waiting");
}

TEST_F(LobbyE2eTest, PairWithMismatchedTermsIsStale)
{
    auto waiter = connectClient();
    sendMsg(waiter, chess::net::JoinMsg{"Waiter", "5+3", ""});
    sendMsg(waiter, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(waiter).has_value());

    auto viewer = connectClient();
    sendMsg(viewer, chess::net::PairWithMsg{"Waiter", "10+0", "", "Clicker"});
    auto err = await<chess::net::ErrorMsg>(viewer);
    ASSERT_TRUE(err.has_value());
    EXPECT_EQ(err->message, "That player is no longer waiting");

    // The waiter is still queued on their original terms.
    sendMsg(viewer, chess::net::LobbyRequestMsg{});
    auto list = await<chess::net::LobbyListMsg>(viewer);
    ASSERT_TRUE(list.has_value());
    ASSERT_EQ(list->waiting.size(), 1u);
    EXPECT_EQ(list->waiting[0].timeControl, "5+3");

    // The waiter was never seated: they still answer a ping.
    sendMsg(waiter, chess::net::PingMsg{});
    EXPECT_TRUE(await<chess::net::PongMsg>(waiter).has_value());
}

} // namespace
} // namespace e2e
} // namespace chess
