// End-to-end test for 18.3 Swiss tournaments: four guests join a two-round
// event, the join window closes, each round pairs everyone into an unrated
// game, results feed the half-point standings, the next round re-pairs, and
// the final table flips to phase 1. Joining after the window is refused.
#include <gtest/gtest.h>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <variant>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"
#include "server.h"

using namespace std::chrono_literals;

class SwissE2eTest : public chess::e2e::E2eHarness {
protected:
    void configure(chess::server::ServerConfig& config) override
    {
        // The join window is the only timer in the flow; keep it short.
        config.swissJoinMs = 300;
    }

    // Polls until the socket forwards a TournamentStateMsg satisfying
    // `pred` (intermediate broadcasts are skipped, not failed on).
    std::optional<chess::net::TournamentStateMsg> awaitStandingsWhere(
        sf::TcpSocket& sock,
        const std::function<bool(const chess::net::TournamentStateMsg&)>& pred)
    {
        std::optional<chess::net::TournamentStateMsg> found;
        bool ok = pollUntil([&]() {
            if (auto msg = tryRecv(sock)) {
                if (auto* t = std::get_if<chess::net::TournamentStateMsg>(&*msg);
                    t && pred(*t)) {
                    found = *t;
                    return true;
                }
            }
            return false;
        });
        if (!ok) return std::nullopt;
        return found;
    }
};

TEST_F(SwissE2eTest, FourPlayersTwoRounds)
{
    std::array<sf::TcpSocket, 4> sock = {connectClient(), connectClient(),
                                         connectClient(), connectClient()};
    const std::array<std::string, 4> names = {"Anna", "Boris", "Cleo", "Dmitri"};
    for (std::size_t i = 0; i < sock.size(); ++i)
        sendMsg(sock[i], chess::net::TournamentJoinMsg{names[i], "", "", 2});

    // Join-window snapshot: Swiss mode, no round yet.
    auto joining = awaitStandingsWhere(sock[0], [](const auto& t) {
        return t.mode == 1 && t.rows.size() == 4;
    });
    ASSERT_TRUE(joining.has_value());
    EXPECT_EQ(joining->phase, 0);
    EXPECT_EQ(joining->roundsTarget, 2);
    EXPECT_EQ(joining->round, 0);

    // The deadline closes the window and pairs round 1.
    std::map<std::string, sf::TcpSocket*> byName;
    for (std::size_t i = 0; i < sock.size(); ++i)
        byName[names[i]] = &sock[i];

    const auto playRound = [&](int round) -> std::size_t {
        std::map<std::string, sf::TcpSocket*> whiteSeats;
        for (const auto& name : names) {
            auto welcome = await<chess::net::WelcomeMsg>(*byName[name]);
            EXPECT_TRUE(welcome.has_value())
                << "round " << round << " paired " << name;
            if (!welcome) return 0;
            EXPECT_TRUE(welcome->arena);
            EXPECT_EQ(welcome->rounds, 2);
            EXPECT_FALSE(welcome->rated);
            if (welcome->color == chess::Color::White)
                whiteSeats[name] = byName[name];
        }
        EXPECT_EQ(whiteSeats.size(), 2u) << "two games per round";
        for (const auto& [name, seat] : whiteSeats)
            sendMsg(*seat, chess::net::ResignMsg{});
        return whiteSeats.size();
    };

    ASSERT_EQ(playRound(1), 2u);

    // A late joiner is refused once the event started.
    sf::TcpSocket late = connectClient();
    sendMsg(late, chess::net::TournamentJoinMsg{"Eve", "", "", 2});
    auto lateError = await<chess::net::ErrorMsg>(late);
    ASSERT_TRUE(lateError.has_value());
    EXPECT_NE(lateError->message.find("started"), std::string::npos);

    ASSERT_EQ(playRound(2), 2u);

    auto finalTable = awaitStandingsWhere(sock[0], [](const auto& t) {
        return t.phase == 1 && t.rows.size() == 4;
    });
    ASSERT_TRUE(finalTable.has_value()) << "the final table flips to phase 1";
    EXPECT_EQ(finalTable->mode, 1);
    EXPECT_EQ(finalTable->round, 2);
    EXPECT_EQ(finalTable->roundsTarget, 2);

    // Four games × one point each = 4 full points (8 half-points), and no
    // draws: every row is a whole number of wins.
    int totalHalfPoints = 0;
    for (const auto& row : finalTable->rows)
        totalHalfPoints += row.points;
    EXPECT_EQ(totalHalfPoints, 8);
    for (const auto& row : finalTable->rows)
        EXPECT_EQ(row.points % 2, 0) << row.name;
    for (std::size_t i = 1; i < finalTable->rows.size(); ++i)
        EXPECT_GE(finalTable->rows[i - 1].points, finalTable->rows[i].points);
}
