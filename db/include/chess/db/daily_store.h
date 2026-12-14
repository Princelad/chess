#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <chess/db/database.h>

namespace chess::db {

// One persistent daily/correspondence game (22.1). Accounts only; the row
// carries display names so a finished game still reads after an account is
// removed.
struct DailyGame {
    std::int64_t id = 0;
    std::optional<std::int64_t> whiteId;
    std::optional<std::int64_t> blackId;
    std::string whiteName;
    std::string blackName;
    std::string variant;  // exact core tag; empty = standard
    std::string startFen; // empty = the standard start position
    int daysPerMove = 1;
    bool rated = false;
    bool finished = false;
    int result = 0; // net::GameResult once finished
    int reason = 0; // net::GameOverReason once finished
    std::string sanMoves;
    std::int64_t createdAt = 0;
    std::int64_t lastMoveAt = 0;
    // Wall-clock seconds when the side to move flags; 0 on a finished game.
    std::int64_t nextDeadline = 0;
};

// One accepted move. When finished is set, the game's result and reason are
// committed by the same UPDATE as the SAN append (22.1).
struct DailyMoveWrite {
    std::string san;
    std::int64_t lastMoveAt = 0;
    std::int64_t nextDeadline = 0;
    bool finished = false;
    int result = 0;
    int reason = 0;
};

// SQL-backed daily-game table. Status is "open" or "finished"; every mutation
// touches only an open row, so a late move can never revive a finished game.
class DailyStore {
public:
    explicit DailyStore(Database& db);

    std::optional<std::int64_t> create(const DailyGame& game);
    std::optional<DailyGame> byId(std::int64_t id);
    // Every open game, oldest first (manager restart recovery order).
    std::vector<DailyGame> openGames();
    // Appends one accepted SAN; returns false when the row is missing or no
    // longer open.
    bool recordMove(std::int64_t id, const DailyMoveWrite& write);
    bool finish(std::int64_t id, int result, int reason);

    const std::string& errorMessage() const { return errorMessage_; }

private:
    static void scanRow(const Statement& stmt, DailyGame& game);

    Database& db_;
    std::string errorMessage_;
};

} // namespace chess::db
