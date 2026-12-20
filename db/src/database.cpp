#include <chess/db/database.h>

#include <chrono>

namespace chess::db {
namespace {

// Schema revision 10 (23.5): reports + bans for fair-play moderation, and
// the heuristic flagged bit on archive rows. Revision 8 (phase 22.1):
// daily_games, persistent correspondence games played across logins and
// server restarts. Revision 6 (phase 21.1): game_moves, the archive-derived
// opening explorer index (one row per ply with the position it was played
// from). Revision 4 (phase 19.1): friendships (one canonical pair row) and
// rating_history (one point per player per rated game). Revision 3 (phase
// 11.1b) added per-rating-class rows keyed by classifyTimeControl; revision 2
// (phase 10.2) brought accounts + completed games and last_rated_at for
// idle-period deviation growth. Revision 7 was reserved for the deferred
// server-side puzzle rating (21.2) and never shipped. Revision 9 (22.3) adds
// the pending draw offer to daily games. Bump SchemaVersion and extend the
// migration chain when the layout changes.
constexpr int SchemaVersion = 10;

const char* SchemaSql =
    "CREATE TABLE IF NOT EXISTS players (\n"
    "    id INTEGER PRIMARY KEY AUTOINCREMENT,\n"
    "    name TEXT NOT NULL UNIQUE COLLATE NOCASE,\n"
    "    password_hash TEXT NOT NULL,\n"
    "    rating REAL NOT NULL DEFAULT 1500.0,\n"
    "    rating_deviation REAL NOT NULL DEFAULT 350.0,\n"
    "    volatility REAL NOT NULL DEFAULT 0.06,\n"
    "    wins INTEGER NOT NULL DEFAULT 0,\n"
    "    losses INTEGER NOT NULL DEFAULT 0,\n"
    "    draws INTEGER NOT NULL DEFAULT 0,\n"
    "    created_at INTEGER NOT NULL,\n"
    "    last_seen INTEGER NOT NULL\n"
    ");\n"
    "CREATE TABLE IF NOT EXISTS games (\n"
    "    id INTEGER PRIMARY KEY AUTOINCREMENT,\n"
    "    white_id INTEGER REFERENCES players(id),\n"
    "    black_id INTEGER REFERENCES players(id),\n"
    "    white_name TEXT NOT NULL,\n"
    "    black_name TEXT NOT NULL,\n"
    "    result INTEGER NOT NULL,\n"
    "    reason INTEGER NOT NULL,\n"
    "    time_control TEXT NOT NULL DEFAULT '',\n"
    "    start_fen TEXT NOT NULL DEFAULT '',\n"
    "    san_moves TEXT NOT NULL DEFAULT '',\n"
    "    played_at INTEGER NOT NULL\n"
    ");\n"
    "CREATE INDEX IF NOT EXISTS idx_games_played_at ON games (played_at);\n"
    "CREATE INDEX IF NOT EXISTS idx_games_white ON games (white_id);\n"
    "CREATE INDEX IF NOT EXISTS idx_games_black ON games (black_id);\n"
    "CREATE INDEX IF NOT EXISTS idx_players_rating ON players (rating);\n"
    // Per-class Glicko-2 bookkeeping (11.1b). The players table above stays
    // the legacy flat profile: its rating columns keep mirroring the
    // "unlimited" class exactly, so the flat wire (ProfileMsg/WelcomeMsg,
    // leaderboard top-N) and every pre-11.1b reader keep their single-number
    // meaning without protocol churn.
    "CREATE TABLE IF NOT EXISTS player_ratings (\n"
    "    player_id INTEGER NOT NULL REFERENCES players(id),\n"
    "    class TEXT NOT NULL,\n"
    "    rating REAL NOT NULL DEFAULT 1500.0,\n"
    "    rating_deviation REAL NOT NULL DEFAULT 350.0,\n"
    "    volatility REAL NOT NULL DEFAULT 0.06,\n"
    "    wins INTEGER NOT NULL DEFAULT 0,\n"
    "    losses INTEGER NOT NULL DEFAULT 0,\n"
    "    draws INTEGER NOT NULL DEFAULT 0,\n"
    "    last_rated_at INTEGER NOT NULL DEFAULT 0,\n"
    "    UNIQUE (player_id, class)\n"
    ");\n"
    "CREATE INDEX IF NOT EXISTS idx_player_ratings_board\n"
    "    ON player_ratings (class, rating);\n"
    // Friendships (19.1): one row per pair, always stored a_id < b_id.
    // requested_by keeps the direction of a pending request so each side
    // can tell an incoming offer from its own outgoing one.
    "CREATE TABLE IF NOT EXISTS friendships (\n"
    "    a_id INTEGER NOT NULL REFERENCES players(id),\n"
    "    b_id INTEGER NOT NULL REFERENCES players(id),\n"
    "    status TEXT NOT NULL,\n"
    "    requested_by INTEGER NOT NULL REFERENCES players(id),\n"
    "    created_at INTEGER NOT NULL,\n"
    "    PRIMARY KEY (a_id, b_id),\n"
    "    CHECK (a_id < b_id)\n"
    ");\n"
    "CREATE INDEX IF NOT EXISTS idx_friendships_b ON friendships (b_id);\n"
    // Rating history (19.1): one sample per player per rated game, so the
    // profile graph never replays Glicko.
    "CREATE TABLE IF NOT EXISTS rating_history (\n"
    "    player_id INTEGER NOT NULL REFERENCES players(id),\n"
    "    class TEXT NOT NULL,\n"
    "    rating REAL NOT NULL,\n"
    "    deviation REAL NOT NULL,\n"
    "    at INTEGER NOT NULL\n"
    ");\n"
    "CREATE INDEX IF NOT EXISTS idx_rating_history_player\n"
    "    ON rating_history (player_id, class, at);\n"
    // Opening explorer index (21.1): one row per accepted ply with the
    // four-field FEN key of the position it was played from. Derived from
    // games.san_moves by GameStore (best-effort; archive rows stay the
    // source of truth).
    "CREATE TABLE IF NOT EXISTS game_moves (\n"
    "    game_id INTEGER NOT NULL REFERENCES games(id),\n"
    "    ply INTEGER NOT NULL,\n"
    "    san TEXT NOT NULL,\n"
    "    position_key TEXT NOT NULL,\n"
    "    PRIMARY KEY (game_id, ply)\n"
    ");\n"
    "CREATE INDEX IF NOT EXISTS idx_game_moves_position\n"
    "    ON game_moves (position_key);\n"
    // Daily games (22.1): a persistent correspondence game. `status` is
    // "open" or "finished"; next_deadline is the wall-clock flag time of the
    // side to move, zeroed when the game finishes. Every accepted move is one
    // UPDATE that appends the SAN and (on the last move) stamps the result.
    "CREATE TABLE IF NOT EXISTS daily_games (\n"
    "    id INTEGER PRIMARY KEY AUTOINCREMENT,\n"
    "    white_id INTEGER REFERENCES players(id),\n"
    "    black_id INTEGER REFERENCES players(id),\n"
    "    white_name TEXT NOT NULL,\n"
    "    black_name TEXT NOT NULL,\n"
    "    variant TEXT NOT NULL DEFAULT '',\n"
    "    start_fen TEXT NOT NULL DEFAULT '',\n"
    "    days_per_move INTEGER NOT NULL,\n"
    "    rated INTEGER NOT NULL DEFAULT 0,\n"
    "    status TEXT NOT NULL DEFAULT 'open',\n"
    "    result INTEGER NOT NULL DEFAULT 0,\n"
    "    reason INTEGER NOT NULL DEFAULT 0,\n"
    "    san_moves TEXT NOT NULL DEFAULT '',\n"
    "    created_at INTEGER NOT NULL,\n"
    "    last_move_at INTEGER NOT NULL,\n"
    "    next_deadline INTEGER NOT NULL DEFAULT 0,\n"
    "    draw_offer_by INTEGER NOT NULL DEFAULT 0,\n"
    "    draw_offer_at INTEGER NOT NULL DEFAULT 0\n"
    ");\n"
    "CREATE INDEX IF NOT EXISTS idx_daily_games_open\n"
    "    ON daily_games (status, next_deadline);\n"
    // Moderation (23.5): player reports (player_id is NULL for guests; the
    // target is the reported display name since guests have no account) and
    // account bans (until = 0 means permanent). No automatic bans: rows are
    // only written by the server admin CLI or the report handler.
    "CREATE TABLE IF NOT EXISTS reports (\n"
    "    player_id INTEGER REFERENCES players(id),\n"
    "    target TEXT NOT NULL,\n"
    "    game_id INTEGER NOT NULL DEFAULT 0,\n"
    "    reason TEXT NOT NULL,\n"
    "    created_at INTEGER NOT NULL\n"
    ");\n"
    "CREATE TABLE IF NOT EXISTS bans (\n"
    "    player_id INTEGER PRIMARY KEY REFERENCES players(id),\n"
    "    until INTEGER NOT NULL DEFAULT 0,\n"
    "    reason TEXT NOT NULL\n"
    ");\n";

} // namespace

// ── Statement ───────────────────────────────────────────────────────────────

Statement::~Statement() { finalize(); }

bool Statement::requireStatement(const char* what)
{
    if (stmt_ != nullptr)
        return true;
    errorMessage_ = std::string("can't ") + what + " - statement is not prepared";
    return false;
}

bool Statement::prepare(sqlite3* db, const char* sql)
{
    finalize();
    db_ = db;
    if (db_ == nullptr) {
        errorMessage_ = "can't prepare - no database handle";
        return false;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt_, nullptr) != SQLITE_OK) {
        errorMessage_ = sqlite3_errmsg(db);
        return false;
    }
    return true;
}

void Statement::finalize()
{
    if (stmt_ != nullptr) {
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
    }
    db_ = nullptr;
}

bool Statement::reset()
{
    if (!requireStatement("reset"))
        return false;
    sqlite3_reset(stmt_);
    sqlite3_clear_bindings(stmt_);
    errorMessage_.clear();
    return true;
}

Statement::Step Statement::step()
{
    if (!requireStatement("step"))
        return Step::Error;
    int code = sqlite3_step(stmt_);
    if (code == SQLITE_ROW)
        return Step::Ready;
    if (code == SQLITE_DONE)
        return Step::Done;
    errorMessage_ = sqlite3_errmsg(db_);
    return Step::Error;
}

bool Statement::bind(int index, std::int64_t value)
{
    if (!requireStatement("bind"))
        return false;
    if (sqlite3_bind_int64(stmt_, index, value) != SQLITE_OK) {
        errorMessage_ = sqlite3_errmsg(db_);
        return false;
    }
    return true;
}

bool Statement::bind(int index, double value)
{
    if (!requireStatement("bind"))
        return false;
    if (sqlite3_bind_double(stmt_, index, value) != SQLITE_OK) {
        errorMessage_ = sqlite3_errmsg(db_);
        return false;
    }
    return true;
}

bool Statement::bind(int index, const std::string& value)
{
    if (!requireStatement("bind"))
        return false;
    // SQLITE_TRANSIENT makes SQLite copy the buffer, which the caller may
    // freely reuse or destroy right after the call.
    if (sqlite3_bind_text(stmt_, index, value.data(),
                          static_cast<int>(value.size()), SQLITE_TRANSIENT) != SQLITE_OK) {
        errorMessage_ = sqlite3_errmsg(db_);
        return false;
    }
    return true;
}

bool Statement::bindNull(int index)
{
    if (!requireStatement("bind"))
        return false;
    if (sqlite3_bind_null(stmt_, index) != SQLITE_OK) {
        errorMessage_ = sqlite3_errmsg(db_);
        return false;
    }
    return true;
}

int Statement::columnInt(int index) const { return sqlite3_column_int(stmt_, index); }

std::int64_t Statement::columnInt64(int index) const
{
    return sqlite3_column_int64(stmt_, index);
}

double Statement::columnDouble(int index) const
{
    return sqlite3_column_double(stmt_, index);
}

std::string Statement::columnText(int index) const
{
    const auto* text = sqlite3_column_text(stmt_, index);
    return text != nullptr ? reinterpret_cast<const char*>(text) : "";
}

bool Statement::columnIsNull(int index) const
{
    return sqlite3_column_type(stmt_, index) == SQLITE_NULL;
}

// ── Database ────────────────────────────────────────────────────────────────

std::int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

Database::~Database() { close(); }

bool Database::open(const std::string& path)
{
    close();
    errorMessage_.clear();

    // FULLMUTEX costs a little concurrency for thread safety; the server is
    // single-threaded but tests and future callers need not care.
    int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
    if (sqlite3_open_v2(path.c_str(), &handle_, flags, nullptr) != SQLITE_OK) {
        errorMessage_ = handle_ != nullptr
            ? sqlite3_errmsg(handle_)
            : "cannot open " + path;
        close();
        return false;
    }

    if (!exec("PRAGMA foreign_keys = ON")) {
        std::string message = errorMessage_;
        close();
        errorMessage_ = message;
        return false;
    }

    if (!exec(SchemaSql)) {
        std::string message = errorMessage_;
        close();
        errorMessage_ = message;
        return false;
    }

    // Migration chain: revision 1 databases (existing user files) gain the
    // last_rated_at column via ALTER; revision 3 seeds one "unlimited"
    // per-class row per existing player from their single flat rating;
    // revision 4 only needs the new empty tables SchemaSql already created.
    // Revision 6's game_moves table is the same (SchemaSql creates it empty;
    // GameStore::backfillMoveIndex fills it from the archive at startup).
    // Revision 8's daily_games table likewise needs no ALTER: SchemaSql
    // creates it empty for every file, and the stamp is the whole migration.
    // Fresh databases just get stamped.
    // Audit 3.7: the whole chain runs in ONE transaction — SQLite DDL is
    // transactional, and the old autocommit-per-statement form bricked the
    // file permanently when a crash landed between the ALTER and the
    // user_version write (the next open re-ran the ALTER and failed on
    // "duplicate column" forever).
    const int version = readUserVersion();
    if (version > SchemaVersion) {
        errorMessage_ = "database schema revision " + std::to_string(version)
            + " is newer than this build";
        close();
        return false;
    }
    if (version < SchemaVersion) {
        if (!exec("BEGIN IMMEDIATE")) {
            std::string message = errorMessage_;
            close();
            errorMessage_ = message;
            return false;
        }
        bool ok = true;
        if (version < 2) {
            ok = exec("ALTER TABLE players ADD COLUMN "
                      "last_rated_at INTEGER NOT NULL DEFAULT 0");
        }
        if (ok && version < 3) {
            // Seed per-class rows from the flat columns: every existing account
            // becomes the owner of an "unlimited" class row that exactly mirrors
            // the players-table snapshot it came from. Revision-2-and-fresh
            // accounts created later still read defaults when a class row is
            // missing, so only the historical population needs this.
            ok = exec(
                "INSERT INTO player_ratings (player_id, class, rating, "
                "rating_deviation, volatility, wins, losses, draws, "
                "last_rated_at) "
                "SELECT id, 'unlimited', rating, rating_deviation, volatility, "
                "wins, losses, draws, COALESCE(last_rated_at, 0) FROM players");
        }
        if (ok && version < 5) {
            // Revision 5 (phase 20) tags archived games with their rules
            // variant: the SAN list alone cannot say whether a KOTH,
            // three-check or antichess game was played. Guard the ALTER: a
            // file whose stamp was restored over a newer layout already has
            // the column, and a blind ALTER bricks it (audit 3.7).
            Statement info;
            bool hasVariant = false;
            if (info.prepare(handle_, "SELECT COUNT(*) FROM "
                              "pragma_table_info('games') WHERE name = 'variant'")
                && info.step() == Statement::Step::Ready)
                hasVariant = info.columnInt(0) > 0;
            if (!hasVariant)
                ok = exec("ALTER TABLE games ADD COLUMN "
                          "variant TEXT NOT NULL DEFAULT ''");
        }
        if (ok && version < 9) {
            // Revision 9 (22.3) persists the pending daily draw offer (seat
            // and timestamp). Guarded like revision 5: a restored stamp over
            // a newer layout must never hit "duplicate column".
            Statement info;
            bool hasOffer = false;
            if (info.prepare(handle_, "SELECT COUNT(*) FROM "
                              "pragma_table_info('daily_games') WHERE name = "
                              "'draw_offer_by'")
                && info.step() == Statement::Step::Ready)
                hasOffer = info.columnInt(0) > 0;
            if (!hasOffer) {
                ok = exec("ALTER TABLE daily_games ADD COLUMN "
                          "draw_offer_by INTEGER NOT NULL DEFAULT 0")
                    && exec("ALTER TABLE daily_games ADD COLUMN "
                            "draw_offer_at INTEGER NOT NULL DEFAULT 0");
            }
        }
        if (ok && version < 10) {
            // Revision 10 (23.5): heuristic fair-play flag on archive rows.
            // The reports/bans tables come from SchemaSql; only the games
            // column needs a guarded ALTER (revision 5's pattern).
            Statement info;
            bool hasFlagged = false;
            if (info.prepare(handle_, "SELECT COUNT(*) FROM "
                              "pragma_table_info('games') WHERE name = "
                              "'flagged'")
                && info.step() == Statement::Step::Ready)
                hasFlagged = info.columnInt(0) > 0;
            if (!hasFlagged)
                ok = exec("ALTER TABLE games ADD COLUMN "
                          "flagged INTEGER NOT NULL DEFAULT 0");
        }
        if (ok)
            ok = writeUserVersion(SchemaVersion);
        if (!ok) {
            exec("ROLLBACK");
            std::string message = errorMessage_;
            close();
            errorMessage_ = message;
            return false;
        }
        if (!exec("COMMIT")) {
            std::string message = errorMessage_;
            close();
            errorMessage_ = message;
            return false;
        }
    }

    return true;}

void Database::close()
{
    if (handle_ == nullptr)
        return;
    // close_v2 defers destruction if statements are still alive; managed
    // Statement objects always finalize in their destructor anyway.
    sqlite3_close_v2(handle_);
    handle_ = nullptr;
}

bool Database::exec(const std::string& sql)
{
    errorMessage_.clear();
    if (handle_ == nullptr) {
        errorMessage_ = "database is not open";
        return false;
    }
    char* error = nullptr;
    if (sqlite3_exec(handle_, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
        errorMessage_ = error != nullptr ? error : "sqlite3_exec failed";
        sqlite3_free(error);
        return false;
    }
    return true;
}

int Database::readUserVersion()
{
    Statement stmt;
    if (!stmt.prepare(handle_, "PRAGMA user_version"))
        return -1;
    if (stmt.step() != Statement::Step::Ready)
        return -1;
    return stmt.columnInt(0);
}

bool Database::writeUserVersion(int version)
{
    return exec("PRAGMA user_version = " + std::to_string(version));
}

// ── Transaction ─────────────────────────────────────────────────────────────

Transaction::~Transaction()
{
    if (open_)
        db_.exec("ROLLBACK");
}

bool Transaction::commit()
{
    if (!open_)
        return false;
    open_ = false;
    return db_.exec("COMMIT");
}

} // namespace chess::db
