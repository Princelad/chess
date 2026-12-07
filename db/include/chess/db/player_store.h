#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <chess/db/database.h>
#include <chess/net/messages.h>

#include <vector>

namespace chess::db {

// A registered account. The rating columns already carry the Glicko-2
// defaults; phase 10.2 filled them on completed rated games; since 11.1b
// they mirror the "unlimited" class row exactly (per-class truth lives in
// the player_ratings table). Guests never get rows in this table — games
// reference them by name only.
struct Player {
    std::int64_t id = 0;
    std::string name;
    double rating = 1500.0;
    double ratingDeviation = 350.0;
    double volatility = 0.06;
    int wins = 0;
    int losses = 0;
    int draws = 0;
    std::int64_t createdAt = 0;
    std::int64_t lastSeen = 0;
    // Unix time of the last rated game (0 = never rated), feeding idle-period
    // deviation growth on the next login.
    std::int64_t lastRatedAt = 0;
};

// One rating class's bookkeeping (11.1b), keyed by classifyTimeControl
// ("unlimited"/bullet/blitz/rapid/classical). A missing row reads as the
// factory defaults — accounts own rows only for classes they actually rated.
struct ClassRating {
    std::int64_t playerId = 0;
    std::string ratingClass;
    double rating = 1500.0;
    double ratingDeviation = 350.0;
    double volatility = 0.06;
    int wins = 0;
    int losses = 0;
    int draws = 0;
    std::int64_t lastRatedAt = 0;
};

// Post-update snapshots of the two participants of a rated game.
struct RatedUpdate {
    Player white;
    Player black;
};

// One friendship as seen from a particular account (19.1). The pair is
// stored once in id order; `incoming` tells a pending request apart from
// the viewer's own outgoing one.
struct FriendRecord {
    std::int64_t playerId = 0;
    std::string name;
    double rating = 1500.0;
    std::string status; // "pending" | "accepted"
    std::int64_t requestedBy = 0;
    std::int64_t createdAt = 0;
    bool incoming = false;
};

enum class FriendResult {
    Ok,             // a new pending request was stored
    AutoAccepted,   // the other side had already asked: now accepted
    AlreadyFriends,
    AlreadyRequested,
    NotFound,
    Invalid,
    Error,
};

// SQL-backed account store over a Database.
class PlayerStore {
public:
    explicit PlayerStore(Database& db);

    // Creates an account with a salted password hash. Returns std::nullopt
    // when the name or password fails the shared validation rules or the name
    // is already taken (comparison is case-insensitive).
    std::optional<Player> registerPlayer(const std::string& name, const std::string& password);

    std::optional<Player> byId(std::int64_t id);

    // Case-insensitive lookup, mirroring the UNIQUE COLLATE NOCASE column.
    std::optional<Player> byName(const std::string& name);

    // Verifies a login attempt against the stored salted hash and refreshes
    // last_seen on success.
    bool authenticate(const std::string& name, const std::string& password);

    // Applies one completed rated game atomically: both rows are read,
    // Glicko-2 updates them in one transaction, and wins/losses/draws counters
    // move with the result. Only WhiteWins/BlackWins/Draw are rated.
    // Since 11.1b the update is keyed to the rating class of the game's
    // time control string (classifyTimeControl; empty = "unlimited") — each
    // class rates independently in the player_ratings table, and the
    // "unlimited" class additionally keeps the legacy players-table columns
    // mirrored (that mirror is what the flat wire and old readers see).
    // Returns
    // post-update snapshots of both players (rating figures from the game's
    // class); std::nullopt when the result is not rated or a player id does
    // not exist.
    std::optional<RatedUpdate> applyRatedGame(std::int64_t whiteId,
        std::int64_t blackId, chess::net::GameResult result,
        const std::string& timeControl = {});

    // Per-class rating read (11.1b): the exact row for the class the time
    // control classifies into, factory defaults when the player has not
    // rated there yet. Used by the server to stamp match ratings and the
    // richer WelcomeMsg with figures matching the game about to be played.
    std::optional<ClassRating> classRatingFor(
        std::int64_t playerId, const std::string& timeControl);

    // All five class rows for a profile (19.3), in kRatingClasses order:
    // stored values where they exist, factory defaults otherwise. Read-only
    // — sparse accounts stay sparse.
    std::vector<ClassRating> classRatingsFor(std::int64_t playerId);

    // The class's most recent rating figures, oldest first
    // (19.3 sparkline). One point per rated game; limit <= 0 = empty.
    std::vector<double> ratingHistory(std::int64_t playerId,
        const std::string& ratingClass, int limit);

    // Applies Glicko-2 idle-period deviation growth (10.2, extended 11.1b):
    // each class row the player owns grows independently — one growth step
    // per full rating period (day) since that row's last_rated_at, capped at
    // 5000 periods (≈13.7 years of absence per login pass) and an RD of 350.
    // Rating and volatility are untouched. Returns the fresh players row with
    // the FLAT-WIRE display figures: the newest-rated class supplies
    // rating/deviation/counters (the login ProfileMsg has no time control to
    // resolve a class with), falling back to the mirrored "unlimited" row
    // when nothing was ever rated in any class. std::nullopt when the id is
    // unknown or a statement fails.
    std::optional<Player> applyIdleGrowth(std::int64_t playerId, std::int64_t now);

    // Top-N accounts by rating for the leaderboard (10.4). Only accounts that
    // finished at least minGames rated games are listed — fresh accounts sit
    // at the factory 1500 ± 350 and would bury real players otherwise.
    // Ordered by rating descending, name ascending (deterministic tie-break);
    // limit <= 0 yields an empty list. The flat leaderboard (10.4, wire has
    // no class field yet) serves the mirrored "unlimited" class; per-class
    // boards wait for the phase 12 wire.
    std::vector<Player> topPlayers(int limit, int minGames = 1);

    // Friendships (19.1): the pair is stored once with the smaller id first.
    // A request the other side already asked is accepted on the spot.
    FriendResult requestFriend(std::int64_t selfId, std::int64_t otherId);
    // Accepts an incoming pending request; false when none is pending.
    bool acceptFriend(std::int64_t selfId, std::int64_t otherId);
    // Declines an incoming pending request; false when none is pending.
    bool declineFriend(std::int64_t selfId, std::int64_t otherId);
    // Removes the row whatever its state (friend or outgoing request).
    bool removeFriend(std::int64_t selfId, std::int64_t otherId);
    // Every row involving the account, name-ordered.
    std::vector<FriendRecord> friendsOf(std::int64_t playerId);

    const std::string& errorMessage() const { return errorMessage_; }

private:
    std::optional<Player> rowBy(Statement& stmt);
    static void scanRow(const Statement& stmt, Player& player);
    // One player_ratings row by its exact class name; factory defaults when
    // the row is missing (never written).
    std::optional<ClassRating> classRowFor(
        std::int64_t playerId, const std::string& ratingClass);

    Database& db_;
    std::string errorMessage_;
};

} // namespace chess::db
