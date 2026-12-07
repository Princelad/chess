// Basic end-to-end tests (extracted harness in 11.2): a real server on an
// OS-assigned loopback port, driven with raw TCP packets.
#include <gtest/gtest.h>

#include <variant>

#include <SFML/Network/TcpSocket.hpp>

#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "harness.h"
#include "server.h"

using namespace std::chrono_literals;

class E2eTest : public chess::e2e::E2eHarness {};

// ── Join / matchmaking ──────────────────────────────────────────────────────

TEST_F(E2eTest, JoinAndWelcome)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);
    white.disconnect();
    black.disconnect();
}

// ── Full game: Fool's Mate (1. f3 e5 2. g4 Qh4#) ──────────────────────────

TEST_F(E2eTest, FullCheckmateGame)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    // Helper: send a move from one side, verify both receive ServerMoveMsg with expected SAN.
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

    playMove(white, "f3");
    playMove(black, "e5");
    playMove(white, "g4");

    // 2... Qh4# — expect ServerMoveMsg + GameOverMsg from both
    sendMsg(black, chess::net::MoveMsg{"Qh4#"});
    bool wOver = false, bOver = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (!wOver) {
            auto m = tryRecv(white);
            if (m) {
                if (auto* go = std::get_if<chess::net::GameOverMsg>(&*m)) {
                    EXPECT_EQ(go->result, chess::net::GameResult::BlackWins);
                    EXPECT_EQ(go->reason, chess::net::GameOverReason::Checkmate);
                    wOver = true;
                }
            }
        }
        if (!bOver) {
            auto m = tryRecv(black);
            if (m) {
                if (auto* go = std::get_if<chess::net::GameOverMsg>(&*m)) {
                    EXPECT_EQ(go->result, chess::net::GameResult::BlackWins);
                    EXPECT_EQ(go->reason, chess::net::GameOverReason::Checkmate);
                    bOver = true;
                }
            }
        }
        return wOver && bOver;
    }));
}

// ── Draw by agreement ───────────────────────────────────────────────────────

TEST_F(E2eTest, DrawByAgreement)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    // Play 1. e4 e5 2. Nf3
    auto playMove = [&](const char* san, sf::TcpSocket& sender) {
        sendMsg(sender, chess::net::MoveMsg{san});
        bool done = false;
        ASSERT_TRUE(pollUntil([&]() {
            if (done) return true;
            auto mw = tryRecv(white);
            auto mb = tryRecv(black);
            if (mw && std::get_if<chess::net::ServerMoveMsg>(&*mw) &&
                mb && std::get_if<chess::net::ServerMoveMsg>(&*mb)) {
                done = true;
                return true;
            }
            return false;
        }));
    };

    playMove("e4", white);
    playMove("e5", black);
    playMove("Nf3", white);

    // White offers draw
    sendMsg(white, chess::net::DrawOfferMsg{});
    bool blackGotOffer = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (blackGotOffer) return true;
        auto m = tryRecv(black);
        if (m) {
            EXPECT_TRUE(std::get_if<chess::net::ServerDrawOfferMsg>(&*m));
            blackGotOffer = true;
        }
        return false;
    }));

    // Black accepts
    sendMsg(black, chess::net::DrawAcceptMsg{});
    bool wOver = false, bOver = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (!wOver) {
            auto m = tryRecv(white);
            if (m && std::get_if<chess::net::GameOverMsg>(&*m)) {
                auto* go = std::get_if<chess::net::GameOverMsg>(&*m);
                EXPECT_EQ(go->result, chess::net::GameResult::Draw);
                EXPECT_EQ(go->reason, chess::net::GameOverReason::AgreedDraw);
                wOver = true;
            }
        }
        if (!bOver) {
            auto m = tryRecv(black);
            if (m && std::get_if<chess::net::GameOverMsg>(&*m)) {
                auto* go = std::get_if<chess::net::GameOverMsg>(&*m);
                EXPECT_EQ(go->result, chess::net::GameResult::Draw);
                EXPECT_EQ(go->reason, chess::net::GameOverReason::AgreedDraw);
                bOver = true;
            }
        }
        return wOver && bOver;
    }));
}

// ── Resign ──────────────────────────────────────────────────────────────────

TEST_F(E2eTest, Resign)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    // Play 1. e4
    sendMsg(white, chess::net::MoveMsg{"e4"});
    {
        bool done = false;
        ASSERT_TRUE(pollUntil([&]() {
            if (done) return true;
            auto mw = tryRecv(white);
            auto mb = tryRecv(black);
            if (mw && std::get_if<chess::net::ServerMoveMsg>(&*mw) &&
                mb && std::get_if<chess::net::ServerMoveMsg>(&*mb)) {
                done = true;
                return true;
            }
            return false;
        }));
    }

    // White resigns
    sendMsg(white, chess::net::ResignMsg{});
    bool wOver = false, bOver = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (!wOver) {
            auto m = tryRecv(white);
            if (m && std::get_if<chess::net::GameOverMsg>(&*m)) {
                auto* go = std::get_if<chess::net::GameOverMsg>(&*m);
                EXPECT_EQ(go->result, chess::net::GameResult::BlackWins);
                EXPECT_EQ(go->reason, chess::net::GameOverReason::Resignation);
                wOver = true;
            }
        }
        if (!bOver) {
            auto m = tryRecv(black);
            if (m && std::get_if<chess::net::GameOverMsg>(&*m)) {
                auto* go = std::get_if<chess::net::GameOverMsg>(&*m);
                EXPECT_EQ(go->result, chess::net::GameResult::BlackWins);
                EXPECT_EQ(go->reason, chess::net::GameOverReason::Resignation);
                bOver = true;
            }
        }
        return wOver && bOver;
    }));
}

// ── Disconnect mid-game ─────────────────────────────────────────────────────

TEST_F(E2eTest, DisconnectMidGame)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    // Play 1. e4
    sendMsg(white, chess::net::MoveMsg{"e4"});
    {
        bool done = false;
        ASSERT_TRUE(pollUntil([&]() {
            if (done) return true;
            auto mw = tryRecv(white);
            auto mb = tryRecv(black);
            if (mw && std::get_if<chess::net::ServerMoveMsg>(&*mw) &&
                mb && std::get_if<chess::net::ServerMoveMsg>(&*mb)) {
                done = true;
                return true;
            }
            return false;
        }));
    }

    // White disconnects
    white.disconnect();

    // Black should receive GameOver
    bool bOver = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (bOver) return true;
        auto m = tryRecv(black);
        if (m && std::get_if<chess::net::GameOverMsg>(&*m)) {
            auto* go = std::get_if<chess::net::GameOverMsg>(&*m);
            EXPECT_EQ(go->result, chess::net::GameResult::BlackWins);
            EXPECT_EQ(go->reason, chess::net::GameOverReason::Disconnection);
            bOver = true;
            return true;
        }
        return false;
    }, 2s));
}

// ── Move after game-over returns error ──────────────────────────────────────

TEST_F(E2eTest, MoveAfterGameOver)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    // White resigns
    sendMsg(white, chess::net::ResignMsg{});

    // Drain game-over messages
    bool wOver = false, bOver = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (!wOver) {
            auto m = tryRecv(white);
            if (m && std::get_if<chess::net::GameOverMsg>(&*m)) wOver = true;
        }
        if (!bOver) {
            auto m = tryRecv(black);
            if (m && std::get_if<chess::net::GameOverMsg>(&*m)) bOver = true;
        }
        return wOver && bOver;
    }));

    // After game-over, the game-over seat stays a member of the retained
    // match (11.7), so a stray move is rejected by the match itself.
    sendMsg(black, chess::net::MoveMsg{"e5"});
    bool gotResponse = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (gotResponse) return true;
        auto m = tryRecv(black);
        if (m && std::get_if<chess::net::ErrorMsg>(&*m)) {
            auto* err = std::get_if<chess::net::ErrorMsg>(&*m);
            EXPECT_EQ(err->message, "Game is over");
            gotResponse = true;
            return true;
        }
        return false;
    }));
}

// ── Chat relay through server ───────────────────────────────────────────────

TEST_F(E2eTest, ChatRelay)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    sendMsg(white, chess::net::ChatMsg{"hello"});
    bool gotChat = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (gotChat) return true;
        auto m = tryRecv(black);
        if (m && std::get_if<chess::net::ServerChatMsg>(&*m)) {
            auto* chat = std::get_if<chess::net::ServerChatMsg>(&*m);
            EXPECT_EQ(chat->name, "White");
            EXPECT_EQ(chat->text, "hello");
            gotChat = true;
            return true;
        }
        return false;
    }));
}

// ── Wrong turn returns error ────────────────────────────────────────────────

TEST_F(E2eTest, WrongTurn)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    sendMsg(black, chess::net::MoveMsg{"e5"});
    bool gotError = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (gotError) return true;
        auto m = tryRecv(black);
        if (m && std::get_if<chess::net::ErrorMsg>(&*m)) {
            auto* err = std::get_if<chess::net::ErrorMsg>(&*m);
            EXPECT_EQ(err->message, "Not your turn");
            gotError = true;
            return true;
        }
        return false;
    }));
}

// ── Spam: server disconnects after bad packets ──────────────────────────────

TEST_F(E2eTest, SpamBadPacketsDisconnectsServer)
{
    sf::TcpSocket sock = connectClient();

    // Send 4 garbage packets (server disconnects after 3 bad messages).
    for (int i = 0; i < 4; ++i) {
        sf::Packet packet;
        unsigned char garbage[] = {0xFF, 0xFE, 0xFD};
        packet.append(garbage, sizeof(garbage));
        [[maybe_unused]] auto s = sock.send(packet);
    }

    // Server should disconnect us. Verify by trying to send a valid JoinMsg
    // and getting no Welcome back within a short window.
    sendMsg(sock, chess::net::JoinMsg{"Spammer"});

    bool gotWelcome = false;
    pollUntil([&]() {
        if (gotWelcome) return true;
        auto m = tryRecv(sock);
        if (m && std::get_if<chess::net::WelcomeMsg>(&*m)) {
            gotWelcome = true;
            return true;
        }
        return false;
    }, 300ms);

    // Should NOT have received a welcome — server disconnected us.
    EXPECT_FALSE(gotWelcome);
}

// ── Spam: rapid valid moves don't crash server ──────────────────────────────

TEST_F(E2eTest, SpamValidMovesNoCrash)
{
    sf::TcpSocket white = connectClient();
    sf::TcpSocket black = connectClient();
    joinBoth(white, black);

    // Flood with invalid moves (wrong turn, illegal) — server should reject
    // each with an error but not crash.
    for (int i = 0; i < 20; ++i) {
        sendMsg(white, chess::net::MoveMsg{"e5"});
        sendMsg(black, chess::net::MoveMsg{"e5"});
    }

    // Drain all error responses.
    auto deadline = std::chrono::steady_clock::now() + 500ms;
    while (std::chrono::steady_clock::now() < deadline) {
        tryRecv(white);
        tryRecv(black);
        std::this_thread::sleep_for(1ms);
    }

    // Server should still be alive — play a real move.
    sendMsg(white, chess::net::MoveMsg{"e4"});
    bool gotMove = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (gotMove) return true;
        auto m = tryRecv(white);
        if (m && std::get_if<chess::net::ServerMoveMsg>(&*m)) {
            gotMove = true;
            return true;
        }
        return false;
    }));
}

// ── Spam: server disconnects after oversized packet ──────────────────────────

TEST_F(E2eTest, OversizedPacketDisconnects)
{
    // Audit: the old body sent 8192 bytes — comfortably BELOW the 16384
    // MaxPacketSize both sides share (the stale comment still said 4096),
    // so nothing oversized was ever sent and the assertion proved only
    // that the join was ignored. A real oversize payload must sever the
    // link deterministically.
    sf::TcpSocket sock = connectClient();

    sf::Packet packet;
    std::vector<unsigned char> big(16384 + 1, 0xAA);
    packet.append(big.data(), big.size());
    [[maybe_unused]] auto s = sock.send(packet);

    // The server answers the oversize by disconnecting: a subsequent
    // receive stops with an error (connection reset) instead of data.
    ASSERT_TRUE(pollUntil([&]() {
        sf::Packet probe;
        auto status = sock.receive(probe);
        return status != sf::Socket::Status::NotReady;
    }));

    // The server itself is untouched: a fresh client's keepalive works.
    sf::TcpSocket alive = connectClient();
    sendMsg(alive, chess::net::PingMsg{});
    ASSERT_TRUE(await<chess::net::PongMsg>(alive).has_value());
}

// ── Reconnect: new pair can play after previous game ended ──────────────────

TEST_F(E2eTest, ReconnectAfterDisconnect)
{
    // First pair: play, then disconnect.
    {
        sf::TcpSocket w1 = connectClient();
        sf::TcpSocket b1 = connectClient();
        joinBoth(w1, b1);

        sendMsg(w1, chess::net::MoveMsg{"e4"});
        bool done = false;
        ASSERT_TRUE(pollUntil([&]() {
            if (done) return true;
            auto mw = tryRecv(w1);
            auto mb = tryRecv(b1);
            if (mw && std::get_if<chess::net::ServerMoveMsg>(&*mw) &&
                mb && std::get_if<chess::net::ServerMoveMsg>(&*mb)) {
                done = true;
                return true;
            }
            return false;
        }));

        // White disconnects mid-game.
        w1.disconnect();

        // Black gets game-over.
        bool bOver = false;
        ASSERT_TRUE(pollUntil([&]() {
            if (bOver) return true;
            auto m = tryRecv(b1);
            if (m && std::get_if<chess::net::GameOverMsg>(&*m)) {
                bOver = true;
                return true;
            }
            return false;
        }));
        b1.disconnect();
    }

    // Second pair: fresh connect, play a move — server must be clean.
    {
        sf::TcpSocket w2 = connectClient();
        sf::TcpSocket b2 = connectClient();
        joinBoth(w2, b2, "Alice", "Bob");

        sendMsg(w2, chess::net::MoveMsg{"d4"});
        bool gotMove = false;
        ASSERT_TRUE(pollUntil([&]() {
            if (gotMove) return true;
            auto m = tryRecv(w2);
            if (m && std::get_if<chess::net::ServerMoveMsg>(&*m)) {
                gotMove = true;
                return true;
            }
            return false;
        }));
    }
}

// ── Leaderboard on a server without a database ──────────────────────────────

TEST_F(E2eTest, LeaderboardWithoutDbIsAnError)
{
    sf::TcpSocket sock = connectClient();
    sendMsg(sock, chess::net::LeaderboardRequestMsg{10});

    bool gotError = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (gotError) return true;
        auto m = tryRecv(sock);
        if (m && std::get_if<chess::net::ErrorMsg>(&*m)) {
            gotError = true;
            return true;
        }
        return false;
    }));
}

// An archive list on a server without a database must say so: the silent
// empty list is indistinguishable from a genuinely empty archive.
TEST_F(E2eTest, ArchiveListWithoutDbIsAnError)
{
    sf::TcpSocket sock = connectClient();
    sendMsg(sock, chess::net::ArchiveRequestMsg{10, false});

    auto err = await<chess::net::ErrorMsg>(sock);
    ASSERT_TRUE(err.has_value());
    EXPECT_EQ(err->message, "This server has no game archive");
}

// ── Lobby-state keepalive (audit) ───────────────────────────────────────────

// The client heartbeats unconditionally and self-kills a link after ~90 s
// without a Pong — every lobby-dwelling connection (no seat: post-failed-
// login retries, archive/leaderboard browsing, arena waiting) used to fall
// through to the "Join first" fallback and be dropped by its own client.
// Pings must be answered in EVERY connection state; seat traffic semantics
// ("Join first" for play verbs from the lobby) stay untouched.
TEST_F(E2eTest, LobbyPingGetsPong)
{
    sf::TcpSocket sock = connectClient();
    sendMsg(sock, chess::net::PingMsg{});

    bool gotPong = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (gotPong) return true;
        auto m = tryRecv(sock);
        if (m && std::get_if<chess::net::PongMsg>(&*m)) {
            gotPong = true;
            return true;
        }
        return false;
    }));

    // The Connected fallback still answers play verbs with "Join first" —
    // the unconditional Pong must not have widened seat routing.
    sendMsg(sock, chess::net::ResignMsg{});
    bool gotJoinFirst = false;
    ASSERT_TRUE(pollUntil([&]() {
        if (gotJoinFirst) return true;
        auto m = tryRecv(sock);
        if (auto* err = m ? std::get_if<chess::net::ErrorMsg>(&*m) : nullptr) {
            gotJoinFirst = err->message == "Join first";
            return true;
        }
        return false;
    }));
    EXPECT_TRUE(gotJoinFirst);
}
