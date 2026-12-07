#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <chess/types.h>

struct Client;

// Direct invites (19.4): one pending invite per inviter connection, 60 s
// lifetime, swept by the server pass. The registry only holds the terms;
// the server re-validates both sides at accept time.
class InviteRegistry {
public:
    static constexpr std::int64_t LifetimeMs = 60 * 1000;

    struct Invite {
        Client* from = nullptr;
        std::string fromName;
        std::string targetName;
        std::string timeControl;
        std::string variant;
        // The inviter's seat, resolved at creation (Color::None rolls one).
        chess::Color color = chess::Color::White;
        std::int64_t expiresAtMs = 0;
    };

    // Registers an invite from `owner` to `targetName`; nullopt when the
    // owner already has a live invite.
    std::optional<Invite> create(Client& owner, std::string fromName,
                                 std::string targetName,
                                 std::string timeControl, std::string variant,
                                 chess::Color color, std::int64_t nowMs);

    // The live invite from `fromName` to `targetName` (both
    // case-insensitive); nullptr when unknown or expired.
    Invite* find(const std::string& fromName, const std::string& targetName,
                 std::int64_t nowMs);

    // The live invite owned by `owner`, if any.
    Invite* findForOwner(const Client& owner, std::int64_t nowMs);

    // Drops the invite owned by `owner` (disconnect, accept, withdrawal).
    std::optional<Invite> removeFor(const Client& owner);

    // Drops the invite addressed to `targetName` (decline). Returns it so
    // the caller can notify the inviter.
    std::optional<Invite> removeTo(const std::string& targetName);

    void sweep(std::int64_t nowMs);

    std::size_t size() const { return invites_.size(); }

private:
    std::vector<Invite> invites_;
};
