// End-to-end tests for phase 19.2: friend requests, acceptance, lists and
// online/offline presence, over a real server with a real temp database.
#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <variant>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"
#include "server.h"

using namespace std::chrono_literals;

class FriendsE2eTest : public chess::e2e::E2eHarness {
protected:
    void beforeStart() override
    {
        dbPath_ = std::filesystem::temp_directory_path()
            / ("chess_friends_e2e_" + std::to_string(++dbCounter) + ".db");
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

std::atomic<int> FriendsE2eTest::dbCounter{0};

TEST_F(FriendsE2eTest, RequestAcceptAndPresenceFlips)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    // Request: Alice's own list immediately shows the outgoing pending row.
    sendMsg(alice, chess::net::FriendRequestMsg{"Bob"});
    auto aliceList = await<chess::net::FriendListMsg>(alice);
    ASSERT_TRUE(aliceList.has_value());
    ASSERT_EQ(aliceList->friends.size(), 1u);
    EXPECT_EQ(aliceList->friends[0].name, "Bob");
    EXPECT_EQ(aliceList->friends[0].status, 2) << "outgoing pending";

    // Bob hears about the request and sees it as incoming.
    auto notice = await<chess::net::FriendNoticeMsg>(bob);
    ASSERT_TRUE(notice.has_value());
    EXPECT_EQ(notice->kind, 0);
    sendMsg(bob, chess::net::FriendListRequestMsg{});
    auto bobList = await<chess::net::FriendListMsg>(bob);
    ASSERT_TRUE(bobList.has_value());
    ASSERT_EQ(bobList->friends.size(), 1u);
    EXPECT_EQ(bobList->friends[0].name, "Alice");
    EXPECT_EQ(bobList->friends[0].status, 1) << "incoming pending";

    // Accept: both lists become accepted rows, both accounts online.
    sendMsg(bob, chess::net::FriendAcceptMsg{"Alice"});
    auto bobAccepted = await<chess::net::FriendListMsg>(bob);
    ASSERT_TRUE(bobAccepted.has_value());
    ASSERT_EQ(bobAccepted->friends.size(), 1u);
    EXPECT_EQ(bobAccepted->friends[0].status, 0);
    EXPECT_TRUE(bobAccepted->friends[0].online);

    auto acceptedNotice = await<chess::net::FriendNoticeMsg>(alice);
    ASSERT_TRUE(acceptedNotice.has_value());
    EXPECT_EQ(acceptedNotice->kind, 1);
    sendMsg(alice, chess::net::FriendListRequestMsg{});
    auto aliceAccepted = await<chess::net::FriendListMsg>(alice);
    ASSERT_TRUE(aliceAccepted.has_value());
    ASSERT_EQ(aliceAccepted->friends.size(), 1u);
    EXPECT_EQ(aliceAccepted->friends[0].status, 0);
    EXPECT_TRUE(aliceAccepted->friends[0].online);

    // Bob drops: Alice hears offline, then a fresh login flips it back.
    bob.disconnect();
    auto offline = await<chess::net::FriendNoticeMsg>(alice);
    ASSERT_TRUE(offline.has_value());
    EXPECT_EQ(offline->kind, 3);

    auto bobAgain = login("Bob", "pw");
    auto online = await<chess::net::FriendNoticeMsg>(alice);
    ASSERT_TRUE(online.has_value());
    EXPECT_EQ(online->kind, 2);
}

TEST_F(FriendsE2eTest, DeclineAndRemove)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::FriendRequestMsg{"Bob"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::FriendNoticeMsg>(bob).has_value());

    sendMsg(bob, chess::net::FriendDeclineMsg{"Alice"});
    auto bobList = await<chess::net::FriendListMsg>(bob);
    ASSERT_TRUE(bobList.has_value());
    EXPECT_TRUE(bobList->friends.empty());

    // The declined side learns it through its own list.
    sendMsg(alice, chess::net::FriendListRequestMsg{});
    auto aliceList = await<chess::net::FriendListMsg>(alice);
    ASSERT_TRUE(aliceList.has_value());
    EXPECT_TRUE(aliceList->friends.empty());

    // Accepted, then removed from the other side.
    sendMsg(alice, chess::net::FriendRequestMsg{"Bob"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(alice).has_value());
    sendMsg(bob, chess::net::FriendAcceptMsg{"Alice"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(bob).has_value());

    sendMsg(alice, chess::net::FriendRemoveMsg{"Bob"});
    auto removed = await<chess::net::FriendListMsg>(alice);
    ASSERT_TRUE(removed.has_value());
    EXPECT_TRUE(removed->friends.empty());
    sendMsg(bob, chess::net::FriendListRequestMsg{});
    auto bobAfter = await<chess::net::FriendListMsg>(bob);
    ASSERT_TRUE(bobAfter.has_value());
    EXPECT_TRUE(bobAfter->friends.empty());
}

TEST_F(FriendsE2eTest, RefusalsAndCrossRequest)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::FriendRequestMsg{"Alice"});
    auto selfErr = await<chess::net::ErrorMsg>(alice);
    ASSERT_TRUE(selfErr.has_value());
    EXPECT_NE(selfErr->message.find("yourself"), std::string::npos)
        << selfErr->message;

    sendMsg(alice, chess::net::FriendRequestMsg{"Nobody"});
    auto unknown = await<chess::net::ErrorMsg>(alice);
    ASSERT_TRUE(unknown.has_value());
    EXPECT_NE(unknown->message.find("No account"), std::string::npos)
        << unknown->message;

    // Cross request: Bob asking Alice while Alice asked Bob accepts both.
    sendMsg(alice, chess::net::FriendRequestMsg{"Bob"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::FriendNoticeMsg>(bob).has_value());
    sendMsg(bob, chess::net::FriendRequestMsg{"Alice"});
    auto bobList = await<chess::net::FriendListMsg>(bob);
    ASSERT_TRUE(bobList.has_value());
    ASSERT_EQ(bobList->friends.size(), 1u);
    EXPECT_EQ(bobList->friends[0].status, 0);

    // Guests have no account to keep a friendship on.
    auto guest = connectClient();
    sendMsg(guest, chess::net::FriendListRequestMsg{});
    auto guestErr = await<chess::net::ErrorMsg>(guest);
    ASSERT_TRUE(guestErr.has_value());
    EXPECT_NE(guestErr->message.find("account"), std::string::npos)
        << guestErr->message;
}
