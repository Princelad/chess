#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include <SFML/Network/Packet.hpp>

#include <chess/net/messages.h>

namespace chess {
namespace net {

constexpr uint8_t ProtocolVersion = 2;

// The resumed game's SAN-list guard (11.2), shared with the server: the
// wire refuses a count past this, and the server enforces the same
// maximum on its own sanHistory (a move accepted past the cap ends the
// game as a draw), so a genuine reply can never trip the wire guard.
constexpr int32_t MaxResumeMoves = 512;

// The lobby snapshot's per-list row cap (18.2): the wire refuses a count past
// this and the server stops building a list at the same maximum.
constexpr int32_t MaxLobbyRows = 50;

// The friend list's row cap (19.2); the server stops building at the same
// maximum, so a genuine reply can never trip the wire guard.
constexpr int32_t MaxFriendEntries = 200;

// A profile's fixed shape (19.3): five rating classes, at most five recent
// games, at most 24 sparkline points per class. The server clamps to the
// same figures.
constexpr int32_t MaxProfileClasses = 6;
constexpr int32_t MaxProfileGames = 5;
constexpr int32_t MaxProfileHistory = 24;

// One lobby chat line (19.5); the server refuses a longer payload before
// relaying it.
constexpr int32_t MaxLobbyChatLength = 280;

// Opening explorer (21.1): row, FEN and SAN guards. The server clamps its
// reply to the same row maximum, so a genuine reply can never trip the wire.
constexpr int32_t MaxExplorerRows = 20;
constexpr std::size_t MaxExplorerFenLength = 100;
constexpr std::size_t MaxExplorerSanLength = 16;

// Daily games (22.3): list rows and the state's full SAN chain. The server
// clamps its list to the same row maximum and its games already end at
// MaxResumeMoves plies, so a genuine reply can never trip these guards.
constexpr int32_t MaxDailyGames = 100;
constexpr std::size_t MaxDailySanLength = 4096;

// Moderation (23.5): fair-play report target and reason caps.
constexpr std::size_t MaxReportTargetLength = 64;
constexpr std::size_t MaxReportReasonLength = 200;

// ── Serialization ───────────────────────────────────────────────────────────

bool serialize(sf::Packet& packet, const ClientMessage& msg);
bool serialize(sf::Packet& packet, const ServerMessage& msg);

// ── Deserialization ─────────────────────────────────────────────────────────

std::optional<ClientMessage> deserializeClient(sf::Packet& packet);
std::optional<ServerMessage> deserializeServer(sf::Packet& packet);

// ── Debug ───────────────────────────────────────────────────────────────────

std::string debugString(const ClientMessage& msg);
std::string debugString(const ServerMessage& msg);

} // namespace net
} // namespace chess
