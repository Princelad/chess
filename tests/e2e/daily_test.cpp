// End-to-end tests for phase 22.5: daily/correspondence games over a real
// server and a real temp SQLite database, including a server restart between
// moves.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <optional>
#include <thread>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/db/database.h>
#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"
#include "server.h"

using namespace std::chrono_literals;

class DailyE2eTest : public chess::e2e::E2eHarness {
protected:
    void beforeStart() override
    {
        dbPath_ = std::filesystem::temp_directory_path()
            / ("chess_daily_e2e_" + std::to_string(++dbCounter) + ".db");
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

    sf::TcpSocket login(const std::string& name,
                        chess::net::ProfileMsg* profileOut = nullptr)
    {
        auto sock = connectClient();
        sendMsg(sock, chess::net::LoginMsg{name, "pw"});
        auto profile = await<chess::net::ProfileMsg>(sock);
        EXPECT_TRUE(profile.has_value());
        if (profileOut != nullptr && profile)
            *profileOut = *profile;
        return sock;
    }

    // Stops the running server and starts a fresh one on the same SQLite file
    // (the daily rows are the only state carried across).
    void startServer()
    {
        shutdownFlag_ = false;
        boundPort_ = 0;
        serverThread_ = std::thread([this]() {
            chess::server::ServerConfig config;
            config.port = 0;
            config.host = "127.0.0.1";
            config.reconnectGraceMs = testGraceMs_;
            configure(config);
            chess::server::runServer(config, shutdownFlag_, &boundPort_);
        });
        while (boundPort_ == 0)
            std::this_thread::sleep_for(1ms);
    }

    void stopServerNow()
    {
        chess::server::stopServer(shutdownFlag_);
        if (serverThread_.joinable())
            serverThread_.join();
    }

    void restartServer()
    {
        stopServerNow();
        startServer();
    }

    std::optional<chess::net::DailyStateMsg> playDaily(
        sf::TcpSocket& sock, std::int64_t id, const std::string& san)
    {
        sendMsg(sock, chess::net::DailyMoveMsg{id, san});
        return await<chess::net::DailyStateMsg>(sock);
    }

    std::filesystem::path dbPath_;
    static std::atomic<int> dbCounter;
};

std::atomic<int> DailyE2eTest::dbCounter{0};

TEST_F(DailyE2eTest, GameSurvivesRestartFinishesAndRatesDailyClass)
{
    std::int64_t gameId = 0;
    {
        auto alice = login("Alice");
        auto bob = login("Bob");

        sendMsg(alice, chess::net::DailyCreateMsg{"", 1});
        auto created = await<chess::net::DailyStateMsg>(alice);
        ASSERT_TRUE(created.has_value());
        gameId = created->row.id;
        EXPECT_GT(gameId, 0);
        EXPECT_EQ(created->row.whiteName, "Alice");
        EXPECT_TRUE(created->row.blackName.empty());
        EXPECT_EQ(created->row.daysPerMove, 1);
        EXPECT_FALSE(created->rated);
        EXPECT_FALSE(created->row.yourTurn);

        sendMsg(bob, chess::net::DailyJoinMsg{gameId});
        auto joined = await<chess::net::DailyStateMsg>(bob);
        ASSERT_TRUE(joined.has_value());
        EXPECT_EQ(joined->row.blackName, "Bob");
        EXPECT_EQ(joined->row.yourColor, 1);
        EXPECT_TRUE(joined->rated);
        EXPECT_FALSE(joined->row.yourTurn);
        auto notice = await<chess::net::DailyNoticeMsg>(alice);
        ASSERT_TRUE(notice.has_value());
        EXPECT_EQ(notice->id, gameId);
        EXPECT_EQ(notice->kind, 0);

        auto afterE4 = playDaily(alice, gameId, "e4");
        ASSERT_TRUE(afterE4.has_value());
        EXPECT_EQ(afterE4->sanMoves, "e4");
        EXPECT_FALSE(afterE4->row.yourTurn);
        EXPECT_FALSE(afterE4->row.finished);

        auto afterE5 = playDaily(bob, gameId, "e5");
        ASSERT_TRUE(afterE5.has_value());
        EXPECT_EQ(afterE5->sanMoves, "e4 e5");
        EXPECT_FALSE(afterE5->row.yourTurn);
        EXPECT_FALSE(afterE5->row.finished);
    }

    restartServer();

    {
        chess::net::ProfileMsg aliceProfile;
        chess::net::ProfileMsg bobProfile;
        auto alice = login("Alice", &aliceProfile);
        auto bob = login("Bob", &bobProfile);
        EXPECT_EQ(aliceProfile.dailyYourMove, 1);
        EXPECT_EQ(bobProfile.dailyYourMove, 0);

        sendMsg(alice, chess::net::DailyListRequestMsg{});
        auto list = await<chess::net::DailyListMsg>(alice);
        ASSERT_TRUE(list.has_value());
        ASSERT_EQ(list->games.size(), 1u);
        EXPECT_EQ(list->games[0].id, gameId);
        EXPECT_EQ(list->games[0].yourColor, 0);
        EXPECT_TRUE(list->games[0].yourTurn);
        EXPECT_FALSE(list->games[0].finished);

        ASSERT_TRUE(playDaily(alice, gameId, "Bc4").has_value());
        ASSERT_TRUE(playDaily(bob, gameId, "Nc6").has_value());
        ASSERT_TRUE(playDaily(alice, gameId, "Qh5").has_value());
        ASSERT_TRUE(playDaily(bob, gameId, "Nf6").has_value());
        auto mate = playDaily(alice, gameId, "Qxf7#");
        ASSERT_TRUE(mate.has_value());
        EXPECT_TRUE(mate->row.finished);
        EXPECT_EQ(mate->row.result, int(chess::net::GameResult::WhiteWins));
        EXPECT_EQ(mate->row.reason,
                  int(chess::net::GameOverReason::Checkmate));
        EXPECT_EQ(mate->sanMoves, "e4 e5 Bc4 Nc6 Qh5 Nf6 Qxf7#");
        EXPECT_TRUE(mate->rated);

        sendMsg(bob, chess::net::DailyOpenMsg{gameId});
        auto finalForBob = await<chess::net::DailyStateMsg>(bob);
        ASSERT_TRUE(finalForBob.has_value());
        EXPECT_TRUE(finalForBob->row.finished);
        EXPECT_EQ(finalForBob->row.result,
                  int(chess::net::GameResult::WhiteWins));
        EXPECT_FALSE(finalForBob->row.yourTurn);

        sendMsg(alice, chess::net::PlayerProfileRequestMsg{"Alice"});
        auto aliceFull = await<chess::net::PlayerProfileMsg>(alice);
        ASSERT_TRUE(aliceFull.has_value());
        ASSERT_EQ(aliceFull->classes.size(), 6u);
        const auto& aliceDaily = aliceFull->classes[5];
        EXPECT_EQ(aliceDaily.ratingClass, "daily");
        EXPECT_GT(aliceDaily.rating, 1500.0);
        EXPECT_EQ(aliceDaily.wins, 1);
        EXPECT_EQ(aliceDaily.losses, 0);
        EXPECT_FALSE(aliceDaily.history.empty());

        sendMsg(bob, chess::net::PlayerProfileRequestMsg{"Bob"});
        auto bobFull = await<chess::net::PlayerProfileMsg>(bob);
        ASSERT_TRUE(bobFull.has_value());
        ASSERT_EQ(bobFull->classes.size(), 6u);
        const auto& bobDaily = bobFull->classes[5];
        EXPECT_EQ(bobDaily.ratingClass, "daily");
        EXPECT_LT(bobDaily.rating, 1500.0);
        EXPECT_EQ(bobDaily.wins, 0);
        EXPECT_EQ(bobDaily.losses, 1);
    }
}

TEST_F(DailyE2eTest, DailyActionsRefreshOnlineBadges)
{
    chess::net::ProfileMsg aliceLogin;
    chess::net::ProfileMsg bobLogin;
    auto alice = login("Alice", &aliceLogin);
    auto bob = login("Bob", &bobLogin);
    EXPECT_EQ(aliceLogin.dailyYourMove, 0);
    EXPECT_EQ(bobLogin.dailyYourMove, 0);

    sendMsg(alice, chess::net::DailyCreateMsg{"", 3});
    auto created = await<chess::net::DailyStateMsg>(alice);
    ASSERT_TRUE(created.has_value());
    const auto id = created->row.id;

    sendMsg(bob, chess::net::DailyJoinMsg{id});
    ASSERT_TRUE(await<chess::net::DailyStateMsg>(bob).has_value());

    auto aliceJoined = await<chess::net::DailyNoticeMsg>(alice);
    ASSERT_TRUE(aliceJoined.has_value());
    EXPECT_EQ(aliceJoined->kind, 0);
    auto aliceBadge = await<chess::net::ProfileMsg>(alice);
    ASSERT_TRUE(aliceBadge.has_value());
    EXPECT_EQ(aliceBadge->dailyYourMove, 1);
    auto bobBadge = await<chess::net::ProfileMsg>(bob);
    ASSERT_TRUE(bobBadge.has_value());
    EXPECT_EQ(bobBadge->dailyYourMove, 0);

    sendMsg(alice, chess::net::DailyMoveMsg{id, "e4"});
    ASSERT_TRUE(await<chess::net::DailyStateMsg>(alice).has_value());
    aliceBadge = await<chess::net::ProfileMsg>(alice);
    ASSERT_TRUE(aliceBadge.has_value());
    EXPECT_EQ(aliceBadge->dailyYourMove, 0);
    auto bobNotice = await<chess::net::DailyNoticeMsg>(bob);
    ASSERT_TRUE(bobNotice.has_value());
    EXPECT_EQ(bobNotice->kind, 1);
    bobBadge = await<chess::net::ProfileMsg>(bob);
    ASSERT_TRUE(bobBadge.has_value());
    EXPECT_EQ(bobBadge->dailyYourMove, 1);

    sendMsg(bob, chess::net::DailyMoveMsg{id, "e5"});
    ASSERT_TRUE(await<chess::net::DailyStateMsg>(bob).has_value());
    bobBadge = await<chess::net::ProfileMsg>(bob);
    ASSERT_TRUE(bobBadge.has_value());
    EXPECT_EQ(bobBadge->dailyYourMove, 0);
    auto aliceNotice = await<chess::net::DailyNoticeMsg>(alice);
    ASSERT_TRUE(aliceNotice.has_value());
    EXPECT_EQ(aliceNotice->kind, 1);
    aliceBadge = await<chess::net::ProfileMsg>(alice);
    ASSERT_TRUE(aliceBadge.has_value());
    EXPECT_EQ(aliceBadge->dailyYourMove, 1);
}

TEST_F(DailyE2eTest, SweepTimeoutNotifiesBothSeats)
{
    std::int64_t gameId = 0;
    {
        auto alice = login("Alice");
        auto bob = login("Bob");
        sendMsg(alice, chess::net::DailyCreateMsg{"", 1});
        auto created = await<chess::net::DailyStateMsg>(alice);
        ASSERT_TRUE(created.has_value());
        gameId = created->row.id;
        sendMsg(bob, chess::net::DailyJoinMsg{gameId});
        ASSERT_TRUE(await<chess::net::DailyStateMsg>(bob).has_value());
        ASSERT_TRUE(await<chess::net::DailyNoticeMsg>(alice).has_value());
    }

    // Rewind the deadline to ~2 s ahead and restart so the manager reloads
    // the row with the near deadline; the sweep must flag it and notify both
    // seats while they are online.
    stopServerNow();
    {
        chess::db::Database db;
        ASSERT_TRUE(db.open(dbPath_.string())) << db.errorMessage();
        ASSERT_TRUE(db.exec(
            "UPDATE daily_games SET next_deadline = "
            + std::to_string(chess::db::nowSeconds() + 2)
            + " WHERE id = " + std::to_string(gameId)));
    }
    startServer();

    auto alice = login("Alice");
    auto bob = login("Bob");
    auto aliceNotice = await<chess::net::DailyNoticeMsg>(alice);
    auto bobNotice = await<chess::net::DailyNoticeMsg>(bob);
    ASSERT_TRUE(aliceNotice.has_value());
    ASSERT_TRUE(bobNotice.has_value());
    EXPECT_EQ(aliceNotice->id, gameId);
    EXPECT_EQ(aliceNotice->kind, 2);
    EXPECT_EQ(bobNotice->id, gameId);
    EXPECT_EQ(bobNotice->kind, 2);

    sendMsg(alice, chess::net::DailyOpenMsg{gameId});
    auto state = await<chess::net::DailyStateMsg>(alice);
    ASSERT_TRUE(state.has_value());
    EXPECT_TRUE(state->row.finished);
    // White was to move when the clock lapsed.
    EXPECT_EQ(state->row.result, int(chess::net::GameResult::BlackWins));
    EXPECT_EQ(state->row.reason, int(chess::net::GameOverReason::Timeout));
}
