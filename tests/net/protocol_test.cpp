#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include <gtest/gtest.h>
#include <SFML/Network/Packet.hpp>

#include <initializer_list>
#include <type_traits>

namespace chess {
namespace net {
namespace {

sf::Packet serializeClient(const ClientMessage& msg)
{
    sf::Packet p;
    serialize(p, msg);
    return p;
}

sf::Packet serializeServer(const ServerMessage& msg)
{
    sf::Packet p;
    serialize(p, msg);
    return p;
}

sf::Packet freshPacket(const sf::Packet& src)
{
    sf::Packet p;
    p.append(src.getData(), src.getDataSize());
    return p;
}

// ── Client round-trip ───────────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientJoin)
{
    ClientMessage msg = JoinMsg{"Alice"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<JoinMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
}

TEST(ProtocolRoundTrip, ClientMove)
{
    ClientMessage msg = MoveMsg{"e4"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<MoveMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->san, "e4");
}

TEST(ProtocolRoundTrip, ClientDrawOffer)
{
    ClientMessage msg = DrawOfferMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<DrawOfferMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientDrawAccept)
{
    ClientMessage msg = DrawAcceptMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<DrawAcceptMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientDrawDecline)
{
    ClientMessage msg = DrawDeclineMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<DrawDeclineMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientResign)
{
    ClientMessage msg = ResignMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<ResignMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientChat)
{
    ClientMessage msg = ChatMsg{"hello world"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ChatMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->text, "hello world");
}

TEST(ProtocolRoundTrip, ClientPing)
{
    ClientMessage msg = PingMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<PingMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientJoinEmptyName)
{
    ClientMessage msg = JoinMsg{""};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<JoinMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "");
}

TEST(ProtocolRoundTrip, ClientMoveEmptySan)
{
    ClientMessage msg = MoveMsg{""};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<MoveMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->san, "");
}

TEST(ProtocolRoundTrip, ClientChatEmptyText)
{
    ClientMessage msg = ChatMsg{""};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ChatMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->text, "");
}

TEST(ProtocolRoundTrip, ClientLogin)
{
    ClientMessage msg = LoginMsg{"Alice", "s3cret"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<LoginMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
    EXPECT_EQ(m->password, "s3cret");
}

TEST(ProtocolRoundTrip, ClientArchiveRequest)
{
    ClientMessage msg = ArchiveRequestMsg{25, true};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ArchiveRequestMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->limit, 25);
    EXPECT_TRUE(m->mineOnly);
}

TEST(ProtocolRoundTrip, ClientArchiveGet)
{
    ClientMessage msg = ArchiveGetMsg{17};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ArchiveGetMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->id, 17);
}

TEST(ProtocolGarbage, ClientArchiveGetNegativeId)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(10); // ArchiveGet tag
    p << static_cast<std::int64_t>(-5);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolRoundTrip, ClientLeaderboardRequest)
{
    ClientMessage msg = LeaderboardRequestMsg{25};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<LeaderboardRequestMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->limit, 25);
}

TEST(ProtocolRoundTrip, ClientLeaderboardRequestDefault)
{
    ClientMessage msg = LeaderboardRequestMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<LeaderboardRequestMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->limit, 50);
}

TEST(ProtocolRoundTrip, ServerArchiveListEmpty)
{
    ServerMessage msg = ArchiveListMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ArchiveListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->games.empty());
}

TEST(ProtocolRoundTrip, ServerArchiveListEntries)
{
    ArchiveEntryMsg a{7, "Ada", "Bob", static_cast<int>(GameResult::WhiteWins),
                      1729000000, true};
    ArchiveEntryMsg b{9, "Eve", "Mallory", static_cast<int>(GameResult::Draw),
                      1729000500, false};
    ServerMessage msg = ArchiveListMsg{{a, b}};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ArchiveListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->games.size(), 2u);
    EXPECT_EQ(m->games[0].id, 7);
    EXPECT_EQ(m->games[0].whiteName, "Ada");
    EXPECT_EQ(m->games[0].blackName, "Bob");
    EXPECT_EQ(m->games[0].result, static_cast<int>(GameResult::WhiteWins));
    EXPECT_EQ(m->games[0].playedAt, 1729000000);
    EXPECT_TRUE(m->games[0].rated);
    EXPECT_EQ(m->games[1].id, 9);
    EXPECT_EQ(m->games[1].result, static_cast<int>(GameResult::Draw));
    EXPECT_FALSE(m->games[1].rated);
}

TEST(ProtocolRoundTrip, ServerArchiveGame)
{
    ServerMessage msg = ArchiveGameMsg{
        42, "Ada", "Bob",
        static_cast<int>(GameResult::BlackWins),
        static_cast<int>(GameOverReason::Checkmate),
        "3+2", "", "e4 e5 Nf3 Nc6 Bb5 a6", 1729000100, true,
        "antichess"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ArchiveGameMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->id, 42);
    EXPECT_EQ(m->whiteName, "Ada");
    EXPECT_EQ(m->blackName, "Bob");
    EXPECT_EQ(m->result, static_cast<int>(GameResult::BlackWins));
    EXPECT_EQ(m->reason, static_cast<int>(GameOverReason::Checkmate));
    EXPECT_EQ(m->timeControl, "3+2");
    EXPECT_EQ(m->startFen, "");
    EXPECT_EQ(m->sanMoves, "e4 e5 Nf3 Nc6 Bb5 a6");
    EXPECT_EQ(m->playedAt, 1729000100);
    EXPECT_TRUE(m->rated);
    EXPECT_EQ(m->variant, "antichess");
}

TEST(ProtocolRoundTrip, ServerErrorEmptyMessage)
{
    ServerMessage msg = ErrorMsg{""};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ErrorMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->message, "");
}

// ── Server round-trip ───────────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ServerWelcome)
{
    ServerMessage msg = WelcomeMsg{Color::White, "Bob", 1650.0, 132.5, true};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<WelcomeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->color, Color::White);
    EXPECT_EQ(m->opponent, "Bob");
    EXPECT_DOUBLE_EQ(m->rating, 1650.0);
    EXPECT_DOUBLE_EQ(m->deviation, 132.5);
    EXPECT_TRUE(m->rated);
}

TEST(ProtocolRoundTrip, ServerWelcomeBlack)
{
    ServerMessage msg = WelcomeMsg{Color::Black, "Alice"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<WelcomeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->color, Color::Black);
    EXPECT_EQ(m->opponent, "Alice");
}

TEST(ProtocolRoundTrip, ServerOpponentJoined)
{
    ServerMessage msg = OpponentJoinedMsg{"Eve"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<OpponentJoinedMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Eve");
}

TEST(ProtocolRoundTrip, ServerOpponentLeft)
{
    ServerMessage msg = OpponentLeftMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<OpponentLeftMsg>(*result));
}

TEST(ProtocolRoundTrip, ServerMove)
{
    ServerMessage msg = ServerMoveMsg{"Nf3"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ServerMoveMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->san, "Nf3");
}

TEST(ProtocolRoundTrip, ServerDrawOffer)
{
    ServerMessage msg = ServerDrawOfferMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<ServerDrawOfferMsg>(*result));
}

TEST(ProtocolRoundTrip, ServerGameOver)
{
    ServerMessage msg = GameOverMsg{GameResult::WhiteWins, GameOverReason::Checkmate};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<GameOverMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->result, GameResult::WhiteWins);
    EXPECT_EQ(m->reason, GameOverReason::Checkmate);
}

TEST(ProtocolRoundTrip, ServerGameOverTimeout)
{
    ServerMessage msg = GameOverMsg{GameResult::BlackWins, GameOverReason::Timeout};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<GameOverMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->reason, GameOverReason::Timeout);
}

// ── 11.1 clock fields ───────────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientJoinCarriesTimeControl)
{
    ClientMessage msg = JoinMsg{"Alice", "5+3"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<JoinMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
    EXPECT_EQ(m->timeControl, "5+3");
}

TEST(ProtocolRoundTrip, ClientJoinUnlimitedRoundTripsEmptyTimeControl)
{
    ClientMessage msg = JoinMsg{"Alice", ""};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<JoinMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
    EXPECT_EQ(m->timeControl, "");
    EXPECT_TRUE(parseTimeControl(m->timeControl).unlimited);
}

TEST(ProtocolRoundTrip, ServerWelcomeCarriesTimeControl)
{
    ServerMessage msg = WelcomeMsg{Color::White, "Bob", 1500.0, 350.0, true, "10+0"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<WelcomeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->timeControl, "10+0");
}

TEST(ProtocolRoundTrip, ServerWelcomeCarriesResumeToken)
{
    // 11.2: every seat gets its rejoin credential with the welcome.
    ServerMessage msg = WelcomeMsg{Color::White, "Bob", 1500.0, 350.0, true,
                                   "10+0", "deadbeefcafe"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<WelcomeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->resumeToken, "deadbeefcafe");
}

// ── 12.1 variant fields ─────────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientJoinCarriesVariant)
{
    ClientMessage msg = JoinMsg{"Alice", "5+3", "chess960"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<JoinMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->variant, "chess960");
}

TEST(ProtocolRoundTrip, ClientJoinVariantDefaultsEmpty)
{
    ClientMessage msg = JoinMsg{"Alice", "5+3"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<JoinMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->variant, "");
}

TEST(ProtocolRoundTrip, ServerWelcomeCarriesVariantAndStartFen)
{
    ServerMessage msg = WelcomeMsg{Color::White, "Bob", 1500.0, 350.0, true,
                                   "10+0", "deadbeefcafe", "chess960",
                                   "bqnb1rkr/pppppppp/8/8/8/8/PPPPPPPP/BQNB1RKR w KQkq - 0 1"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<WelcomeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->variant, "chess960");
    EXPECT_EQ(m->startFen,
              "bqnb1rkr/pppppppp/8/8/8/8/PPPPPPPP/BQNB1RKR w KQkq - 0 1");
}

TEST(ProtocolRoundTrip, ServerWelcomeCarriesSwissRounds)
{
    ServerMessage msg = WelcomeMsg{Color::Black, "Bob", 1500.0, 350.0, false,
                                   "", "", "", "", true, 5};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<WelcomeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->arena);
    EXPECT_EQ(m->rounds, 5);
}

TEST(ProtocolGarbage, ServerWelcomeRoundOutOfRangeFails)
{
    for (int rounds : {-1, 8}) {
        ServerMessage msg = WelcomeMsg{Color::White, "Bob", 1500.0, 350.0,
                                       false, "", "", "", "", true, rounds};
        sf::Packet p = freshPacket(serializeServer(msg));
        EXPECT_FALSE(deserializeServer(p).has_value()) << rounds;
    }
}

TEST(ProtocolGarbage, ClientJoinLegacyShapeFails)
{
    // Append-only v2: a pre-12.1 Join packet (no variant field) must fail
    // to deserialize, never parse as a standard-shape message.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(0) << std::string("Alice")
      << std::string("5+3");
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ServerWelcomeLegacyShapeFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(0) << static_cast<int>(0)
      << std::string("Bob") << 1500.0 << 350.0 << uint8_t{0}
      << std::string("10+0") << std::string("deadbeef");
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(SanitizeVariant, ExactMatchOnly)
{
    EXPECT_EQ(sanitizeVariant("chess960"), "chess960");
    EXPECT_EQ(sanitizeVariant(""), "");
    EXPECT_EQ(sanitizeVariant("Chess960"), "");   // casing is not an alias
    EXPECT_EQ(sanitizeVariant("chess 960"), "");
    EXPECT_EQ(sanitizeVariant("960"), "");
    EXPECT_EQ(sanitizeVariant("atomic"), "");
    EXPECT_EQ(sanitizeVariant("chess960x"), "");
}

// ── 11.2 resume ─────────────────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientResume)
{
    ClientMessage msg = ResumeMsg{"deadbeefcafe"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ResumeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->token, "deadbeefcafe");
}

TEST(ProtocolGarbage, ClientResumeEmptyToken)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(12) << std::string();
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ClientResumeOversizedToken)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(12)
      << std::string(65, 'a'); // one past the wire guard
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolRoundTrip, ServerResumeState)
{
    ResumeStateMsg msg;
    msg.color = Color::Black;
    msg.opponent = "Alice";
    msg.rating = 1727.5;
    msg.deviation = 88.0;
    msg.rated = true;
    msg.timeControl = "5+3";
    msg.fen = "rnbqkbnr/pppppppp/8/8/4P3/8/8/RNBQKBNR b KQkq - 0 1";
    msg.sans = {"e4", "e5", "Nf3"};
    msg.whiteRemainingMs = 300000;
    msg.blackRemainingMs = 291250;
    sf::Packet p = freshPacket(serializeServer(ServerMessage{msg}));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ResumeStateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->color, Color::Black);
    EXPECT_EQ(m->opponent, "Alice");
    EXPECT_DOUBLE_EQ(m->rating, 1727.5);
    EXPECT_DOUBLE_EQ(m->deviation, 88.0);
    EXPECT_TRUE(m->rated);
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->fen, msg.fen);
    ASSERT_EQ(m->sans.size(), 3u);
    EXPECT_EQ(m->sans[2], "Nf3");
    EXPECT_EQ(m->whiteRemainingMs, 300000);
    EXPECT_EQ(m->blackRemainingMs, 291250);
}

TEST(ProtocolRoundTrip, ServerResumeStateUnlimitedEmptySanList)
{
    ResumeStateMsg msg; // defaults: unlimited, no moves
    sf::Packet p = freshPacket(serializeServer(ServerMessage{msg}));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ResumeStateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->sans.empty());
    EXPECT_EQ(m->whiteRemainingMs, 0);
    EXPECT_EQ(m->blackRemainingMs, 0);
}

TEST(ProtocolGarbage, ServerResumeStateMissingClockFields)
{
    // A packet cut before both clock figures must not parse.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(14)
      << static_cast<int>(Color::White) << std::string("Bob")
      << 1500.0 << 350.0 << static_cast<uint8_t>(0)
      << std::string() << std::string() << static_cast<int32_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerResumeStateMovesTooMany)
{
    // Declared SAN count beyond the cap must be refused without reading.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(14)
      << static_cast<int>(Color::White) << std::string("Bob")
      << 1500.0 << 350.0 << static_cast<uint8_t>(0)
      << std::string() << std::string() << static_cast<int32_t>(513);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerResumeStateNegativeMoves)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(14)
      << static_cast<int>(Color::White) << std::string("Bob")
      << 1500.0 << 350.0 << static_cast<uint8_t>(0)
      << std::string() << std::string() << static_cast<int32_t>(-1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerResumeStateNegativeClock)
{
    // Clocks never carry negative time on the wire.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(14)
      << static_cast<int>(Color::White) << std::string("Bob")
      << 1500.0 << 350.0 << static_cast<uint8_t>(0)
      << std::string() << std::string() << static_cast<int32_t>(0)
      << static_cast<int32_t>(-1) << static_cast<int32_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolRoundTrip, ServerOpponentReconnecting)
{
    ServerMessage msg = OpponentReconnectingMsg{30};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<OpponentReconnectingMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->graceSeconds, 30);
}

TEST(ProtocolGarbage, ServerOpponentReconnectingNegativeGrace)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(15)
      << static_cast<int32_t>(-5);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolRoundTrip, ServerOpponentResumed)
{
    ServerMessage msg = OpponentResumedMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<OpponentResumedMsg>(*result));
}

TEST(ProtocolRoundTrip, ServerMoveCarriesRemainingMs)
{
    ServerMessage msg = ServerMoveMsg{"e4", 298500};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ServerMoveMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->san, "e4");
    EXPECT_EQ(m->remainingMs, 298500);
}

// Negative remaining is corrupt/hostile: the wire never produces it.
TEST(ProtocolRoundTrip, ServerMoveRejectsNegativeRemainingMs)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(3) << std::string("e4")
      << static_cast<int32_t>(-1);
    auto result = deserializeServer(p);
    EXPECT_FALSE(result.has_value());
}

// ── time-control parsing ────────────────────────────────────────────────────

TEST(ParseTimeControl, ValidForms)
{
    auto tc = parseTimeControl("5+3");
    ASSERT_FALSE(tc.unlimited);
    EXPECT_EQ(tc.baseSeconds, 5);
    EXPECT_EQ(tc.incrementSeconds, 3);

    tc = parseTimeControl("90+0");
    ASSERT_FALSE(tc.unlimited);
    EXPECT_EQ(tc.baseSeconds, 90);
    EXPECT_EQ(tc.incrementSeconds, 0);

    tc = parseTimeControl("0+3"); // increment-only: the clock still runs
    ASSERT_FALSE(tc.unlimited);
    EXPECT_EQ(tc.baseSeconds, 0);
    EXPECT_EQ(tc.incrementSeconds, 3);
}

TEST(ParseTimeControl, MalformedIsUnlimited)
{
    EXPECT_TRUE(parseTimeControl("").unlimited);
    EXPECT_TRUE(parseTimeControl("5").unlimited);
    EXPECT_TRUE(parseTimeControl("5+").unlimited);
    EXPECT_TRUE(parseTimeControl("+3").unlimited);
    EXPECT_TRUE(parseTimeControl("5+a").unlimited);
    EXPECT_TRUE(parseTimeControl("a+3").unlimited);
    EXPECT_TRUE(parseTimeControl("5+3 ").unlimited);
    EXPECT_TRUE(parseTimeControl("0+0").unlimited); // zeroed = no clock
}

// Audit: absurd digit fields degrade to unlimited, never throw — stoll's
// out_of_range used to escape the digits-only validation (which happily
// passes for any number of digits) and would have terminated the process
// at a new callsite. The audit also tightened the usable ceiling: clock
// figures ride the wire as int32 milliseconds, so a field whose
// millisecond value cannot survive that cast is a malformed payload, not
// a time control. A base of 0 stays legal (increment-only form, the
// quick-timeout e2e fixture).
TEST(ParseTimeControl, OverflowingDigitsAreUnlimited)
{
    EXPECT_TRUE(parseTimeControl("99999999999999999999+0").unlimited);
    EXPECT_TRUE(parseTimeControl("0+99999999999999999999").unlimited);
    EXPECT_TRUE(parseTimeControl("99999999999999999999+1").unlimited);
    // Past the clock-expressible range (int32 ms): unlimited.
    EXPECT_TRUE(parseTimeControl("999999999999999+0").unlimited);
    EXPECT_TRUE(parseTimeControl("35792+0").unlimited);
    EXPECT_TRUE(parseTimeControl("5+35792").unlimited);
    // The legal ceiling still parses (35791 units * 60000 < 2^31 - 1).
    auto tc = parseTimeControl("35791+35791");
    ASSERT_FALSE(tc.unlimited);
    EXPECT_EQ(tc.baseSeconds, 35791);
    EXPECT_EQ(tc.incrementSeconds, 35791);
}

// 22.2: daily/correspondence pacing rides the same TC fields as "<days>d".
TEST(ParseDailyTimeControl, ValidForms)
{
    EXPECT_EQ(parseDailyTimeControl("1d"), 1);
    EXPECT_EQ(parseDailyTimeControl("3d"), 3);
    EXPECT_EQ(parseDailyTimeControl("7d"), 7);
    EXPECT_EQ(parseDailyTimeControl("14d"), 14);
}

TEST(ParseDailyTimeControl, MalformedIsNotADailyControl)
{
    // The wire range is 1..14 days; the parser also refuses anything that
    // is not digits followed by exactly one 'd'.
    for (const char* tc : {"", "d", "0d", "15d", "99d", "1dd", "1d+0",
                           "1 d", " 1d", "3", "3D", "-1d"}) {
        EXPECT_FALSE(parseDailyTimeControl(tc).has_value()) << tc;
    }
}

TEST(ParseDailyTimeControl, DailyFormIsNeverALiveClock)
{
    // A daily control must never start a MatchClock: the live parser reads
    // it as unlimited, so a live match cannot be spawned from one.
    for (const char* tc : {"1d", "3d", "7d", "14d"}) {
        const auto live = parseTimeControl(tc);
        EXPECT_TRUE(live.unlimited) << tc;
        EXPECT_EQ(live.baseSeconds, 0) << tc;
        EXPECT_EQ(live.incrementSeconds, 0) << tc;
    }
}

TEST(ProtocolRoundTrip, ServerGameOverDraw)
{
    ServerMessage msg = GameOverMsg{GameResult::Draw, GameOverReason::Stalemate};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<GameOverMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->result, GameResult::Draw);
    EXPECT_EQ(m->reason, GameOverReason::Stalemate);
}

TEST(ProtocolRoundTrip, ServerChat)
{
    ServerMessage msg = ServerChatMsg{"Alice", "good game"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ServerChatMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
    EXPECT_EQ(m->text, "good game");
}

TEST(ProtocolRoundTrip, ServerPong)
{
    ServerMessage msg = PongMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<PongMsg>(*result));
}

TEST(ProtocolRoundTrip, ServerError)
{
    ServerMessage msg = ErrorMsg{"illegal move"};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ErrorMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->message, "illegal move");
}

TEST(ProtocolRoundTrip, ServerProfile)
{
    ServerMessage msg = ProfileMsg{"Alice", 1487.25, 201.75, false};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ProfileMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
    EXPECT_DOUBLE_EQ(m->rating, 1487.25);
    EXPECT_DOUBLE_EQ(m->deviation, 201.75);
    EXPECT_FALSE(m->isGuest);
}

TEST(ProtocolRoundTrip, ServerLeaderboardListEmpty)
{
    ServerMessage msg = LeaderboardListMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<LeaderboardListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->players.empty());
}

TEST(ProtocolRoundTrip, ServerLeaderboardListEntries)
{
    LeaderboardEntryMsg a{"Ada", 1731.5, 82.25, 12, 3, 2};
    LeaderboardEntryMsg b{"Bob", 1213.0, 154.75, 1, 9, 0};
    ServerMessage msg = LeaderboardListMsg{{a, b}};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<LeaderboardListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->players.size(), 2u);
    EXPECT_EQ(m->players[0].name, "Ada");
    EXPECT_DOUBLE_EQ(m->players[0].rating, 1731.5);
    EXPECT_DOUBLE_EQ(m->players[0].deviation, 82.25);
    EXPECT_EQ(m->players[0].wins, 12);
    EXPECT_EQ(m->players[0].losses, 3);
    EXPECT_EQ(m->players[0].draws, 2);
    EXPECT_EQ(m->players[1].name, "Bob");
    EXPECT_DOUBLE_EQ(m->players[1].rating, 1213.0);
    EXPECT_EQ(m->players[1].losses, 9);
}

TEST(ProtocolGarbage, LeaderboardListCountTooLarge)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(13); // LeaderboardList tag
    p << static_cast<std::int32_t>(1 << 20);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, LeaderboardListNegativeCount)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(13);
    p << static_cast<std::int32_t>(-1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, LeaderboardListNegativeCounter)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(13);
    p << static_cast<std::int32_t>(1);
    p << std::string("Ada") << 1500.0 << 350.0
      << static_cast<std::int32_t>(-1)
      << static_cast<std::int32_t>(0)
      << static_cast<std::int32_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, LeaderboardListTruncatedEntry)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(13);
    p << static_cast<std::int32_t>(1);
    p << std::string("Ada") << 1500.0 << 350.0
      << static_cast<std::int32_t>(1); // cut off before losses/draws
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolRoundTrip, ServerProfileGuest)
{
    ServerMessage msg = ProfileMsg{"Guest-1", 1500.0, 350.0, true};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ProfileMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->isGuest);
    EXPECT_DOUBLE_EQ(m->rating, 1500.0);
}

// Ratings/deviations are logistic-curve inputs, never negative on a
// genuine wire — SpectateState already refuses them; Welcome, Profile and
// leaderboard rows must not admit a corrupt/hostile packet either.

TEST(ProtocolGarbage, ServerWelcomeNegativeRatingRefused)
{
    ServerMessage msg = WelcomeMsg{Color::White, "Bob", -1500.0, 132.5, true};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerWelcomeNegativeDeviationRefused)
{
    ServerMessage msg = WelcomeMsg{Color::Black, "Alice", 1500.0, -350.0, false};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerProfileNegativeRatingRefused)
{
    ServerMessage msg = ProfileMsg{"Alice", -1487.25, 201.75, false};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerProfileNegativeDeviationRefused)
{
    ServerMessage msg = ProfileMsg{"Alice", 1487.25, -201.75, false};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerLeaderboardNegativeRatingRefused)
{
    LeaderboardEntryMsg entry{"Alice", -1500.0, 350.0, 1, 0, 0};
    ServerMessage msg = LeaderboardListMsg{{entry}};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerLeaderboardNegativeDeviationRefused)
{
    LeaderboardEntryMsg entry{"Alice", 1500.0, -350.0, 1, 0, 0};
    ServerMessage msg = LeaderboardListMsg{{entry}};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

// Audit: ResumeStateMsg was the one rating-bearing message without the
// v2.0.2 negative guard — a hostile packet's -5e307 rating rendered on
// the resumed seat's opponent card.
TEST(ProtocolGarbage, ServerResumeStateNegativeRatingRefused)
{
    ResumeStateMsg msg;
    msg.color = Color::White;
    msg.opponent = "Bob";
    msg.rating = -1500.0;
    msg.deviation = 350.0;
    sf::Packet p = freshPacket(serializeServer(ServerMessage{msg}));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerResumeStateNegativeDeviationRefused)
{
    ResumeStateMsg msg;
    msg.color = Color::White;
    msg.opponent = "Bob";
    msg.rating = 1500.0;
    msg.deviation = -350.0;
    sf::Packet p = freshPacket(serializeServer(ServerMessage{msg}));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

// ── Takeback (11.3) ─────────────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientTakebackRequest)
{
    ClientMessage msg = TakebackRequestMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<TakebackRequestMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientTakebackAccept)
{
    ClientMessage msg = TakebackAcceptMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<TakebackAcceptMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientTakebackDecline)
{
    ClientMessage msg = TakebackDeclineMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<TakebackDeclineMsg>(*result));
}

TEST(ProtocolRoundTrip, ServerTakebackRequest)
{
    ServerMessage msg = ServerTakebackRequestMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<ServerTakebackRequestMsg>(*result));
}

TEST(ProtocolRoundTrip, ServerTakebackAccepted)
{
    TakebackAcceptedMsg msg;
    msg.sans = {"e4", "e5", "Nf3"};
    sf::Packet p = freshPacket(serializeServer(ServerMessage{msg}));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<TakebackAcceptedMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->sans.size(), 3u);
    EXPECT_EQ(m->sans[0], "e4");
    EXPECT_EQ(m->sans[1], "e5");
    EXPECT_EQ(m->sans[2], "Nf3");
}

TEST(ProtocolRoundTrip, ServerTakebackAcceptedEmpty)
{
    // Accepting with no plies left = the start position again.
    ServerMessage msg = TakebackAcceptedMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<TakebackAcceptedMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->sans.empty());
}

TEST(ProtocolRoundTrip, ServerTakebackDecline)
{
    ServerMessage msg = ServerTakebackDeclineMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<ServerTakebackDeclineMsg>(*result));
}

TEST(ProtocolRoundTrip, ClientRematchTrio)
{
    ClientMessage request = RematchRequestMsg{};
    sf::Packet p = freshPacket(serializeClient(request));
    auto r = deserializeClient(p);
    ASSERT_TRUE(r.has_value());
    EXPECT_TRUE(std::holds_alternative<RematchRequestMsg>(*r));

    ClientMessage accept = RematchAcceptMsg{};
    sf::Packet p2 = freshPacket(serializeClient(accept));
    auto r2 = deserializeClient(p2);
    ASSERT_TRUE(r2.has_value());
    EXPECT_TRUE(std::holds_alternative<RematchAcceptMsg>(*r2));

    ClientMessage decline = RematchDeclineMsg{};
    sf::Packet p3 = freshPacket(serializeClient(decline));
    auto r3 = deserializeClient(p3);
    ASSERT_TRUE(r3.has_value());
    EXPECT_TRUE(std::holds_alternative<RematchDeclineMsg>(*r3));
}

TEST(ProtocolRoundTrip, ServerRematchRequest)
{
    ServerMessage msg = ServerRematchRequestMsg{};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<ServerRematchRequestMsg>(*result));
}

TEST(ProtocolRoundTrip, ServerRematchDeclineCarriesWithdrawn)
{
    ServerMessage plain = ServerRematchDeclineMsg{};
    sf::Packet p = freshPacket(serializeServer(plain));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* decline = std::get_if<ServerRematchDeclineMsg>(&*result);
    ASSERT_NE(decline, nullptr);
    EXPECT_FALSE(decline->withdrawn) << "default decline is not a withdraw";

    ServerMessage withdrawn = ServerRematchDeclineMsg{true};
    sf::Packet p2 = freshPacket(serializeServer(withdrawn));
    auto result2 = deserializeServer(p2);
    ASSERT_TRUE(result2.has_value());
    auto* decline2 = std::get_if<ServerRematchDeclineMsg>(&*result2);
    ASSERT_NE(decline2, nullptr);
    EXPECT_TRUE(decline2->withdrawn) << "the withdrawn flag round-trips";
}

TEST(ProtocolGarbage, TakebackAcceptedCountTooLarge)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(18); // ServerMsgType::TakebackAccepted
    p << static_cast<std::int32_t>(513); // MaxResumeMoves (512) + 1
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, TakebackAcceptedNegativeCount)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(18);
    p << static_cast<std::int32_t>(-1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, TakebackAcceptedTruncatedSans)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(18);
    p << static_cast<std::int32_t>(2);
    p << std::string("e4"); // cut off before the second SAN
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolDebug, TakebackMessages)
{
    EXPECT_EQ(debugString(ClientMessage{TakebackRequestMsg{}}),
              "TakebackRequest{}");
    EXPECT_EQ(debugString(ClientMessage{TakebackAcceptMsg{}}),
              "TakebackAccept{}");
    EXPECT_EQ(debugString(ClientMessage{TakebackDeclineMsg{}}),
              "TakebackDecline{}");
    EXPECT_EQ(debugString(ServerMessage{ServerTakebackRequestMsg{}}),
              "TakebackRequest{}");
    TakebackAcceptedMsg accepted;
    accepted.sans = {"e4", "e5"};
    EXPECT_EQ(debugString(ServerMessage{accepted}), "TakebackAccepted{plies=2}");
    EXPECT_EQ(debugString(ServerMessage{ServerTakebackDeclineMsg{}}),
              "TakebackDecline{}");
}

TEST(ProtocolDebug, RematchMessages)
{
    EXPECT_EQ(debugString(ClientMessage{RematchRequestMsg{}}),
              "RematchRequest{}");
    EXPECT_EQ(debugString(ClientMessage{RematchAcceptMsg{}}),
              "RematchAccept{}");
    EXPECT_EQ(debugString(ClientMessage{RematchDeclineMsg{}}),
              "RematchDecline{}");
    EXPECT_EQ(debugString(ServerMessage{ServerRematchRequestMsg{}}),
              "RematchRequest{}");
    EXPECT_EQ(debugString(ServerMessage{ServerRematchDeclineMsg{}}),
              "RematchDecline{}");
    EXPECT_EQ(debugString(ServerMessage{ServerRematchDeclineMsg{true}}),
              "RematchDecline{withdrawn}");
}

// ── Garbage / truncated packets ─────────────────────────────────────────────

TEST(ProtocolGarbage, EmptyPacket)
{
    sf::Packet empty;
    EXPECT_FALSE(deserializeClient(empty).has_value());
}

TEST(ProtocolGarbage, EmptyPacketServer)
{
    sf::Packet empty;
    EXPECT_FALSE(deserializeServer(empty).has_value());
}

TEST(ProtocolGarbage, SingleByte)
{
    sf::Packet p;
    p << static_cast<uint8_t>(0xFF);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, WrongVersion)
{
    sf::Packet p;
    p << static_cast<uint8_t>(99) << static_cast<uint8_t>(0);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, UnknownClientTag)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion) << static_cast<uint8_t>(0xFF);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, UnknownServerTag)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion) << static_cast<uint8_t>(0xFF);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, TruncatedClientPayload)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion) << static_cast<uint8_t>(0);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, TruncatedServerPayload)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion) << static_cast<uint8_t>(0);
    p << static_cast<int>(Color::White);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, RandomNoiseClient)
{
    sf::Packet p;
    for (int i = 0; i < 64; ++i)
        p << static_cast<uint8_t>(i & 0xFF);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, RandomNoiseServer)
{
    sf::Packet p;
    for (int i = 0; i < 64; ++i)
        p << static_cast<uint8_t>(i & 0xFF);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, InvalidColorValue)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(0)
      << static_cast<int>(2)
      << std::string("opponent");
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, InvalidGameResultValue)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(6)
      << static_cast<int>(99)
      << static_cast<int>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ProfileBadFlag)
{
    // Valid Profile header but flag byte out of range: crafted manually.
    // Tag 10 = Profile.
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(10);
    p << std::string("Alice") << 1400.0 << 300.0;
    p << static_cast<uint8_t>(0xFF);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, WelcomeBadRatedFlag)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(0)
      << static_cast<int>(Color::White)
      << std::string("Bob") << 1650.0 << 132.5;
    p << static_cast<uint8_t>(2)
      << std::string("10+0") << std::string("token");
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, Version1Rejected)
{
    // Protocol bump: v1 packets (e.g. old Welcome shape) must not parse.
    sf::Packet p;
    p << static_cast<uint8_t>(1)
      << static_cast<uint8_t>(0)
      << static_cast<int>(Color::White)
      << std::string("Bob");
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ArchiveListCountTooLarge)
{
    // Declared entry count beyond the cap must be refused without reading.
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(11); // ArchiveList tag
    p << static_cast<std::int32_t>(1 << 20);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ArchiveListNegativeCount)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(11);
    p << static_cast<std::int32_t>(-1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ArchiveListBadResultValue)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(11);
    p << static_cast<std::int32_t>(1);
    p << static_cast<std::int64_t>(1) << std::string("Ada")
      << std::string("Bob") << static_cast<int>(99)
      << static_cast<std::int64_t>(0);
    p << static_cast<uint8_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ArchiveGameBadReasonValue)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(12); // ArchiveGame tag
    p << static_cast<std::int64_t>(1) << std::string("Ada")
      << std::string("Bob") << static_cast<int>(1)
      << static_cast<int>(77)
      << std::string("") << std::string("") << std::string("e4 e5")
      << static_cast<std::int64_t>(0);
    p << static_cast<uint8_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, InvalidGameOverReasonValue)
{
    sf::Packet p;
    p << static_cast<uint8_t>(ProtocolVersion)
      << static_cast<uint8_t>(6)
      << static_cast<int>(0)
      << static_cast<int>(99);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

// ── debugString ─────────────────────────────────────────────────────────────

TEST(ProtocolDebug, ClientMessages)
{
    EXPECT_FALSE(debugString(ClientMessage{JoinMsg{"test"}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{MoveMsg{"e4"}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{DrawOfferMsg{}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{DrawAcceptMsg{}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{DrawDeclineMsg{}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{ResignMsg{}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{ChatMsg{"hi"}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{PingMsg{}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{LoginMsg{"alice", "topsecret"}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{ArchiveRequestMsg{50, false}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{ArchiveGetMsg{3}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{LeaderboardRequestMsg{64}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{SpectateMsg{"Alice"}}).empty());
    EXPECT_FALSE(debugString(ClientMessage{SpectateStopMsg{}}).empty());
}

TEST(ProtocolDebug, ServerMessages)
{
    EXPECT_FALSE(debugString(ServerMessage{WelcomeMsg{Color::White, "Bob"}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{OpponentJoinedMsg{"Eve"}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{OpponentLeftMsg{}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{ServerMoveMsg{"Nf3"}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{ServerDrawOfferMsg{}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{GameOverMsg{GameResult::Draw, GameOverReason::Stalemate}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{ServerChatMsg{"A", "B"}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{PongMsg{}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{ErrorMsg{"nope"}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{ProfileMsg{"Alice", 1500, 350, false}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{ArchiveListMsg{}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{ArchiveGameMsg{
        1, "Ada", "Bob", static_cast<int>(GameResult::Draw),
        static_cast<int>(GameOverReason::AgreedDraw), "", "", "e4 e5", 0, false}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{LeaderboardListMsg{}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{TournamentStateMsg{}}).empty());
    EXPECT_FALSE(debugString(ServerMessage{SpectateStateMsg{}}).empty());
}

TEST(ProtocolDebug, LoginMasksPassword)
{
    const std::string debug = debugString(ClientMessage{LoginMsg{"alice", "topsecret"}});
    EXPECT_EQ(debug.find("topsecret"), std::string::npos);
}

TEST(ProtocolDebug, ClientContainsTypeName)
{
    EXPECT_NE(debugString(ClientMessage{JoinMsg{"x"}}).find("Join"), std::string::npos);
    EXPECT_NE(debugString(ClientMessage{MoveMsg{"x"}}).find("Move"), std::string::npos);
}

TEST(ProtocolDebug, ServerContainsTypeName)
{
    EXPECT_NE(debugString(ServerMessage{WelcomeMsg{Color::White, "x"}}).find("Welcome"), std::string::npos);
    EXPECT_NE(debugString(ServerMessage{GameOverMsg{GameResult::Draw, GameOverReason::Checkmate}}).find("GameOver"), std::string::npos);
    EXPECT_NE(debugString(ServerMessage{ErrorMsg{"x"}}).find("Error"), std::string::npos);
}

// ── 12.3 arena tournament messages ──────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientTournamentJoin)
{
    ClientMessage msg = TournamentJoinMsg{"Alice", "5+3", "chess960", 5};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<TournamentJoinMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->variant, "chess960");
    EXPECT_EQ(m->rounds, 5);
}

TEST(ProtocolGarbage, TournamentJoinRoundOutOfRangeFails)
{
    for (int rounds : {-1, 8}) {
        sf::Packet p = freshPacket(serializeClient(
            ClientMessage{TournamentJoinMsg{"Alice", "5+3", "", rounds}}));
        EXPECT_FALSE(deserializeClient(p).has_value()) << rounds;
    }
}

TEST(ProtocolRoundTrip, ClientTournamentLeave)
{
    ClientMessage msg = TournamentLeaveMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(std::get_if<TournamentLeaveMsg>(&*result), nullptr);
}

TEST(ProtocolRoundTrip, ClientTournamentStandingsRequest)
{
    ClientMessage msg = TournamentStandingsRequestMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(std::get_if<TournamentStandingsRequestMsg>(&*result), nullptr);
}

TEST(ProtocolRoundTrip, ServerTournamentState)
{
    ServerMessage msg = TournamentStateMsg{
        0, 3,
        {TournamentRowMsg{"Alice", 4, 2, 0, 0, true, false},
         TournamentRowMsg{"Bob", 1, 0, 1, 1, false, true}},
        1, 2};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<TournamentStateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->phase, 0);
    EXPECT_EQ(m->roundsTarget, 3);
    EXPECT_EQ(m->mode, 1);
    EXPECT_EQ(m->round, 2);
    ASSERT_EQ(m->rows.size(), 2u);
    EXPECT_EQ(m->rows[0].name, "Alice");
    EXPECT_EQ(m->rows[0].points, 4);
    EXPECT_EQ(m->rows[0].wins, 2);
    EXPECT_EQ(m->rows[0].self, true);
    EXPECT_EQ(m->rows[1].name, "Bob");
    EXPECT_EQ(m->rows[1].draws, 1);
    EXPECT_EQ(m->rows[1].playing, true);
}

TEST(ProtocolGarbage, TournamentStateModeAndRoundOutOfRangeFail)
{
    const auto state = [](int mode, int round) {
        return TournamentStateMsg{
            0, 3, {TournamentRowMsg{"Alice", 0, 0, 0, 0, false, false}},
            mode, round};
    };
    for (const auto& msg : {state(2, 0), state(-1, 0), state(0, -1),
                            state(0, 4)}) {
        sf::Packet p = freshPacket(serializeServer(ServerMessage{msg}));
        EXPECT_FALSE(deserializeServer(p).has_value());
    }
    // round 0 is legal while a Swiss join window is open.
    sf::Packet p =
        freshPacket(serializeServer(ServerMessage{state(1, 0)}));
    EXPECT_TRUE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, TournamentStatePhaseOutOfRangeFails)
{
    ServerMessage msg = TournamentStateMsg{
        5, 3, {TournamentRowMsg{"Alice", 0, 0, 0, 0, false, false}}};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, TournamentStateRowOverflowFails)
{
    // Raw packet: the wire type lives inside protocol.cpp. Tag 22 is
    // TournamentState; a row count above MaxArenaEntrants (100) is hostile
    // input the deserializer refuses before allocating.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(22)
      << static_cast<int32_t>(0) << static_cast<int32_t>(3)
      << static_cast<int32_t>(101);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, TournamentRowNegativeCountersFail)
{
    ServerMessage msg = TournamentStateMsg{
        0, 3, {TournamentRowMsg{"Alice", -1, 0, 0, 0, false, false}}};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolRoundTrip, ServerWelcomeCarriesArenaFlag)
{
    ServerMessage msg = WelcomeMsg{Color::White, "Bob", 1500.0, 350.0, false,
                                   "", "tok", "", "", true};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<WelcomeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->arena);
}

// ── 12.4 spectator messages ─────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientSpectate)
{
    ClientMessage msg = SpectateMsg{"Alice"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<SpectateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Alice");
}

TEST(ProtocolRoundTrip, ClientSpectateEmptyIsAnyGame)
{
    // The empty follow name is the "any running game" sentinel (12.4);
    // it must survive the wire as an empty string, not be dropped.
    ClientMessage msg = SpectateMsg{""};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<SpectateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "");
}

TEST(ProtocolRoundTrip, ClientSpectateStop)
{
    ClientMessage msg = SpectateStopMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(std::get_if<SpectateStopMsg>(&*result), nullptr);
}

TEST(ProtocolRoundTrip, ServerSpectateState)
{
    SpectateStateMsg snap;
    snap.whiteName = "Alice";
    snap.blackName = "Bob";
    snap.whiteRating = 1500;
    snap.whiteDeviation = 300;
    snap.blackRating = 1700;
    snap.blackDeviation = 45;
    snap.timeControl = "5+3";
    snap.startFen = ".StartFen/";
    snap.sans = {"e4", "e5", "Nf3"};
    snap.whiteRemainingMs = 300000;
    snap.blackRemainingMs = 295000;
    snap.spectators = 2;
    snap.variant = "kingofthehill";
    snap.spectatorNames = {"Ada", "Guest"};
    ServerMessage msg = snap;
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<SpectateStateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->whiteName, "Alice");
    EXPECT_EQ(m->blackName, "Bob");
    EXPECT_EQ(m->whiteRating, 1500);
    EXPECT_EQ(m->whiteDeviation, 300);
    EXPECT_EQ(m->blackRating, 1700);
    EXPECT_EQ(m->blackDeviation, 45);
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->startFen, ".StartFen/");
    ASSERT_EQ(m->sans.size(), 3u);
    EXPECT_EQ(m->sans[2], "Nf3");
    EXPECT_EQ(m->whiteRemainingMs, 300000);
    EXPECT_EQ(m->blackRemainingMs, 295000);
    EXPECT_EQ(m->spectators, 2);
    EXPECT_EQ(m->variant, "kingofthehill");
    ASSERT_EQ(m->spectatorNames.size(), 2u);
    EXPECT_EQ(m->spectatorNames[0], "Ada");
    EXPECT_EQ(m->spectatorNames[1], "Guest");
}

TEST(ProtocolRoundTrip, ServerSpectateList)
{
    ServerMessage msg = SpectateListMsg{{"Ada", "Guest", "Bob"}};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<SpectateListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->names.size(), 3u);
    EXPECT_EQ(m->names[2], "Bob");
    EXPECT_FALSE(debugString(ServerMessage{SpectateListMsg{}}).empty());
}

TEST(ProtocolGarbage, SpectateStateLegacyShapeWithoutNamesFails)
{
    // Raw pre-12.4-list SpectateState packet: ends right after `variant`.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(23)
      << std::string("A") << std::string("B")
      << double(1500) << double(350) << double(1500) << double(350)
      << std::string("") << std::string("")
      << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << std::string("");
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, SpectateStateEmptyWatcherNameFails)
{
    SpectateStateMsg snap;
    snap.whiteName = "A";
    snap.blackName = "B";
    snap.spectatorNames = {""};
    ServerMessage msg = snap;
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, SpectateListBadCountsAndNamesFail)
{
    // Tag 36 is SpectateList (appended after DailyNotice).
    for (int32_t badCount : {-1, 1025}) {
        sf::Packet p;
        p << ProtocolVersion << static_cast<uint8_t>(36) << badCount;
        EXPECT_FALSE(deserializeServer(p).has_value());
    }
    for (const std::string& badName : {std::string(""),
                                       std::string(65, 'x')}) {
        sf::Packet p;
        p << ProtocolVersion << static_cast<uint8_t>(36)
          << static_cast<int32_t>(1) << badName;
        EXPECT_FALSE(deserializeServer(p).has_value());
    }
}

TEST(ProtocolRoundTrip, ServerSpectateStateEmptyChain)
{
    SpectateStateMsg snap;
    snap.whiteName = "A";
    snap.blackName = "B";
    snap.whiteRating = 0;
    snap.whiteDeviation = 0;
    snap.blackRating = 0;
    snap.blackDeviation = 0;
    snap.timeControl = "";
    snap.startFen = "";
    snap.whiteRemainingMs = 0;
    snap.blackRemainingMs = 0;
    snap.spectators = 0;
    ServerMessage msg = snap;
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<SpectateStateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_TRUE(m->sans.empty());
    EXPECT_EQ(m->spectators, 0);
}

TEST(ProtocolRoundTrip, ServerMoveCarriesSpectatorCount)
{
    // 12.4: every move broadcast now trails the watcher count, and 0 is
    // the default a solitaire game keeps seeing.
    ServerMessage msg = ServerMoveMsg{"Nf3", 300000, 7};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ServerMoveMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->san, "Nf3");
    EXPECT_EQ(m->remainingMs, 300000);
    EXPECT_EQ(m->spectators, 7);
}

TEST(ProtocolGarbage, ServerMoveLegacyShapeFails)
{
    // Raw packet with the pre-12.4 two-field Move shape: trailing fields
    // must serialize AND deserialize, so the old shape is refused rather
    // than silently spectating a zero.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(3)
      << std::string("e4") << static_cast<int32_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerMoveNegativeSpectatorCountFails)
{
    ServerMessage msg = ServerMoveMsg{"e4", 0, -1};
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerMoveSpectatorCountOverflowFails)
{
    // Raw packet: a count past MaxSpectatorCount (1024) cannot come from
    // the server, whose own cap per match is far below.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(3)
      << std::string("e4") << static_cast<int32_t>(0)
      << static_cast<int32_t>(1025);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, SpectateStateNegativeRatingFails)
{
    SpectateStateMsg snap;
    snap.whiteName = "A";
    snap.blackName = "B";
    snap.whiteRating = -1;
    snap.whiteDeviation = 350;
    snap.blackRating = 1500;
    snap.blackDeviation = 350;
    snap.whiteRemainingMs = 0;
    snap.blackRemainingMs = 0;
    snap.spectators = 0;
    ServerMessage msg = snap;
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, SpectateStateNegativeClockFails)
{
    SpectateStateMsg snap;
    snap.whiteName = "A";
    snap.blackName = "B";
    snap.whiteRating = 1500;
    snap.whiteDeviation = 350;
    snap.blackRating = 1500;
    snap.blackDeviation = 350;
    snap.whiteRemainingMs = -5;
    snap.blackRemainingMs = 0;
    snap.spectators = 0;
    ServerMessage msg = snap;
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, SpectateStateNegativeSpectatorCountFails)
{
    SpectateStateMsg snap;
    snap.whiteName = "A";
    snap.blackName = "B";
    snap.whiteRating = 1500;
    snap.whiteDeviation = 350;
    snap.blackRating = 1500;
    snap.blackDeviation = 350;
    snap.whiteRemainingMs = 0;
    snap.blackRemainingMs = 0;
    snap.spectators = -2;
    ServerMessage msg = snap;
    sf::Packet p = freshPacket(serializeServer(msg));
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, SpectateStateSanOverflowFails)
{
    // Raw packet: the same MaxResumeMoves (512) cap the 11.2 resume replay
    // uses guards the spectator chain against a hostile allocation. Tag 23
    // is SpectateState; the field order mirrors writeServer's.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(23)
      << std::string("A") << std::string("B")
      << double(1500) << double(350) << double(1500) << double(350)
      << std::string("") << std::string("")
      << static_cast<int32_t>(513);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolDebug, SpectateNamesUnmasked)
{
    // Unlike passwords, spectator targets are plain names: they travel in
    // the debug string so server logs can be followed by player name.
    EXPECT_NE(debugString(ClientMessage{SpectateMsg{"Alice"}}).find("Alice"),
              std::string::npos);
}

// ── Private challenges (18.1) ───────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientChallengeCreate)
{
    ClientMessage msg = ChallengeCreateMsg{"5+3", "chess960", 1, "Alice"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ChallengeCreateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->variant, "chess960");
    EXPECT_EQ(m->color, 1);
    EXPECT_EQ(m->name, "Alice");
}

TEST(ProtocolRoundTrip, ClientChallengeAccept)
{
    ClientMessage msg = ChallengeAcceptMsg{"abc234", "Bob"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ChallengeAcceptMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->code, "abc234");
    EXPECT_EQ(m->name, "Bob");
}

TEST(ProtocolRoundTrip, ClientChallengeCancel)
{
    ClientMessage msg = ChallengeCancelMsg{"ABC234"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ChallengeCancelMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->code, "ABC234");
}

TEST(ProtocolRoundTrip, ServerChallengeCreated)
{
    ServerMessage msg = ChallengeCreatedMsg{"ABC234", "5+3", ""};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ChallengeCreatedMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->code, "ABC234");
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->variant, "");
}

TEST(ProtocolGarbage, ChallengeCreateBadColorFails)
{
    // Raw packet: tag 24 is ChallengeCreate; color rides as int32 and only
    // 0/1/2 (White/Black/random) are seats.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(24)
      << std::string("5+3") << std::string("")
      << static_cast<int32_t>(3) << std::string("Alice");
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ChallengeOversizedFieldsFail)
{
    ClientMessage badCode = ChallengeAcceptMsg{std::string(17, 'A'), "Bob"};
    sf::Packet codePacket = freshPacket(serializeClient(badCode));
    EXPECT_FALSE(deserializeClient(codePacket).has_value());

    ClientMessage badName = ChallengeCreateMsg{"5+3", "", 0,
                                               std::string(65, 'x')};
    sf::Packet namePacket = freshPacket(serializeClient(badName));
    EXPECT_FALSE(deserializeClient(namePacket).has_value());

    ClientMessage badTerm = ChallengeCreateMsg{std::string(17, '1'), "", 0,
                                               "Alice"};
    sf::Packet termPacket = freshPacket(serializeClient(badTerm));
    EXPECT_FALSE(deserializeClient(termPacket).has_value());
}

// ── Open-game lobby (18.2) ──────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientLobbyRequest)
{
    ClientMessage msg = LobbyRequestMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(std::get_if<LobbyRequestMsg>(&*result), nullptr);
}

TEST(ProtocolRoundTrip, ClientPairWith)
{
    ClientMessage msg = PairWithMsg{"Waiter", "5+3", "chess960", "Clicker"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<PairWithMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->opponent, "Waiter");
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->variant, "chess960");
    EXPECT_EQ(m->name, "Clicker");
}

TEST(ProtocolRoundTrip, ServerLobbyList)
{
    LobbyListMsg msg;
    msg.waiting.push_back(LobbyPlayerMsg{"Ada", 1720.5, "3+2", ""});
    msg.games.push_back(LobbyGameMsg{"A", "B", "1+0", "chess960", 2});
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<LobbyListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->waiting.size(), 1u);
    EXPECT_EQ(m->waiting[0].name, "Ada");
    EXPECT_DOUBLE_EQ(m->waiting[0].rating, 1720.5);
    EXPECT_EQ(m->waiting[0].timeControl, "3+2");
    ASSERT_EQ(m->games.size(), 1u);
    EXPECT_EQ(m->games[0].whiteName, "A");
    EXPECT_EQ(m->games[0].blackName, "B");
    EXPECT_EQ(m->games[0].variant, "chess960");
    EXPECT_EQ(m->games[0].spectators, 2);
}

TEST(ProtocolGarbage, ClientPairWithEmptyOpponent)
{
    // Tag 28 is PairWith; the target is required (the snapshot always names one).
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(28)
      << std::string() << std::string() << std::string() << std::string("X");
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ClientPairWithOversizedTarget)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(28)
      << std::string(65, 'a') << std::string() << std::string()
      << std::string("X");
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ServerLobbyListTooManyRows)
{
    // Tag 25 is LobbyList; a declared count past the cap is refused before
    // any row is allocated.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(25)
      << static_cast<int32_t>(51);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerLobbyListNegativeRating)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(25)
      << static_cast<int32_t>(1)
      << std::string("Ada") << -1.0 << std::string("3+2") << std::string()
      << static_cast<int32_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerLobbyListNegativeWatchers)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(25)
      << static_cast<int32_t>(0)
      << static_cast<int32_t>(1)
      << std::string("A") << std::string("B")
      << std::string("1+0") << std::string() << static_cast<int32_t>(-1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolRoundTrip, ClientFriendListRequest)
{
    ClientMessage msg = FriendListRequestMsg{};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(std::get_if<FriendListRequestMsg>(&*result), nullptr);
}

TEST(ProtocolRoundTrip, ClientFriendRequest)
{
    ClientMessage msg = FriendRequestMsg{"Bob"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<FriendRequestMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Bob");
}

TEST(ProtocolRoundTrip, ClientFriendAcceptDeclineRemove)
{
    for (const ClientMessage& msg : std::initializer_list<ClientMessage>{
             FriendAcceptMsg{"Bob"}, FriendDeclineMsg{"Bob"},
             FriendRemoveMsg{"Bob"}}) {
        sf::Packet p = freshPacket(serializeClient(msg));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        const auto* name = std::visit(
            [](auto&& m) -> const std::string* {
                using T = std::decay_t<decltype(m)>;
                if constexpr (std::is_same_v<T, FriendAcceptMsg>
                    || std::is_same_v<T, FriendDeclineMsg>
                    || std::is_same_v<T, FriendRemoveMsg>)
                    return &m.name;
                return nullptr;
            }, *result);
        ASSERT_NE(name, nullptr);
        EXPECT_EQ(*name, "Bob");
    }
}

TEST(ProtocolRoundTrip, ServerFriendList)
{
    FriendListMsg msg;
    msg.friends.push_back(FriendEntryMsg{"Ada", true, 1720.5, 0});
    msg.friends.push_back(FriendEntryMsg{"Bob", false, 1490.0, 1});
    ServerMessage server = msg;
    sf::Packet p = freshPacket(serializeServer(server));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<FriendListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->friends.size(), 2u);
    EXPECT_EQ(m->friends[0].name, "Ada");
    EXPECT_TRUE(m->friends[0].online);
    EXPECT_DOUBLE_EQ(m->friends[0].rating, 1720.5);
    EXPECT_EQ(m->friends[0].status, 0);
    EXPECT_EQ(m->friends[1].status, 1);
}

TEST(ProtocolRoundTrip, ServerFriendNotice)
{
    ServerMessage msg = FriendNoticeMsg{2};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<FriendNoticeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->kind, 2);
}

TEST(ProtocolGarbage, ClientFriendRequestOversizedNameFails)
{
    // Tag 30 is FriendRequest.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(30)
      << std::string(65, 'a');
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ServerFriendListTooManyRows)
{
    // Tag 26 is FriendList; the count is refused before allocation.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(26)
      << static_cast<int32_t>(201);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerFriendListBadStatusFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(26)
      << static_cast<int32_t>(1)
      << std::string("Ada") << static_cast<int32_t>(3) << 1500.0
      << static_cast<uint8_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerFriendListNegativeRatingFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(26)
      << static_cast<int32_t>(1)
      << std::string("Ada") << static_cast<int32_t>(0) << -1.0
      << static_cast<uint8_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerFriendNoticeBadKindFails)
{
    // Tag 27 is FriendNotice; kinds are 0..3.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(27)
      << static_cast<int32_t>(4);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolRoundTrip, ClientPlayerProfileRequest)
{
    ClientMessage msg = PlayerProfileRequestMsg{"Ada"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<PlayerProfileRequestMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Ada");
}

TEST(ProtocolRoundTrip, ClientInviteVerbs)
{
    ClientMessage invite =
        InviteMsg{"Bob", "5+3", "chess960", 1, "Ada"};
    sf::Packet p = freshPacket(serializeClient(invite));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<InviteMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->target, "Bob");
    EXPECT_EQ(m->timeControl, "5+3");
    EXPECT_EQ(m->variant, "chess960");
    EXPECT_EQ(m->color, 1);
    EXPECT_EQ(m->name, "Ada");

    ClientMessage accept = InviteAcceptMsg{"Ada", "Bob"};
    sf::Packet pa = freshPacket(serializeClient(accept));
    auto ra = deserializeClient(pa);
    ASSERT_TRUE(ra.has_value());
    ASSERT_NE(std::get_if<InviteAcceptMsg>(&*ra), nullptr);
    EXPECT_EQ(std::get_if<InviteAcceptMsg>(&*ra)->from, "Ada");

    ClientMessage decline = InviteDeclineMsg{"Ada", "Bob"};
    sf::Packet pd = freshPacket(serializeClient(decline));
    auto rd = deserializeClient(pd);
    ASSERT_TRUE(rd.has_value());
    ASSERT_NE(std::get_if<InviteDeclineMsg>(&*rd), nullptr);
}

TEST(ProtocolRoundTrip, ServerInviteMessages)
{
    ServerMessage invite = ServerInviteMsg{"Ada", "2+1", "", 2};
    sf::Packet p = freshPacket(serializeServer(invite));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ServerInviteMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->from, "Ada");
    EXPECT_EQ(m->timeControl, "2+1");
    EXPECT_EQ(m->color, 2);

    ServerMessage declined = InviteDeclinedMsg{"Ada"};
    sf::Packet pd = freshPacket(serializeServer(declined));
    auto rd = deserializeServer(pd);
    ASSERT_TRUE(rd.has_value());
    ASSERT_NE(std::get_if<InviteDeclinedMsg>(&*rd), nullptr);
    EXPECT_EQ(std::get_if<InviteDeclinedMsg>(&*rd)->from, "Ada");
}

TEST(ProtocolGarbage, ClientInviteBadColorFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(35)
      << std::string("Bob") << std::string("") << std::string("")
      << static_cast<int32_t>(3) << std::string("Ada");
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ClientInviteEmptyTargetFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(35)
      << std::string("") << std::string("") << std::string("")
      << static_cast<int32_t>(0) << std::string("Ada");
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ClientInviteAcceptEmptyFromFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(36)
      << std::string("") << std::string("Ada");
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolRoundTrip, LobbyChatMessages)
{
    ClientMessage chat = LobbyChatMsg{"anyone for 3+2?", "Ada"};
    sf::Packet p = freshPacket(serializeClient(chat));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<LobbyChatMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->text, "anyone for 3+2?");
    EXPECT_EQ(m->name, "Ada");

    ServerMessage line = LobbyChatBroadcastMsg{"Ada", "anyone for 3+2?"};
    sf::Packet ps = freshPacket(serializeServer(line));
    auto rs = deserializeServer(ps);
    ASSERT_TRUE(rs.has_value());
    auto* b = std::get_if<LobbyChatBroadcastMsg>(&*rs);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(b->name, "Ada");
    EXPECT_EQ(b->text, "anyone for 3+2?");
}

TEST(ProtocolGarbage, LobbyChatEmptyOrOversizedFails)
{
    const std::string tooLong(MaxLobbyChatLength + 1, 'x');

    sf::Packet empty;
    empty << ProtocolVersion << static_cast<uint8_t>(38)
          << std::string("") << std::string("Ada");
    EXPECT_FALSE(deserializeClient(empty).has_value());

    sf::Packet big;
    big << ProtocolVersion << static_cast<uint8_t>(38)
        << tooLong << std::string("Ada");
    EXPECT_FALSE(deserializeClient(big).has_value());

    sf::Packet serverBig;
    serverBig << ProtocolVersion << static_cast<uint8_t>(31)
              << std::string("Ada") << tooLong;
    EXPECT_FALSE(deserializeServer(serverBig).has_value());
}

TEST(ProtocolRoundTrip, ServerPlayerProfile)
{
    PlayerProfileMsg msg;
    msg.name = "Ada";
    msg.online = true;
    msg.joinedAt = 1700000000;
    msg.rating = 1720.5;
    msg.deviation = 82.0;
    msg.wins = 12;
    msg.losses = 3;
    msg.draws = 2;
    msg.friendStatus = 1;
    msg.classes.push_back(ProfileClassRowMsg{
        "blitz", 1720.5, 82.0, 12, 3, 2, {1500.0, 1600.0, 1720.5}});
    msg.recentGames.push_back(ArchiveEntryMsg{7, "Ada", "Bob", 0, 1700000000, true});
    msg.isGuest = true;
    ServerMessage server = msg;
    sf::Packet p = freshPacket(serializeServer(server));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<PlayerProfileMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->name, "Ada");
    EXPECT_TRUE(m->online);
    EXPECT_EQ(m->joinedAt, 1700000000);
    EXPECT_DOUBLE_EQ(m->rating, 1720.5);
    EXPECT_EQ(m->friendStatus, 1);
    ASSERT_EQ(m->classes.size(), 1u);
    EXPECT_EQ(m->classes[0].ratingClass, "blitz");
    ASSERT_EQ(m->classes[0].history.size(), 3u);
    EXPECT_DOUBLE_EQ(m->classes[0].history[2], 1720.5);
    ASSERT_EQ(m->recentGames.size(), 1u);
    EXPECT_EQ(m->recentGames[0].whiteName, "Ada");
    EXPECT_TRUE(m->isGuest);
}

TEST(ProtocolRoundTrip, ServerPlayerProfileHistoryInANonLastClass)
{
    // The class rows are interleaved: each row's history follows its own
    // header. A history on any row but the last must survive the round trip.
    PlayerProfileMsg msg;
    msg.name = "Ada";
    msg.classes.push_back(ProfileClassRowMsg{
        "bullet", 1610.0, 90.0, 4, 1, 0, {1500.0, 1610.0}});
    msg.classes.push_back(ProfileClassRowMsg{
        "blitz", 1720.0, 82.0, 12, 3, 2, {}});
    msg.classes.push_back(ProfileClassRowMsg{
        "rapid", 1490.0, 120.0, 1, 1, 0, {1490.0}});
    ServerMessage server = msg;
    sf::Packet p = freshPacket(serializeServer(server));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<PlayerProfileMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->classes.size(), 3u);
    EXPECT_EQ(m->classes[0].ratingClass, "bullet");
    ASSERT_EQ(m->classes[0].history.size(), 2u);
    EXPECT_DOUBLE_EQ(m->classes[0].history[1], 1610.0);
    EXPECT_EQ(m->classes[1].ratingClass, "blitz");
    EXPECT_TRUE(m->classes[1].history.empty());
    EXPECT_EQ(m->classes[2].ratingClass, "rapid");
    ASSERT_EQ(m->classes[2].history.size(), 1u);
}

TEST(ProtocolGarbage, ServerPlayerProfileHistoryTooLongFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(28)
      << std::string("Ada") << static_cast<uint8_t>(0)
      << static_cast<int64_t>(0) << 1500.0 << 350.0
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(1)
      << std::string("blitz") << 1500.0 << 350.0
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0)
      << static_cast<int32_t>(MaxProfileHistory + 1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerPlayerProfileNegativeHistoryPointFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(28)
      << std::string("Ada") << static_cast<uint8_t>(0)
      << static_cast<int64_t>(0) << 1500.0 << 350.0
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(1)
      << std::string("blitz") << 1500.0 << 350.0
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0)
      << static_cast<int32_t>(1) << -5.0;
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ClientPlayerProfileRequestOversizedNameFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(34)
      << std::string(65, 'a');
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, ServerPlayerProfileNegativeRatingFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(28)
      << std::string("Ada") << static_cast<uint8_t>(1)
      << static_cast<int64_t>(1700000000)
      << -1.0 << 82.0
      << static_cast<int32_t>(1) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<int32_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerPlayerProfileBadFriendStatusFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(28)
      << std::string("Ada") << static_cast<uint8_t>(1)
      << static_cast<int64_t>(1700000000)
      << 1720.5 << 82.0
      << static_cast<int32_t>(1) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<int32_t>(4)  // friendStatus
      << static_cast<int32_t>(0) << static_cast<int32_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerPlayerProfileTooManyClassesFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(28)
      << std::string("Ada") << static_cast<uint8_t>(1)
      << static_cast<int64_t>(1700000000)
      << 1720.5 << 82.0
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(6);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

// ── Variants (20) ───────────────────────────────────────────────────────────

TEST(ProtocolVariant, SanitizeAcceptsEveryShippedTag)
{
    EXPECT_EQ(sanitizeVariant(""), "");
    EXPECT_EQ(sanitizeVariant("chess960"), "chess960");
    EXPECT_EQ(sanitizeVariant("kingofthehill"), "kingofthehill");
    EXPECT_EQ(sanitizeVariant("threecheck"), "threecheck");
    EXPECT_EQ(sanitizeVariant("antichess"), "antichess");
    EXPECT_EQ(sanitizeVariant("crazyhouse"), "crazyhouse");
    // Exact match only: casing, aliases and future-unknown tags degrade.
    EXPECT_EQ(sanitizeVariant("CrazyHouse"), "");
    EXPECT_EQ(sanitizeVariant("nonsense"), "");
}

TEST(ProtocolRoundTrip, ServerGameOverVariantReasons)
{
    for (GameOverReason reason : {GameOverReason::KingToCenter,
                                  GameOverReason::ThreeChecks,
                                  GameOverReason::AntichessWin,
                                  GameOverReason::VariantDraw}) {
        ServerMessage msg = GameOverMsg{GameResult::WhiteWins, reason};
        sf::Packet p = freshPacket(serializeServer(msg));
        auto result = deserializeServer(p);
        ASSERT_TRUE(result.has_value());
        auto* m = std::get_if<GameOverMsg>(&*result);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->reason, reason);
    }
}

TEST(ProtocolRoundTrip, ClientExplorerRequest)
{
    ClientMessage msg = ExplorerRequestMsg{"8/8/8/8/8/8/8/8 w - - 0 1", 12};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ExplorerRequestMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->fen, "8/8/8/8/8/8/8/8 w - - 0 1");
    EXPECT_EQ(m->limit, 12);
}

TEST(ProtocolRoundTrip, ServerExplorerReply)
{
    ExplorerReplyMsg reply;
    reply.fen = "8/8/8/8/8/8/8/8 w - -";
    reply.rows.push_back(ExplorerRowMsg{"e4", 12, 5, 4, 3, 1720.5});
    ServerMessage msg = reply;
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ExplorerReplyMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->fen, reply.fen);
    ASSERT_EQ(m->rows.size(), 1u);
    EXPECT_EQ(m->rows[0].san, "e4");
    EXPECT_EQ(m->rows[0].games, 12);
    EXPECT_EQ(m->rows[0].whiteWins, 5);
    EXPECT_EQ(m->rows[0].draws, 4);
    EXPECT_EQ(m->rows[0].blackWins, 3);
    EXPECT_DOUBLE_EQ(m->rows[0].avgRating, 1720.5);
}

TEST(ProtocolGarbage, ServerExplorerReplyTooManyRowsFails)
{
    // Tag 32 is ExplorerReply; the row count is refused before allocation.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(32)
      << std::string("8/8/8/8/8/8/8/8 w - -")
      << static_cast<int32_t>(MaxExplorerRows + 1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ServerExplorerReplyNegativeCountFails)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(32)
      << std::string("8/8/8/8/8/8/8/8 w - -")
      << static_cast<int32_t>(1)
      << std::string("e4") << static_cast<int32_t>(-1)
      << static_cast<int32_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << 1500.0;
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, ClientExplorerRequestOversizedFenFails)
{
    // Tag 39 is ExplorerRequest.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(39)
      << std::string(MaxExplorerFenLength + 1, 'x')
      << static_cast<int32_t>(10);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

// ── Daily protocol (22.3) ──────────────────────────────────────────────────

TEST(ProtocolRoundTrip, ClientDailyCreate)
{
    ClientMessage msg = DailyCreateMsg{"chess960", 3};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<DailyCreateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->variant, "chess960");
    EXPECT_EQ(m->daysPerMove, 3);
}

TEST(ProtocolRoundTrip, ClientDailyVerbs)
{
    {
        sf::Packet p = freshPacket(serializeClient(ClientMessage{DailyJoinMsg{42}}));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        auto* m = std::get_if<DailyJoinMsg>(&*result);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->id, 42);
    }
    {
        sf::Packet p = freshPacket(serializeClient(ClientMessage{DailyListRequestMsg{}}));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        EXPECT_NE(std::get_if<DailyListRequestMsg>(&*result), nullptr);
    }
    {
        sf::Packet p = freshPacket(serializeClient(ClientMessage{DailyOpenMsg{7}}));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        auto* m = std::get_if<DailyOpenMsg>(&*result);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->id, 7);
    }
    {
        sf::Packet p = freshPacket(serializeClient(
            ClientMessage{DailyMoveMsg{9, "Nf3"}}));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        auto* m = std::get_if<DailyMoveMsg>(&*result);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->id, 9);
        EXPECT_EQ(m->san, "Nf3");
    }
    {
        sf::Packet p = freshPacket(serializeClient(ClientMessage{DailyResignMsg{11}}));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        auto* m = std::get_if<DailyResignMsg>(&*result);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->id, 11);
    }
    {
        sf::Packet p = freshPacket(serializeClient(ClientMessage{DailyDrawOfferMsg{12}}));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        auto* m = std::get_if<DailyDrawOfferMsg>(&*result);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->id, 12);
    }
    {
        sf::Packet p = freshPacket(serializeClient(
            ClientMessage{DailyDrawAnswerMsg{13, true}}));
        auto result = deserializeClient(p);
        ASSERT_TRUE(result.has_value());
        auto* m = std::get_if<DailyDrawAnswerMsg>(&*result);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->id, 13);
        EXPECT_TRUE(m->accept);
    }
}

TEST(ProtocolRoundTrip, ServerDailyList)
{
    DailyGameRowMsg row;
    row.id = 5;
    row.whiteName = "Alice";
    row.blackName = "Bob";
    row.variant = "chess960";
    row.daysPerMove = 3;
    row.yourColor = 1;
    row.yourTurn = true;
    row.drawOfferBy = 1;
    row.nextDeadline = 1234;
    row.lastMoveAt = 1200;
    ServerMessage msg = DailyListMsg{{row}};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<DailyListMsg>(&*result);
    ASSERT_NE(m, nullptr);
    ASSERT_EQ(m->games.size(), 1u);
    EXPECT_EQ(m->games[0].id, 5);
    EXPECT_EQ(m->games[0].whiteName, "Alice");
    EXPECT_EQ(m->games[0].blackName, "Bob");
    EXPECT_EQ(m->games[0].variant, "chess960");
    EXPECT_EQ(m->games[0].daysPerMove, 3);
    EXPECT_EQ(m->games[0].yourColor, 1);
    EXPECT_TRUE(m->games[0].yourTurn);
    EXPECT_EQ(m->games[0].drawOfferBy, 1);
    EXPECT_EQ(m->games[0].nextDeadline, 1234);
    EXPECT_EQ(m->games[0].lastMoveAt, 1200);
}

TEST(ProtocolRoundTrip, ServerDailyState)
{
    DailyStateMsg state;
    state.row.id = 8;
    state.row.whiteName = "Alice";
    state.row.blackName = "Bob";
    state.row.daysPerMove = 1;
    state.row.yourTurn = false;
    state.startFen = "8/8/8/8/8/8/8/8 w - - 0 1";
    state.sanMoves = "e4 e5 Nf3";
    state.rated = true;
    state.createdAt = 99;
    sf::Packet p = freshPacket(serializeServer(ServerMessage{state}));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<DailyStateMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->row.id, 8);
    EXPECT_EQ(m->startFen, state.startFen);
    EXPECT_EQ(m->sanMoves, "e4 e5 Nf3");
    EXPECT_TRUE(m->rated);
    EXPECT_EQ(m->createdAt, 99);
}

TEST(ProtocolRoundTrip, ServerDailyNotice)
{
    sf::Packet p = freshPacket(serializeServer(
        ServerMessage{DailyNoticeMsg{4, 3}}));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<DailyNoticeMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->id, 4);
    EXPECT_EQ(m->kind, 3);
}

TEST(ProtocolRoundTrip, ServerProfileCarriesDailyCount)
{
    ServerMessage msg = ProfileMsg{"Alice", 1487.25, 201.75, false, 6};
    sf::Packet p = freshPacket(serializeServer(msg));
    auto result = deserializeServer(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ProfileMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->dailyYourMove, 6);
}

TEST(ProtocolGarbage, DailyCreateBadDaysRefused)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(40) << std::string("")
      << static_cast<int32_t>(0);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, DailyJoinNonPositiveIdRefused)
{
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(41) << static_cast<int64_t>(0);
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, DailyMoveOversizeSanRefused)
{
    // Tag 44 is DailyMove.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(44) << static_cast<int64_t>(1)
      << std::string(MaxDailySanLength + 1, 'x');
    EXPECT_FALSE(deserializeClient(p).has_value());
}

TEST(ProtocolGarbage, DailyListTooManyRowsRefused)
{
    // Tag 33 is DailyList.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(33)
      << static_cast<int32_t>(MaxDailyGames + 1);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolGarbage, DailyStateBadSeatRefused)
{
    // Tag 34 is DailyState; craft the row with an invalid yourColor.
    sf::Packet p;
    p << ProtocolVersion << static_cast<uint8_t>(34)
      << static_cast<int64_t>(1) << std::string("Alice") << std::string("Bob")
      << std::string("") << static_cast<int32_t>(1) << static_cast<int32_t>(2)
      << static_cast<uint8_t>(0) << static_cast<int32_t>(0)
      << static_cast<int32_t>(0) << static_cast<uint8_t>(0)
      << static_cast<int32_t>(0) << static_cast<int64_t>(0)
      << static_cast<int64_t>(0) << std::string("") << std::string("")
      << static_cast<uint8_t>(0) << static_cast<int64_t>(0);
    EXPECT_FALSE(deserializeServer(p).has_value());
}

TEST(ProtocolRoundTrip, ClientReportPlayer)
{
    ClientMessage msg = ReportPlayerMsg{"Bob", "Suspected fair play"};
    sf::Packet p = freshPacket(serializeClient(msg));
    auto result = deserializeClient(p);
    ASSERT_TRUE(result.has_value());
    auto* m = std::get_if<ReportPlayerMsg>(&*result);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->target, "Bob");
    EXPECT_EQ(m->reason, "Suspected fair play");
}

TEST(ProtocolGarbage, ReportPlayerEmptyOrOversizeRefused)
{
    // Tag 48 is ReportPlayer.
    {
        sf::Packet p;
        p << ProtocolVersion << static_cast<uint8_t>(48) << std::string("")
          << std::string("reason");
        EXPECT_FALSE(deserializeClient(p).has_value());
    }
    {
        sf::Packet p;
        p << ProtocolVersion << static_cast<uint8_t>(48)
          << std::string(MaxReportTargetLength + 1, 'x')
          << std::string("reason");
        EXPECT_FALSE(deserializeClient(p).has_value());
    }
    {
        sf::Packet p;
        p << ProtocolVersion << static_cast<uint8_t>(48) << std::string("Bob")
          << std::string("");
        EXPECT_FALSE(deserializeClient(p).has_value());
    }
    {
        sf::Packet p;
        p << ProtocolVersion << static_cast<uint8_t>(48) << std::string("Bob")
          << std::string(MaxReportReasonLength + 1, 'x');
        EXPECT_FALSE(deserializeClient(p).has_value());
    }
}

} // namespace
} // namespace net
} // namespace chess
