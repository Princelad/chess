// End-to-end tests for 23.5 fair play: player reports land in the moderation
// store and an active ban refuses login over a real server + temp database.
#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <variant>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/db/database.h>
#include <chess/db/game_store.h>
#include <chess/db/moderation_store.h>
#include <chess/db/player_store.h>
#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"
#include "server.h"

using namespace std::chrono_literals;

class ModerationE2eTest : public chess::e2e::E2eHarness {
protected:
    void beforeStart() override
    {
        dbPath_ = std::filesystem::temp_directory_path()
            / ("chess_moderation_e2e_" + std::to_string(++dbCounter) + ".db");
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

std::atomic<int> ModerationE2eTest::dbCounter{0};

TEST_F(ModerationE2eTest, ReportStoredAndBanRefusesLogin)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");

    // Account report.
    sendMsg(alice, chess::net::ReportPlayerMsg{"Bob", "Suspected fair play"});
    // Ping is an in-order barrier on the alice socket: its Pong proves the
    // report above was handled (and committed) before we read the file.
    sendMsg(alice, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(alice).has_value());
    // Guest report (player_id NULL).
    auto guest = connectClient();
    sendMsg(guest, chess::net::ReportPlayerMsg{"Bob", "Stalling"});
    sendMsg(guest, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(guest).has_value());

    chess::db::Database db;
    ASSERT_TRUE(db.open(dbPath_.string())) << db.errorMessage();
    chess::db::ModerationStore moderation(db);
    const auto reports = moderation.listReports();
    enum { guestRow = 0, aliceRow = 1 };
    ASSERT_EQ(reports.size(), 2u);
    // Same created_at second: rowid DESC keeps the guest report first.
    EXPECT_EQ(reports[guestRow].reporter, "");
    EXPECT_EQ(reports[guestRow].target, "Bob");
    EXPECT_EQ(reports[guestRow].reason, "Stalling");
    EXPECT_EQ(reports[aliceRow].reporter, "Alice");
    EXPECT_EQ(reports[aliceRow].target, "Bob");
    EXPECT_EQ(reports[aliceRow].reason, "Suspected fair play");

    // Permanent ban on Bob. His existing session stays; a fresh login is refused.
    chess::db::PlayerStore players(db);
    auto bobAccount = players.byName("Bob");
    ASSERT_TRUE(bobAccount.has_value());
    ASSERT_TRUE(moderation.banPlayer(bobAccount->id, 0, "manual ban"));
    bob.disconnect();

    auto blocked = connectClient();
    sendMsg(blocked, chess::net::LoginMsg{"Bob", "pw"});
    auto err = await<chess::net::ErrorMsg>(blocked);
    ASSERT_TRUE(err.has_value());
    EXPECT_NE(err->message.find("banned"), std::string::npos)
        << err->message;

    // A wrong password still reads as a wrong password, not a ban oracle.
    auto wrong = connectClient();
    sendMsg(wrong, chess::net::LoginMsg{"Bob", "nope"});
    auto wrongErr = await<chess::net::ErrorMsg>(wrong);
    ASSERT_TRUE(wrongErr.has_value());
    EXPECT_EQ(wrongErr->message.find("banned"), std::string::npos);
    EXPECT_NE(wrongErr->message.find("password"), std::string::npos);
}

TEST_F(ModerationE2eTest, ReportLinksFinishedGameToArchive)
{
    auto alice = login("Alice", "pw");
    auto bob = login("Bob", "pw");
    sendMsg(alice, chess::net::JoinMsg{"Alice"});
    sendMsg(bob, chess::net::JoinMsg{"Bob"});
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(bob).has_value());
    ASSERT_TRUE(playMove(alice, "e4"));
    sendMsg(bob, chess::net::ResignMsg{});
    ASSERT_TRUE(await<chess::net::GameOverMsg>(alice).has_value());
    ASSERT_TRUE(await<chess::net::GameOverMsg>(bob).has_value());

    sendMsg(alice, chess::net::ReportPlayerMsg{"Bob", "Suspected fair play"});
    sendMsg(alice, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(alice).has_value());

    chess::db::Database db;
    ASSERT_TRUE(db.open(dbPath_.string())) << db.errorMessage();
    chess::db::ModerationStore moderation(db);
    const auto reports = moderation.listReports();
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports[0].target, "Bob");
    EXPECT_GT(reports[0].gameId, 0);

    chess::db::GameStore games(db);
    const auto archived = games.latest(1);
    ASSERT_EQ(archived.size(), 1u);
    EXPECT_EQ(archived[0].sanMoves, "e4");
    EXPECT_EQ(reports[0].gameId, archived[0].id);
}

TEST_F(ModerationE2eTest, SelfReportRefusedAndReportsThrottled)
{
    auto alice = login("Alice", "pw");

    // Reporting oneself is refused (case-insensitive account name match).
    sendMsg(alice, chess::net::ReportPlayerMsg{"alice", "Suspected fair play"});
    auto selfErr = await<chess::net::ErrorMsg>(alice);
    ASSERT_TRUE(selfErr.has_value());
    EXPECT_NE(selfErr->message.find("yourself"), std::string::npos);

    // Five reports per 10 s; the sixth is refused.
    for (int i = 0; i < 5; ++i)
        sendMsg(alice, chess::net::ReportPlayerMsg{"Bob", "Stalling"});
    sendMsg(alice, chess::net::ReportPlayerMsg{"Bob", "Stalling"});
    auto slowErr = await<chess::net::ErrorMsg>(alice);
    ASSERT_TRUE(slowErr.has_value());
    EXPECT_NE(slowErr->message.find("Slow down"), std::string::npos);

    sendMsg(alice, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(alice).has_value());

    chess::db::Database db;
    ASSERT_TRUE(db.open(dbPath_.string())) << db.errorMessage();
    chess::db::ModerationStore moderation(db);
    const auto reports = moderation.listReports();
    ASSERT_EQ(reports.size(), 5u);
    for (const auto& row : reports) {
        EXPECT_EQ(row.reporter, "Alice");
        EXPECT_EQ(row.target, "Bob");
    }
}
