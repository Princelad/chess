// Opening explorer end-to-end (21.1): a played game is archived with its
// move index, and a fresh connection reads the position's statistics.
#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <string>
#include <variant>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"

using namespace std::chrono_literals;

class ExplorerE2eTest : public chess::e2e::E2eHarness {
protected:
    void beforeStart() override
    {
        dbPath_ = std::filesystem::temp_directory_path()
            / ("chess_explorer_e2e_" + std::to_string(++dbCounter) + ".db");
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

    std::filesystem::path dbPath_;
    static std::atomic<int> dbCounter;
};

std::atomic<int> ExplorerE2eTest::dbCounter{0};

TEST_F(ExplorerE2eTest, ArchivedGameAnswersTheExplorer)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    auto playMove = [&](sf::TcpSocket& sender, const char* san) {
        sendMsg(sender, chess::net::MoveMsg{san});
        bool wGot = false, bGot = false;
        ASSERT_TRUE(pollUntil([&]() {
            if (!wGot) {
                auto m = tryRecv(white);
                if (m && std::get_if<chess::net::ServerMoveMsg>(&*m)) wGot = true;
            }
            if (!bGot) {
                auto m = tryRecv(black);
                if (m && std::get_if<chess::net::ServerMoveMsg>(&*m)) bGot = true;
            }
            return wGot && bGot;
        }));
    };

    playMove(white, "e4");
    playMove(black, "e5");

    // White resigns -> the game (with its two plies) is archived.
    sendMsg(white, chess::net::ResignMsg{});
    ASSERT_TRUE(await<chess::net::GameOverMsg>(white).has_value());
    ASSERT_TRUE(await<chess::net::GameOverMsg>(black).has_value());

    // A browse-only connection reads the start position's statistics.
    sf::TcpSocket browser = connectClient();
    sendMsg(browser, chess::net::ExplorerRequestMsg{
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 10});
    auto reply = await<chess::net::ExplorerReplyMsg>(browser);
    ASSERT_TRUE(reply.has_value());
    ASSERT_EQ(reply->rows.size(), 1u);
    EXPECT_EQ(reply->rows[0].san, "e4");
    EXPECT_EQ(reply->rows[0].games, 1);
}

TEST_F(ExplorerE2eTest, UnknownPositionIsAnEmptyReply)
{
    sf::TcpSocket browser = connectClient();
    sendMsg(browser, chess::net::ExplorerRequestMsg{
        "8/8/8/8/8/8/8/K6k w - - 0 1", 10});
    auto reply = await<chess::net::ExplorerReplyMsg>(browser);
    ASSERT_TRUE(reply.has_value());
    EXPECT_TRUE(reply->rows.empty());
}
