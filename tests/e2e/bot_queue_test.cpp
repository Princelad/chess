// End-to-end test for 8.3 bot-session queueing: a solo human beyond the
// maxBots cap waits in the matchmaker queue and is paired with a fresh bot
// once a finished bot session is reaped.
#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"
#include "server.h"

using namespace std::chrono_literals;

class BotQueueE2eTest : public chess::e2e::E2eHarness {
protected:
    void configure(chess::server::ServerConfig& config) override
    {
        config.botsEnabled = true;
        config.maxBots = 1;
        // Same procedural mock the other bot e2e fixtures use
        // (MOCK_ENGINE_PATH is injected by the ctest registration).
        if (const char* mockPath = std::getenv("MOCK_ENGINE_PATH"))
            config.botEnginePath = mockPath;
    }
};

TEST_F(BotQueueE2eTest, WaiterGetsBotWhenSessionSlotFrees)
{
    sf::TcpSocket first = connectClient();
    sendMsg(first, chess::net::JoinMsg{"First"});
    auto firstWelcome = await<chess::net::WelcomeMsg>(first);
    ASSERT_TRUE(firstWelcome.has_value()) << "first solo human gets a bot";
    EXPECT_EQ(firstWelcome->opponent.compare(0, 4, "Bot-"), 0);

    // The cap is full: the second solo player must wait, not pair.
    sf::TcpSocket second = connectClient();
    sendMsg(second, chess::net::JoinMsg{"Second"});
    EXPECT_FALSE(await<chess::net::WelcomeMsg>(second, 100ms).has_value())
        << "bot slot is occupied";

    // Finish the first session; after the retention window the bot client
    // is reaped and the queued waiter gets a fresh bot opponent.
    sendMsg(first, chess::net::ResignMsg{});
    ASSERT_TRUE(await<chess::net::GameOverMsg>(first).has_value());
    auto secondWelcome = await<chess::net::WelcomeMsg>(second);
    ASSERT_TRUE(secondWelcome.has_value())
        << "the queued human is promoted when a bot slot frees";
    EXPECT_EQ(secondWelcome->opponent.compare(0, 4, "Bot-"), 0);
}
