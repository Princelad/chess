// End-to-end tests for phase 19.3: read-only player profiles over a real
// server with a real temp database.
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

class ProfileE2eTest : public chess::e2e::E2eHarness {
protected:
    void beforeStart() override
    {
        dbPath_ = std::filesystem::temp_directory_path()
            / ("chess_profile_e2e_" + std::to_string(++dbCounter) + ".db");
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

std::atomic<int> ProfileE2eTest::dbCounter{0};

TEST_F(ProfileE2eTest, AccountProfileShowsDefaultsAndFriendship)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Bob"});
    auto profile = await<chess::net::PlayerProfileMsg>(alice);
    ASSERT_TRUE(profile.has_value());
    EXPECT_EQ(profile->name, "Bob");
    EXPECT_TRUE(profile->online);
    EXPECT_GT(profile->joinedAt, 0);
    EXPECT_DOUBLE_EQ(profile->rating, 1500.0);
    EXPECT_DOUBLE_EQ(profile->deviation, 350.0);
    EXPECT_EQ(profile->friendStatus, 0);
    ASSERT_EQ(profile->classes.size(), 6u);
    EXPECT_EQ(profile->classes[0].ratingClass, "bullet");
    EXPECT_EQ(profile->classes[4].ratingClass, "unlimited");
    EXPECT_EQ(profile->classes[5].ratingClass, "daily");
    EXPECT_DOUBLE_EQ(profile->classes[0].rating, 1500.0);
    EXPECT_TRUE(profile->recentGames.empty());

    sendMsg(alice, chess::net::FriendRequestMsg{"Bob"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::FriendNoticeMsg>(bob).has_value());
    sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Bob"});
    auto outgoing = await<chess::net::PlayerProfileMsg>(alice);
    ASSERT_TRUE(outgoing.has_value());
    EXPECT_EQ(outgoing->friendStatus, 3);

    sendMsg(bob, chess::net::FriendAcceptMsg{"Alice"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(bob).has_value());
    ASSERT_TRUE(await<chess::net::FriendNoticeMsg>(alice).has_value());
    sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Bob"});
    auto friends = await<chess::net::PlayerProfileMsg>(alice);
    ASSERT_TRUE(friends.has_value());
    EXPECT_EQ(friends->friendStatus, 1);

    sendMsg(alice, chess::net::FriendRemoveMsg{"Bob"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(alice).has_value());
    sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Bob"});
    auto removed = await<chess::net::PlayerProfileMsg>(alice);
    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(removed->friendStatus, 0);
}

TEST_F(ProfileE2eTest, IncomingFriendRequestReadsAsTwo)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::FriendRequestMsg{"Bob"});
    ASSERT_TRUE(await<chess::net::FriendListMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::FriendNoticeMsg>(bob).has_value());

    sendMsg(bob, chess::net::PlayerProfileRequestMsg{"Alice"});
    auto profile = await<chess::net::PlayerProfileMsg>(bob);
    ASSERT_TRUE(profile.has_value());
    EXPECT_EQ(profile->friendStatus, 2) << "incoming request";
}

TEST_F(ProfileE2eTest, UnknownNameIsAnError)
{
    auto alice = login("Alice", "pw");
    sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Nobody"});
    auto error = await<chess::net::ErrorMsg>(alice);
    ASSERT_TRUE(error.has_value());
    EXPECT_NE(error->message.find("Nobody"), std::string::npos);
}

TEST_F(ProfileE2eTest, GuestViewerCanReadProfiles)
{
    auto alice = login("Alice", "pw");
    auto guest = connectClient();
    sendMsg(guest, chess::net::PlayerProfileRequestMsg{"Alice"});
    auto profile = await<chess::net::PlayerProfileMsg>(guest);
    ASSERT_TRUE(profile.has_value());
    EXPECT_EQ(profile->name, "Alice");
    EXPECT_TRUE(profile->online);
    EXPECT_EQ(profile->friendStatus, 0);
}

TEST_F(ProfileE2eTest, RecentGamesAppearOnTheProfile)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");
    joinBoth(alice, bob, "Alice", "Bob");
    ASSERT_TRUE(playMove(alice, "f3"));
    ASSERT_TRUE(playMove(bob, "e5"));
    ASSERT_TRUE(playMove(alice, "g4"));
    ASSERT_TRUE(playMove(bob, "Qh4#"));
    ASSERT_TRUE(await<chess::net::GameOverMsg>(alice).has_value());

    sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Bob"});
    auto profile = await<chess::net::PlayerProfileMsg>(alice);
    ASSERT_TRUE(profile.has_value());
    ASSERT_EQ(profile->recentGames.size(), 1u);
    EXPECT_EQ(profile->recentGames[0].whiteName, "Alice");
    EXPECT_EQ(profile->recentGames[0].blackName, "Bob");
    EXPECT_TRUE(profile->recentGames[0].rated);
}

TEST_F(ProfileE2eTest, RatedGameFillsThatClassHistoryAndTheProfileDecodes)
{
    // Regression: the wire used to emit every class header before any
    // history, so a profile with history in a non-last class failed to
    // deserialize. A rated 1+0 (bullet) game puts history in class 0.
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    sendMsg(alice, chess::net::JoinMsg{"Alice", "1+0", ""});
    sendMsg(bob, chess::net::JoinMsg{"Bob", "1+0", ""});
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(bob).has_value());
    ASSERT_TRUE(playMove(alice, "f3"));
    sendMsg(bob, chess::net::ResignMsg{});
    ASSERT_TRUE(await<chess::net::GameOverMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::GameOverMsg>(bob).has_value());

    sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Alice"});
    auto profile = await<chess::net::PlayerProfileMsg>(alice);
    ASSERT_TRUE(profile.has_value());
    ASSERT_EQ(profile->classes.size(), 6u);
    EXPECT_EQ(profile->classes[0].ratingClass, "bullet");
    EXPECT_FALSE(profile->classes[0].history.empty());
    EXPECT_TRUE(profile->classes[2].history.empty());
}

TEST_F(ProfileE2eTest, GuestProfileComesFromTheArchive)
{
    auto alice = login("Alice", "pw");
    auto guest = connectClient();
    // Not joinBoth: queue order races, and the test only cares that a guest
    // game reaches the archive.
    sendMsg(guest, chess::net::JoinMsg{"Zed"});
    sendMsg(alice, chess::net::JoinMsg{});
    auto guestWelcome = await<chess::net::WelcomeMsg>(guest);
    auto aliceWelcome = await<chess::net::WelcomeMsg>(alice);
    ASSERT_TRUE(guestWelcome.has_value());
    ASSERT_TRUE(aliceWelcome.has_value());

    auto& white = guestWelcome->color == chess::Color::White ? guest : alice;
    auto& black = guestWelcome->color == chess::Color::White ? alice : guest;
    ASSERT_TRUE(playMove(white, "f3"));
    ASSERT_TRUE(playMove(black, "e5"));
    ASSERT_TRUE(playMove(white, "g4"));
    ASSERT_TRUE(playMove(black, "Qh4#"));
    ASSERT_TRUE(await<chess::net::GameOverMsg>(guest).has_value());

    auto viewer = connectClient();
    sendMsg(viewer, chess::net::PlayerProfileRequestMsg{"zed"});
    auto profile = await<chess::net::PlayerProfileMsg>(viewer);
    ASSERT_TRUE(profile.has_value());
    EXPECT_TRUE(profile->isGuest);
    EXPECT_EQ(profile->name, "Zed") << "stored spelling";
    EXPECT_FALSE(profile->online);
    EXPECT_EQ(profile->joinedAt, 0);
    EXPECT_TRUE(profile->classes.empty());
    ASSERT_EQ(profile->recentGames.size(), 1u);
    const auto& game = profile->recentGames[0];
    EXPECT_TRUE(game.whiteName == "Zed" || game.blackName == "Zed");
}

// Same harness without a database: every profile request must refuse.
class ProfileNoDbE2eTest : public chess::e2e::E2eHarness {};

TEST_F(ProfileNoDbE2eTest, NoDatabaseRefusesProfiles)
{
    auto guest = connectClient();
    sendMsg(guest, chess::net::PlayerProfileRequestMsg{"Anyone"});
    auto error = await<chess::net::ErrorMsg>(guest);
    ASSERT_TRUE(error.has_value());
    EXPECT_NE(error->message.find("profiles"), std::string::npos)
        << "got: " << error->message;
}
