#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include <chess/board.h>
#include <chess/db/daily_store.h>
#include <chess/db/player_store.h>
#include <chess/net/messages.h>

namespace chess::server {

// Daily / correspondence games (22.1). Accounts only; a guest has no durable
// identity, so a daily game always has two player ids. Rated iff the variant
// feeds the rating tables (variantIsRated), exactly like a live match. The
// days-per-move setting is persisted as the time-control string "3d", which
// classifyTimeControl keys as the "daily" rating class.
struct DailyCreateRequest {
    std::string whiteName;
    std::string blackName;
    std::int64_t whiteId = 0;
    std::int64_t blackId = 0;
    std::string variant;  // exact core tag; empty = standard
    std::string startFen; // empty = the standard start position
    int daysPerMove = 1;
};

enum class DailyMoveResult { Ok, NotFound, NotYourTurn, IllegalMove, Error };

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
    DailyMoveResult playMove(std::int64_t id, std::int64_t playerId,
                             const std::string& san, std::int64_t now,
                             std::string* error = nullptr);
    // Flags the side to move in every game whose deadline has passed. Returns
    // the number of games finished this pass.
    int sweep(std::int64_t now);

    std::size_t openCount() const { return live_.size(); }

private:
    struct Live {
        chess::db::DailyGame row;
        chess::Board board;
    };

    void finishGame(std::map<std::int64_t, Live>::iterator it,
                    chess::net::GameResult result,
                    chess::net::GameOverReason reason);
    static std::string timeControlFor(int daysPerMove);

    chess::db::DailyStore& store_;
    chess::db::PlayerStore* players_;
    std::map<std::int64_t, Live> live_;
};

} // namespace chess::server
