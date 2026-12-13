#include <gtest/gtest.h>

#include <SFML/Network/TcpListener.hpp>
#include <SFML/Network/TcpSocket.hpp>

#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include "connection.h"
#include "connection_pump.h"

#include <chrono>
#include <atomic>
#include <memory>
#include <thread>

using chess::client::Connection;
using chess::client::ConnectionState;

class ConnectionTest : public ::testing::Test {
protected:
    struct TestServer {
        sf::TcpListener listener;
        std::unique_ptr<sf::TcpSocket> client;
        unsigned short port = 0;

        bool accept() {
            client = std::make_unique<sf::TcpSocket>();
            return listener.accept(*client) == sf::Socket::Status::Done;
        }

        std::optional<chess::net::ClientMessage> receiveClient() {
            sf::Packet packet;
            client->setBlocking(true);
            if (client->receive(packet) != sf::Socket::Status::Done) return std::nullopt;
            return chess::net::deserializeClient(packet);
        }

        std::optional<chess::net::ServerMessage> receive() {
            sf::Packet packet;
            client->setBlocking(true);
            if (client->receive(packet) != sf::Socket::Status::Done) return std::nullopt;
            return chess::net::deserializeServer(packet);
        }

        bool send(const chess::net::ServerMessage& msg) {
            sf::Packet packet;
            chess::net::serialize(packet, msg);
            return client->send(packet) == sf::Socket::Status::Done;
        }

        void close() {
            if (client) client->disconnect();
            listener.close();
        }
    };

    void SetUp() override {
        server_ = std::make_unique<TestServer>();
        ASSERT_EQ(server_->listener.listen(0), sf::Socket::Status::Done);
        server_->port = server_->listener.getLocalPort();
    }

    void TearDown() override {
        if (server_) server_->close();
    }

    bool waitForConnected(Connection& conn, int timeoutMs = 2000) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (conn.state() == ConnectionState::Connecting &&
               std::chrono::steady_clock::now() < deadline) {
            conn.poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        conn.poll();
        return conn.state() == ConnectionState::Connected;
    }

    std::unique_ptr<TestServer> server_;
};

TEST_F(ConnectionTest, ConnectAndDisconnect)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    EXPECT_EQ(conn.state(), ConnectionState::Connecting);

    ASSERT_TRUE(waitForConnected(conn));
    EXPECT_EQ(conn.state(), ConnectionState::Connected);

    conn.disconnect();
    EXPECT_EQ(conn.state(), ConnectionState::Disconnected);
}

TEST_F(ConnectionTest, ConnectInvalidAddress)
{
    Connection conn;
    conn.connect("not.a.valid.host", 12345);
    // Name resolution runs on the connect thread now (it used to block the
    // render loop), so the failure arrives through poll().
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{15};
    while (conn.state() == ConnectionState::Connecting &&
           std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    conn.poll();
    EXPECT_EQ(conn.state(), ConnectionState::Disconnected);
    EXPECT_FALSE(conn.error().empty());
}

// Round-11 audit: a protocol failure (packet over the shared 16384-byte
// budget, heartbeat timeout, bad-message budget) only flipped state_ — the
// TCP socket stayed open, so the server kept a phantom client that never
// read or closed while the screens stopped polling.
TEST_F(ConnectionTest, ProtocolFailureClosesTheSocket)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));
    ASSERT_TRUE(server_->accept());

    sf::Packet huge;
    huge << std::string(16385, 'x');
    ASSERT_EQ(server_->client->send(huge), sf::Socket::Status::Done);

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (conn.state() != ConnectionState::Disconnected &&
           std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_EQ(conn.state(), ConnectionState::Disconnected);
    EXPECT_EQ(conn.error(), "Packet too large");

    sf::Packet sink;
    sf::Socket::Status status = sf::Socket::Status::NotReady;
    server_->client->setBlocking(false);
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        status = server_->client->receive(sink);
        if (status == sf::Socket::Status::Disconnected ||
            status == sf::Socket::Status::Error)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_TRUE(status == sf::Socket::Status::Disconnected ||
                status == sf::Socket::Status::Error)
        << "the client kept the TCP link open after the protocol failure";
}

TEST_F(ConnectionTest, ConnectRefused)
{
    Connection conn;
    conn.connect("127.0.0.1", 1);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{7};
    while (conn.state() == ConnectionState::Connecting &&
           std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    conn.poll();
    EXPECT_EQ(conn.state(), ConnectionState::Disconnected);
}

TEST_F(ConnectionTest, SendReceive)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::thread serverThread([this]() {
        server_->accept();
    });
    serverThread.join();

    conn.send(chess::net::JoinMsg{"Alice"});
    conn.poll();

    auto serverMsg = server_->receiveClient();
    ASSERT_TRUE(serverMsg.has_value());
    auto* join = std::get_if<chess::net::JoinMsg>(&*serverMsg);
    ASSERT_NE(join, nullptr);
    EXPECT_EQ(join->name, "Alice");

    conn.disconnect();
}

TEST_F(ConnectionTest, ReceiveFromServer)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::thread serverThread([this]() {
        server_->accept();
        server_->send(chess::net::PongMsg{});
    });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (!conn.hasMessages() && std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    serverThread.join();

    ASSERT_TRUE(conn.hasMessages());
    auto msg = conn.nextMessage();
    EXPECT_TRUE(std::get_if<chess::net::PongMsg>(&msg));

    conn.disconnect();
}

TEST_F(ConnectionTest, SendWhileDisconnected)
{
    Connection conn;
    conn.send(chess::net::JoinMsg{"test"});
    EXPECT_FALSE(conn.hasMessages());
    EXPECT_EQ(conn.state(), ConnectionState::Disconnected);
}

TEST_F(ConnectionTest, ServerDisconnect)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::thread serverThread([this]() {
        server_->accept();
        server_->close();
    });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (conn.state() == ConnectionState::Connected &&
           std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    EXPECT_EQ(conn.state(), ConnectionState::Disconnected);
    EXPECT_EQ(conn.error(), "Connection lost");

    serverThread.join();
}

TEST_F(ConnectionTest, PingPong)
{
    Connection conn(std::chrono::milliseconds{10}, std::chrono::milliseconds{200});
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::atomic<bool> serverDone{false};
    std::thread serverThread([this, &serverDone]() {
        server_->accept();
        // Non-blocking: the main thread closes the socket below, and
        // closing an fd another thread is blocked reading is a race.
        server_->client->setBlocking(false);
        while (!serverDone) {
            sf::Packet packet;
            auto status = server_->client->receive(packet);
            if (status == sf::Socket::Status::Disconnected ||
                status == sf::Socket::Status::Error) {
                break;
            }
            if (status == sf::Socket::Status::Done) {
                auto msg = chess::net::deserializeClient(packet);
                if (msg && std::get_if<chess::net::PingMsg>(&*msg)) {
                    server_->send(chess::net::PongMsg{});
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{1};
    while (std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        if (conn.state() != ConnectionState::Connected) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    EXPECT_EQ(conn.state(), ConnectionState::Connected);

    conn.disconnect();
    serverDone = true;
    // Join before closing: the reader must not be inside receive() when the
    // fd goes away (TSan: close vs recv on the same descriptor).
    serverThread.join();
    server_->close();
}

TEST_F(ConnectionTest, PongTimeout)
{
    Connection conn(std::chrono::milliseconds{10}, std::chrono::milliseconds{50});
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::atomic<bool> serverAccepted{false};
    std::thread serverThread([this, &serverAccepted]() {
        server_->accept();
        serverAccepted = true;
        server_->client->setBlocking(false);
        for (;;) {
            sf::Packet packet;
            auto status = server_->client->receive(packet);
            if (status == sf::Socket::Status::Disconnected ||
                status == sf::Socket::Status::Error) {
                break;
            }
        }
    });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (conn.state() == ConnectionState::Connected &&
           std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    EXPECT_EQ(conn.state(), ConnectionState::Disconnected);
    EXPECT_EQ(conn.error(), "Connection timed out");

    while (!serverAccepted.load())
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

    // The timed-out Connection closed its end, so the reader exits on its
    // own; join before closing the fd it was reading.
    serverThread.join();
    server_->close();
}

TEST_F(ConnectionTest, JoinAndWelcome)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::atomic<bool> serverOk{false};
    std::thread serverThread([this, &serverOk]() {
        server_->accept();
        auto msg = server_->receiveClient();
        if (!msg) return;
        auto* join = std::get_if<chess::net::JoinMsg>(&*msg);
        if (!join || join->name != "Alice") return;
        serverOk = true;
        server_->send(chess::net::WelcomeMsg{chess::Color::White, "Bob"});
        server_->send(chess::net::OpponentJoinedMsg{"Bob"});
    });

    conn.join("Alice");

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        if (conn.messageCount() >= 2) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    serverThread.join();
    ASSERT_TRUE(serverOk);
    ASSERT_GE(conn.messageCount(), 2u);
    auto welcome = conn.nextMessage();
    auto* w = std::get_if<chess::net::WelcomeMsg>(&welcome);
    ASSERT_NE(w, nullptr);
    EXPECT_EQ(w->color, chess::Color::White);
    EXPECT_EQ(w->opponent, "Bob");

    auto joined = conn.nextMessage();
    auto* j = std::get_if<chess::net::OpponentJoinedMsg>(&joined);
    ASSERT_NE(j, nullptr);
    EXPECT_EQ(j->name, "Bob");

    conn.disconnect();
}

TEST_F(ConnectionTest, MoveAndChat)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::atomic<bool> serverOk{false};
    std::thread serverThread([this, &serverOk]() {
        server_->accept();
        auto join = server_->receiveClient();
        server_->send(chess::net::WelcomeMsg{chess::Color::Black, "Alice"});
        server_->send(chess::net::OpponentJoinedMsg{"Alice"});
        server_->send(chess::net::ServerMoveMsg{"e4"});

        auto move = server_->receiveClient();
        if (!move) return;
        auto* m = std::get_if<chess::net::ChatMsg>(&*move);
        if (!m || m->text != "Hello!") return;
        serverOk = true;
    });

    conn.join("Bob");

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    int received = 0;
    while (received < 3 && std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        while (conn.hasMessages()) {
            auto msg = conn.nextMessage();
            if (std::get_if<chess::net::WelcomeMsg>(&msg)) ++received;
            if (std::get_if<chess::net::OpponentJoinedMsg>(&msg)) ++received;
            if (std::get_if<chess::net::ServerMoveMsg>(&msg)) ++received;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    ASSERT_EQ(received, 3);

    conn.send(chess::net::ChatMsg{"Hello!"});
    conn.poll();

    serverThread.join();
    ASSERT_TRUE(serverOk);
    conn.disconnect();
}

TEST_F(ConnectionTest, ErrorFromServer)
{
    Connection conn;
    conn.connect("127.0.0.1", server_->port);
    ASSERT_TRUE(waitForConnected(conn));

    std::thread serverThread([this]() {
        server_->accept();
        server_->send(chess::net::ErrorMsg{"Name taken"});
    });

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (!conn.hasMessages() && std::chrono::steady_clock::now() < deadline) {
        conn.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    serverThread.join();

    ASSERT_TRUE(conn.hasMessages());
    auto msg = conn.nextMessage();
    auto* err = std::get_if<chess::net::ErrorMsg>(&msg);
    ASSERT_NE(err, nullptr);
    EXPECT_EQ(err->message, "Name taken");

    conn.disconnect();
}

// Audit 10.2: the pushed archive screen over a live match link hands the
// rematch conversation back to the game-over screen underneath; only the
// two rematch messages are "not mine".
TEST(RematchConversationHandover, OnlyRematchMessagesAreForeign)
{
    chess::net::ServerMessage request =
        chess::net::ServerRematchRequestMsg{};
    chess::net::ServerMessage decline =
        chess::net::ServerRematchDeclineMsg{true};
    EXPECT_TRUE(chess::client::isRematchConversation(request));
    EXPECT_TRUE(chess::client::isRematchConversation(decline));

    chess::net::ServerMessage archive =
        chess::net::ArchiveListMsg{};
    EXPECT_FALSE(chess::client::isRematchConversation(archive));

    chess::net::ServerMessage welcome = chess::net::WelcomeMsg{};
    EXPECT_FALSE(chess::client::isRematchConversation(welcome));
}

// Audit 13: a foreign front message used to be unread back onto the inbox
// front immediately, so it was re-read every frame and every message behind
// it starved — the explorer reply never arrived and a pairing WelcomeMsg
// queued behind an arena broadcast left the opponent in a phantom game.
TEST(PumpPairing, DrainsPastForeignMessagesAndKeepsTheHandover)
{
    Connection conn;
    // unreadMessage pushes to the front: inject backwards for inbox order
    // [ServerRematchDecline, Profile, Welcome].
    conn.unreadMessage(chess::net::WelcomeMsg{});
    conn.unreadMessage(chess::net::ProfileMsg{"Ada", 1600.0, 90.0, false});
    conn.unreadMessage(chess::net::ServerRematchDeclineMsg{false});

    bool welcomed = false;
    std::string profileName;
    const bool handover = chess::client::drainPairing(conn,
        [&welcomed](const chess::net::WelcomeMsg&) { welcomed = true; },
        [&profileName](const chess::net::ProfileMsg& p) {
            profileName = p.name;
        });

    EXPECT_TRUE(handover);
    EXPECT_TRUE(welcomed);
    EXPECT_EQ(profileName, "Ada");
    ASSERT_EQ(conn.messageCount(), 1u);
    EXPECT_TRUE(std::holds_alternative<chess::net::ServerRematchDeclineMsg>(
        conn.nextMessage()));
}

TEST(PumpPairing, HandsEveryUnclaimedMessageBackInOrder)
{
    Connection conn;
    conn.unreadMessage(chess::net::ErrorMsg{"second"});
    conn.unreadMessage(chess::net::ServerRematchRequestMsg{});
    // Inbox order: [ServerRematchRequest, Error].

    const bool handover = chess::client::drainPairing(conn,
        [](const chess::net::WelcomeMsg&) {},
        [](const chess::net::ProfileMsg&) {});
    EXPECT_FALSE(handover);
    ASSERT_EQ(conn.messageCount(), 2u);
    EXPECT_TRUE(std::holds_alternative<chess::net::ServerRematchRequestMsg>(
        conn.nextMessage()));
    auto error = conn.nextMessage();
    ASSERT_TRUE(std::holds_alternative<chess::net::ErrorMsg>(error));
    EXPECT_EQ(std::get<chess::net::ErrorMsg>(error).message, "second");
}

TEST(PumpPairing, ExtraClaimsItsMessagesAndTheRestStillFlows)
{
    Connection conn;
    conn.unreadMessage(chess::net::ErrorMsg{"unowned"});
    conn.unreadMessage(chess::net::ExplorerReplyMsg{});
    // Inbox order: [ExplorerReply, Error].

    bool sawReply = false;
    const bool handover = chess::client::drainPairing(conn,
        [](const chess::net::WelcomeMsg&) {},
        [](const chess::net::ProfileMsg&) {},
        [&sawReply](const chess::net::ServerMessage& msg) {
            if (!std::holds_alternative<chess::net::ExplorerReplyMsg>(msg))
                return false;
            sawReply = true;
            return true;
        });
    EXPECT_FALSE(handover);
    EXPECT_TRUE(sawReply);
    ASSERT_EQ(conn.messageCount(), 1u);
    EXPECT_TRUE(std::holds_alternative<chess::net::ErrorMsg>(
        conn.nextMessage()));
}
