#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <chess/db/database.h>

namespace chess::db {

// One completed game. Registered players keep their row ids; guests have no
// players table entry, so their ids are empty while the names are always
// stored on the row itself.
struct Game {
    std::int64_t id = 0;
    std::optional<std::int64_t> whiteId;
    std::optional<std::int64_t> blackId;
    std::string whiteName;
    std::string blackName;
    int result = 0;          // chess::net::GameResult
    int reason = 0;          // chess::net::GameOverReason
    std::string timeControl; // e.g. "3+2"; empty until 11.1 clocks exist
    std::string startFen;    // empty for the standard start position
    std::string variant;     // exact core variant tag; empty = standard
    std::string sanMoves;    // space-separated SAN list; empty without moves
    std::int64_t playedAt = 0;
    // Heuristic fair-play flag (23.5): accuracy + move-time outliers. Set by
    // the server at archive time; no automatic ban follows from it.
    bool flagged = false;
};

// One candidate move from one position, aggregated over the archive (21.1).
struct ExplorerRow {
    std::string san;
    int games = 0;
    int whiteWins = 0;
    int draws = 0;
    int blackWins = 0;
    double avgRating = 1500.0; // mover's CURRENT account rating; 1500 for guests
};

// SQL-backed archive of completed games over a Database (10.3 will wire the
// server to persist into it and build PGN/browser screens on top).
class GameStore {
public:
    explicit GameStore(Database& db);

    // Inserts a completed game row; returns its id on success. Fails when a
    // player id does not exist (foreign key violation). Also indexes the
    // SAN list into game_moves for the opening explorer; an unparseable
    // chain leaves that game unindexed without failing the archive write.
    std::optional<std::int64_t> insert(const Game& game);

    std::optional<Game> byId(std::int64_t id);

    // The limit most recently completed games, newest first.
    std::vector<Game> latest(int limit);

    // latest(), restricted to games played by one account (as white or
    // black). Guests have no id and thus no per-player view.
    std::vector<Game> latestForPlayer(std::int64_t playerId, int limit);

    // latest(), restricted to one display name on either seat (19.3 guest
    // profiles). Case-insensitive; guests have no account row, so this is
    // the only way to collect their games.
    std::vector<Game> latestForName(const std::string& name, int limit);

    // Recent heuristic-flagged archive rows (23.5), newest first. Surfaced
    // to the admin CLI (`chess-server --reports`).
    std::vector<Game> flagged(int limit);

    // Opening explorer (21.1): move statistics from one position. `fen` is
    // any FEN (only the four identity fields are used). Rows are ordered by
    // game count, highest first; limit is caller-clamped.
    std::vector<ExplorerRow> explore(const std::string& fen, int limit);

    // One-shot idempotent backfill of game_moves from archive rows that have
    // no index yet. Returns how many games were indexed.
    int backfillMoveIndex();

    const std::string& errorMessage() const { return errorMessage_; }

private:
    static void scanRow(const Statement& stmt, Game& game);
    bool indexGameMoves(std::int64_t gameId, const Game& game);

    Database& db_;
    std::string errorMessage_;
};

} // namespace chess::db
