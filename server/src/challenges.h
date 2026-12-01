#pragma once

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <chess/types.h>

struct Client;

// Private challenges (18.1): one live "play a friend" code per connection,
// ten-minute lifetime, swept by the server pass. Codes are 6 characters from
// an unambiguous alphabet (no I/O/0/1) and matched case-insensitively.
class ChallengeRegistry {
public:
    static constexpr std::int64_t LifetimeMs = 10 * 60 * 1000;
    static constexpr std::size_t CodeLength = 6;

    struct Challenge {
        std::string code;
        Client* owner = nullptr;
        std::string timeControl;
        std::string variant;
        // The creator's seat. Color::None on input means random; stored
        // resolved so accept never re-rolls.
        chess::Color color = chess::Color::White;
        std::int64_t expiresAtMs = 0;
    };

    // Registers a challenge for `owner`; nullopt when the owner already has
    // a live one (or the code space failed, practically impossible).
    std::optional<Challenge> create(Client& owner, std::string timeControl,
                                    std::string variant, chess::Color color,
                                    std::int64_t nowMs);

    // Case-insensitive lookup; nullptr when unknown or already expired (an
    // expired entry is dropped on sight).
    Challenge* find(const std::string& code, std::int64_t nowMs);

    // Removes by code (case-insensitive). Returns whether one was removed.
    bool remove(const std::string& code);

    // Drops the challenge owned by `owner`, if any.
    void removeFor(const Client& owner);

    void sweep(std::int64_t nowMs);

    std::size_t size() const { return challenges_.size(); }

private:
    std::string freshCode();

    std::vector<Challenge> challenges_;
    std::mt19937 rng_{std::random_device{}()};
};
