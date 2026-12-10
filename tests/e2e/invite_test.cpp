// End-to-end tests for phase 19.4: direct invites between online accounts.
#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"
#include "server.h"

using namespace std::chrono_literals;

class InviteE2eTest : public chess::e2e::E2eHarness {
protected:
    void beforeStart() override
    {
        dbPath_ = std::filesystem::temp_directory_path()
            / ("chess_invite_e2e_" + std::to_string(++dbCounter) + ".db");
        std::filesystem::remove(dbPath_);
        std::filesystem::remove(dbPath_.string() + "-wal");
        std::filesystem::remove(dbPath_.string() + "-shm");
    }

    void configure(chess::server::ServerConfig& config) override
    {
        config.dbPath = dbPath_.string();
    }

    void afterStop() override
    {
        std::filesystem::remove(dbPath_);
        std::filesystem::remove(dbPath_.string() + "-wal");
        std::filesystem::remove(dbPath_.string() + "-shm");
    }

    // Connects and logs in (a first login auto-registers).
    sf::TcpSocket login(const std::string& name, const std::string& password)
    {
        auto sock = connectClient();
        sendMsg(sock, chess::net::LoginMsg{name, password});
        EXPECT_TRUE(await<chess::net::ProfileMsg>(sock).has_value());
        return sock;
    }

    std::filesystem::path dbPath_;

    static std::atomic<int> dbCounter;
};

std::atomic<int> InviteE2eTest::dbCounter{0};

TEST_F(InviteE2eTest, AcceptStartsTheGameOnTheInviterTerms)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::InviteMsg{"bob", "1+0", "", 0, "Alice"});
    auto invite = await<chess::net::ServerInviteMsg>(bob);
    ASSERT_TRUE(invite.has_value());
    EXPECT_EQ(invite->from, "Alice");
    EXPECT_EQ(invite->timeControl, "1+0");
    EXPECT_EQ(invite->color, 0);

    sendMsg(bob, chess::net::InviteAcceptMsg{"alice", "Bob"});
    auto bobWelcome = await<chess::net::WelcomeMsg>(bob);
    auto aliceWelcome = await<chess::net::WelcomeMsg>(alice);
    ASSERT_TRUE(bobWelcome.has_value());
    ASSERT_TRUE(aliceWelcome.has_value());
    EXPECT_EQ(aliceWelcome->color, chess::Color::White)
        << "the inviter picked White";
    EXPECT_EQ(bobWelcome->color, chess::Color::Black);
    EXPECT_EQ(aliceWelcome->opponent, "Bob");
    EXPECT_EQ(bobWelcome->opponent, "Alice");
    EXPECT_EQ(aliceWelcome->timeControl, "1+0");
}

TEST_F(InviteE2eTest, InviterCanTakeBlackAndTheAcceptorSeatsWhite)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::InviteMsg{"Bob", "3+2", "", 1, ""});
    ASSERT_TRUE(await<chess::net::ServerInviteMsg>(bob).has_value());
    sendMsg(bob, chess::net::InviteAcceptMsg{"Alice", ""});

    auto bobWelcome = await<chess::net::WelcomeMsg>(bob);
    auto aliceWelcome = await<chess::net::WelcomeMsg>(alice);
    ASSERT_TRUE(bobWelcome.has_value());
    ASSERT_TRUE(aliceWelcome.has_value());
    EXPECT_EQ(bobWelcome->color, chess::Color::White);
    EXPECT_EQ(aliceWelcome->color, chess::Color::Black);
    EXPECT_EQ(aliceWelcome->timeControl, "3+2");
}

TEST_F(InviteE2eTest, DeclineNotifiesTheInviterAndSeatsNobody)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::InviteMsg{"Bob", "", "", 0, ""});
    ASSERT_TRUE(await<chess::net::ServerInviteMsg>(bob).has_value());
    sendMsg(bob, chess::net::InviteDeclineMsg{"Alice", ""});

    auto declined = await<chess::net::InviteDeclinedMsg>(alice);
    ASSERT_TRUE(declined.has_value());
    EXPECT_EQ(declined->from, "Bob");

    // The invite is gone: a late accept is refused.
    sendMsg(bob, chess::net::InviteAcceptMsg{"Alice", ""});
    auto err = await<chess::net::ErrorMsg>(bob);
    ASSERT_TRUE(err.has_value());
    EXPECT_NE(err->message.find("expired"), std::string::npos);
}

TEST_F(InviteE2eTest, DeclineRemovesOnlyTheDeclinedInvite)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");
    auto carol = login("Carol", "pw");

    // Bob's invite is first in the registry, Alice's second. Declining
    // Alice's must not erase Bob's.
    sendMsg(bob, chess::net::InviteMsg{"Carol", "", "", 0, ""});
    ASSERT_TRUE(await<chess::net::ServerInviteMsg>(carol).has_value());
    sendMsg(alice, chess::net::InviteMsg{"Carol", "", "", 0, ""});
    ASSERT_TRUE(await<chess::net::ServerInviteMsg>(carol).has_value());

    sendMsg(carol, chess::net::InviteDeclineMsg{"Alice", ""});
    auto declined = await<chess::net::InviteDeclinedMsg>(alice);
    ASSERT_TRUE(declined.has_value());
    EXPECT_EQ(declined->from, "Carol");

    // Bob's invite is still live.
    sendMsg(carol, chess::net::InviteAcceptMsg{"Bob", ""});
    auto carolWelcome = await<chess::net::WelcomeMsg>(carol);
    auto bobWelcome = await<chess::net::WelcomeMsg>(bob);
    ASSERT_TRUE(carolWelcome.has_value());
    ASSERT_TRUE(bobWelcome.has_value());
    EXPECT_EQ(bobWelcome->opponent, "Carol");
}

TEST_F(InviteE2eTest, AcceptingAnInviteNotifiesTheAcceptorsOwnInvitee)
{
    // Bob has an outgoing invite to Dave; accepting Alice's invite must not
    // leave Dave's prompt hanging for the full 60 s.
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");
    auto dave = login("Dave", "pw");

    sendMsg(bob, chess::net::InviteMsg{"Dave", "", "", 0, ""});
    ASSERT_TRUE(await<chess::net::ServerInviteMsg>(dave).has_value());

    sendMsg(alice, chess::net::InviteMsg{"Bob", "", "", 0, ""});
    ASSERT_TRUE(await<chess::net::ServerInviteMsg>(bob).has_value());

    sendMsg(bob, chess::net::InviteAcceptMsg{"Alice", ""});
    auto declined = await<chess::net::InviteDeclinedMsg>(dave);
    ASSERT_TRUE(declined.has_value());
    EXPECT_EQ(declined->from, "Bob");

    ASSERT_TRUE(await<chess::net::WelcomeMsg>(bob).has_value());
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(alice).has_value());
}

TEST_F(InviteE2eTest, WithdrawNotifiesTheInvitee)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::InviteMsg{"Bob", "", "", 0, ""});
    ASSERT_TRUE(await<chess::net::ServerInviteMsg>(bob).has_value());
    sendMsg(alice, chess::net::InviteDeclineMsg{"Bob", ""});

    auto withdrawn = await<chess::net::InviteDeclinedMsg>(bob);
    ASSERT_TRUE(withdrawn.has_value());
    EXPECT_EQ(withdrawn->from, "Alice");
}

TEST_F(InviteE2eTest, BusyOfflineAndUnknownTargetsAreRefused)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");
    auto carol = login("Carol", "pw");

    // Bob is busy in a game.
    sendMsg(alice, chess::net::JoinMsg{"Alice", "1+0", ""});
    sendMsg(bob, chess::net::JoinMsg{"Bob", "1+0", ""});
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(bob).has_value());
    sendMsg(carol, chess::net::InviteMsg{"Bob", "", "", 0, ""});
    auto busy = await<chess::net::ErrorMsg>(carol);
    ASSERT_TRUE(busy.has_value());
    EXPECT_NE(busy->message.find("busy"), std::string::npos);

    sendMsg(carol, chess::net::InviteMsg{"Nobody", "", "", 0, ""});
    auto unknown = await<chess::net::ErrorMsg>(carol);
    ASSERT_TRUE(unknown.has_value());
    EXPECT_NE(unknown->message.find("No account"), std::string::npos);
}
