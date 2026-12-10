// End-to-end tests for phase 19.5: the open-game lobby chat.
#include <gtest/gtest.h>

#include <chrono>
#include <string>

#include "harness.h"

namespace chess {
namespace e2e {
namespace {

class LobbyChatE2eTest : public E2eHarness {};

TEST_F(LobbyChatE2eTest, LineRelaysToEveryIdleConnectionIncludingTheSender)
{
    auto alice = connectClient();
    auto bob = connectClient();
    // In-order barrier (v2.0.3): the second socket must be accepted before
    // Alice's line is processed, or Bob might miss it.
    sendMsg(bob, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(bob).has_value());

    // A browse-only guest has no server-side name until the chat payload
    // resolves it (the same shape as invites/challenges).
    sendMsg(alice, chess::net::LobbyChatMsg{"anyone for 3+2?", "Alice"});

    auto toAlice = await<chess::net::LobbyChatBroadcastMsg>(alice);
    auto toBob = await<chess::net::LobbyChatBroadcastMsg>(bob);
    ASSERT_TRUE(toAlice.has_value());
    ASSERT_TRUE(toBob.has_value());
    EXPECT_EQ(toAlice->name, "Alice") << "the sender's echo names them";
    EXPECT_EQ(toAlice->text, "anyone for 3+2?");
    EXPECT_EQ(toBob->name, "Alice");
    EXPECT_EQ(toBob->text, "anyone for 3+2?");
}

TEST_F(LobbyChatE2eTest, SixLinesInARowTripTheRateLimit)
{
    auto sender = connectClient();
    auto watcher = connectClient();
    sendMsg(watcher, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(watcher).has_value());

    for (int i = 0; i < 5; ++i)
        sendMsg(sender, chess::net::LobbyChatMsg{
                             "line " + std::to_string(i), "Sender"});
    for (int i = 0; i < 5; ++i) {
        auto line = await<chess::net::LobbyChatBroadcastMsg>(watcher);
        ASSERT_TRUE(line.has_value()) << "line " << i << " was relayed";
        EXPECT_EQ(line->text, "line " + std::to_string(i));
    }

    sendMsg(sender, chess::net::LobbyChatMsg{"one too many", "Sender"});
    auto err = await<chess::net::ErrorMsg>(sender);
    ASSERT_TRUE(err.has_value());
    EXPECT_NE(err->message.find("Slow down"), std::string::npos);
    EXPECT_FALSE(await<chess::net::LobbyChatBroadcastMsg>(watcher,
                                                          std::chrono::milliseconds(300))
                     .has_value())
        << "the sixth line was never relayed";
}

TEST_F(LobbyChatE2eTest, WatchersDoNotReceiveLobbyChat)
{
    auto white = connectClient();
    auto black = connectClient();
    joinBoth(white, black, "White", "Black");

    auto watcher = connectClient();
    sendMsg(watcher, chess::net::SpectateMsg{""});
    ASSERT_TRUE(await<chess::net::SpectateStateMsg>(watcher).has_value());

    auto talker = connectClient();
    sendMsg(talker, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(talker).has_value());
    sendMsg(talker, chess::net::LobbyChatMsg{"hello lobby", "Talker"});
    ASSERT_TRUE(await<chess::net::LobbyChatBroadcastMsg>(talker).has_value());

    EXPECT_FALSE(await<chess::net::LobbyChatBroadcastMsg>(
                     watcher, std::chrono::milliseconds(300))
                     .has_value())
        << "a watcher is not in the lobby";
}

TEST_F(LobbyChatE2eTest, SeatedPlayersCannotTalkToTheLobby)
{
    auto white = connectClient();
    auto black = connectClient();
    joinBoth(white, black, "White", "Black");

    sendMsg(white, chess::net::LobbyChatMsg{"hello lobby", "White"});
    auto err = await<chess::net::ErrorMsg>(white);
    ASSERT_TRUE(err.has_value());
    EXPECT_NE(err->message.find("lobby only"), std::string::npos);
}

} // namespace
} // namespace e2e
} // namespace chess
