#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <chess/board.h>
#include <chess/db/daily_store.h>
#include <chess/db/player_store.h>
#include <chess/net/messages.h>

namespace chess::server {

// Daily / correspondence games (22.1). Accounts only; a guest has no durable
// identity, so a daily game always has at least a White account. Create
// leaves the Black seat open (22.3): DailyJoin claims it and starts the
// clock. Rated iff the variant feeds the rating tables (variantIsRated),
// exactly like a live match. The days-per-move setting is persisted as the
// time-control string "3d", which classifyTimeControl keys as the "daily"
// rating class.
struct DailyCreateRequest {
    std::string whiteName;
    std::string blackName;  // empty = open seat
    std::int64_t whiteId = 0;
    std::int64_t blackId = 0;  // 0 = open seat
    std::string variant;  // exact core tag; empty = standard
    std::string startFen; // empty = the standard start position
    int daysPerMove = 1;
};

enum class DailyMoveResult {
    Ok,
    NotFound,
    NotYourTurn,
    IllegalMove,
    WaitingForOpponent,
    TimedOut,
    Error,
};

enum class DailyJoinResult { Ok, NotFound, OwnGame, SeatTaken, Error };

enum class DailyActionResult {
    Ok,
    NotFound,
    NotSeat,
    NoOpponent,
    NoOffer,
    OwnOffer,
    AlreadyOffered,
    Expired,
    TimedOut,
    Error,
};

// One game as one account sees it: the row plus that account's seat and
// whether it is their move.
struct DailyGameView {
    chess::db::DailyGame row;
    chess::Color yourColor = chess::Color::White;
    bool yourTurn = false;
};

// A pending draw offer dies after this many seconds (22.3).
constexpr std::int64_t DrawOfferTtlSeconds = 86400;

// Owns the live boards of every open daily game. A move is validated by the
// same rules engine a live match uses (SAN -> Move -> makeMove), persisted as
// one UPDATE, and the game finishes (and rates) on the very move that ends it.
// The board is rebuilt from the stored SAN chain on load, so a restart resumes
// every open game byte-for-byte.
class DailyManager {
public:
    explicit DailyManager(chess::db::DailyStore& store,
                          chess::db::PlayerStore* players = nullptr);

    // Rebuilds every open game. An unreplayable chain is finished as an abort
    // (never indexed half-way, never left to wedge the pass). Returns the
    // number of games now live.
    int load();

    std::optional<std::int64_t> create(const DailyCreateRequest& request,
                                       std::int64_t now,
                                       std::string* error = nullptr);
    // Claims the open Black seat and starts the clock.
    DailyJoinResult join(std::int64_t id, std::int64_t playerId,
                         const std::string& playerName, std::int64_t now,
                         std::string* error = nullptr);
    DailyMoveResult playMove(std::int64_t id, std::int64_t playerId,
                             const std::string& san, std::int64_t now,
                             std::string* error = nullptr);
    // Resigning a waiting game cancels it (Abort); otherwise the opponent
    // wins on Resignation.
    DailyActionResult resign(std::int64_t id, std::int64_t playerId,
                             std::int64_t now, std::string* error = nullptr);
    DailyActionResult offerDraw(std::int64_t id, std::int64_t playerId,
                                std::int64_t now, std::string* error = nullptr);
    DailyActionResult answerDraw(std::int64_t id, std::int64_t playerId,
                                 bool accept, std::int64_t now,
                                 std::string* error = nullptr);
    // The game as this account sees it (expired offers are cleared on read).
    std::optional<DailyGameView> stateOf(std::int64_t id,
                                         std::int64_t playerId,
                                         std::int64_t now);
    // This account's games, newest first.
    std::vector<DailyGameView> listFor(std::int64_t playerId,
                                       std::int64_t now);
    // Open games where both seats exist and it is this account's move.
    int yourMoveCount(std::int64_t playerId) const;

    // Flags the side to move in every game whose deadline has passed. Returns
    // the number of games finished this pass; when finishedOut is set, the
    // finished rows are appended so the server can notify both seats.
    int sweep(std::int64_t now,
              std::vector<chess::db::DailyGame>* finishedOut = nullptr);

    std::size_t openCount() const { return live_.size(); }

private:
    struct Live {
        chess::db::DailyGame row;
        chess::Board board;
    };

    void finishGame(std::map<std::int64_t, Live>::iterator it,
                    chess::net::GameResult result,
                    chess::net::GameOverReason reason);
    // Finishes a game whose deadline has lapsed as a timeout win for the
    // opponent of the side to move. Returns false when not due or the store
    // write failed (retried on the next sweep).
    bool expireIfDue(std::map<std::int64_t, Live>::iterator it,
                     std::int64_t now);
    void clearStaleOffer(Live& live, std::int64_t now);
    static std::string timeControlFor(int daysPerMove);

    chess::db::DailyStore& store_;
    chess::db::PlayerStore* players_;
    std::map<std::int64_t, Live> live_;
};

} // namespace chess::server
