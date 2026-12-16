#include <chess/db/daily_store.h>

namespace chess::db {

namespace {

constexpr const char* SelectColumns =
    "SELECT id, white_id, black_id, white_name, black_name, variant, "
    "start_fen, days_per_move, rated, status, result, reason, san_moves, "
    "created_at, last_move_at, next_deadline, draw_offer_by, draw_offer_at "
    "FROM daily_games";

} // namespace

DailyStore::DailyStore(Database& db) : db_(db) {}

std::optional<std::int64_t> DailyStore::create(const DailyGame& game)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "INSERT INTO daily_games (white_id, black_id, white_name, "
            "black_name, variant, start_fen, days_per_move, rated, status, "
            "san_moves, created_at, last_move_at, next_deadline) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'open', ?, ?, ?, ?)")) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    bool ok = game.whiteId.has_value()
        ? stmt.bind(1, *game.whiteId) : stmt.bindNull(1);
    if (ok)
        ok = game.blackId.has_value()
            ? stmt.bind(2, *game.blackId) : stmt.bindNull(2);
    if (ok) ok = stmt.bind(3, game.whiteName);
    if (ok) ok = stmt.bind(4, game.blackName);
    if (ok) ok = stmt.bind(5, game.variant);
    if (ok) ok = stmt.bind(6, game.startFen);
    if (ok) ok = stmt.bind(7, std::int64_t(game.daysPerMove));
    if (ok) ok = stmt.bind(8, std::int64_t(game.rated ? 1 : 0));
    if (ok) ok = stmt.bind(9, game.sanMoves);
    if (ok) ok = stmt.bind(10, game.createdAt);
    if (ok) ok = stmt.bind(11, game.lastMoveAt);
    if (ok) ok = stmt.bind(12, game.nextDeadline);
    if (!ok) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "daily game insert failed";
        return std::nullopt;
    }
    return sqlite3_last_insert_rowid(db_.handle());
}

std::optional<DailyGame> DailyStore::byId(std::int64_t id)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(), std::string(SelectColumns) + " WHERE id = ?")
        || !stmt.bind(1, id)) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    const auto step = stmt.step();
    if (step == Statement::Step::Error) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    if (step == Statement::Step::Done)
        return std::nullopt;
    DailyGame game;
    scanRow(stmt, game);
    return game;
}

std::vector<DailyGame> DailyStore::openGames()
{
    errorMessage_.clear();
    std::vector<DailyGame> games;
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            std::string(SelectColumns) + " WHERE status = 'open' ORDER BY id")) {
        errorMessage_ = stmt.errorMessage();
        return games;
    }
    while (stmt.step() == Statement::Step::Ready) {
        DailyGame game;
        scanRow(stmt, game);
        games.push_back(std::move(game));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return games;
}

std::vector<DailyGame> DailyStore::listForPlayer(std::int64_t playerId)
{
    errorMessage_.clear();
    std::vector<DailyGame> games;
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            std::string(SelectColumns)
                + " WHERE white_id = ?1 OR black_id = ?1 ORDER BY id DESC "
                  "LIMIT 100")
        || !stmt.bind(1, playerId)) {
        errorMessage_ = stmt.errorMessage();
        return games;
    }
    while (stmt.step() == Statement::Step::Ready) {
        DailyGame game;
        scanRow(stmt, game);
        games.push_back(std::move(game));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return games;
}

bool DailyStore::join(std::int64_t id, std::int64_t blackId,
                      const std::string& blackName, bool rated,
                      std::int64_t nextDeadline)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "UPDATE daily_games SET black_id = ?1, black_name = ?2, "
            "rated = ?3, next_deadline = ?4 "
            "WHERE id = ?5 AND status = 'open' AND black_id IS NULL")
        || !stmt.bind(1, blackId)
        || !stmt.bind(2, blackName)
        || !stmt.bind(3, std::int64_t(rated ? 1 : 0))
        || !stmt.bind(4, nextDeadline)
        || !stmt.bind(5, id)) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "daily game join failed";
        return false;
    }
    if (sqlite3_changes(db_.handle()) == 0) {
        errorMessage_ = "daily game has no open seat";
        return false;
    }
    return true;
}

bool DailyStore::setDrawOffer(std::int64_t id, int seat, std::int64_t at)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "UPDATE daily_games SET draw_offer_by = ?1, draw_offer_at = ?2 "
            "WHERE id = ?3 AND status = 'open'")
        || !stmt.bind(1, std::int64_t(seat))
        || !stmt.bind(2, at)
        || !stmt.bind(3, id)) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "daily draw offer failed";
        return false;
    }
    if (sqlite3_changes(db_.handle()) == 0) {
        errorMessage_ = "daily game is not open";
        return false;
    }
    return true;
}

bool DailyStore::clearDrawOffer(std::int64_t id)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "UPDATE daily_games SET draw_offer_by = 0, draw_offer_at = 0 "
            "WHERE id = ? AND status = 'open'")
        || !stmt.bind(1, id)) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "daily draw clear failed";
        return false;
    }
    if (sqlite3_changes(db_.handle()) == 0) {
        errorMessage_ = "daily game is not open";
        return false;
    }
    return true;
}

bool DailyStore::recordMove(std::int64_t id, const DailyMoveWrite& write)
{
    errorMessage_.clear();
    Statement stmt;
    // One UPDATE is one transaction: the SAN append, the fresh deadline and
    // the finishing result land together or not at all.
    if (!stmt.prepare(db_.handle(),
            "UPDATE daily_games SET "
            "san_moves = CASE WHEN san_moves = '' THEN ?1 "
            "ELSE san_moves || ' ' || ?1 END, "
            "last_move_at = ?2, next_deadline = ?3, "
            "draw_offer_by = 0, draw_offer_at = 0, "
            "status = CASE WHEN ?4 THEN 'finished' ELSE status END, "
            "result = CASE WHEN ?4 THEN ?5 ELSE result END, "
            "reason = CASE WHEN ?4 THEN ?6 ELSE reason END "
            "WHERE id = ?7 AND status = 'open'")
        || !stmt.bind(1, write.san)
        || !stmt.bind(2, write.lastMoveAt)
        || !stmt.bind(3, write.nextDeadline)
        || !stmt.bind(4, std::int64_t(write.finished ? 1 : 0))
        || !stmt.bind(5, std::int64_t(write.result))
        || !stmt.bind(6, std::int64_t(write.reason))
        || !stmt.bind(7, id)) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "daily move update failed";
        return false;
    }
    if (sqlite3_changes(db_.handle()) == 0) {
        errorMessage_ = "daily game is not open";
        return false;
    }
    return true;
}

bool DailyStore::finish(std::int64_t id, int result, int reason)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "UPDATE daily_games SET status = 'finished', result = ?, "
            "reason = ?, next_deadline = 0, draw_offer_by = 0, "
            "draw_offer_at = 0 WHERE id = ? AND status = 'open'")
        || !stmt.bind(1, std::int64_t(result))
        || !stmt.bind(2, std::int64_t(reason))
        || !stmt.bind(3, id)) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "daily game finish failed";
        return false;
    }
    if (sqlite3_changes(db_.handle()) == 0) {
        errorMessage_ = "daily game is not open";
        return false;
    }
    return true;
}

void DailyStore::scanRow(const Statement& stmt, DailyGame& game)
{
    game.id = stmt.columnInt64(0);
    game.whiteId = stmt.columnIsNull(1)
        ? std::nullopt : std::optional<std::int64_t>(stmt.columnInt64(1));
    game.blackId = stmt.columnIsNull(2)
        ? std::nullopt : std::optional<std::int64_t>(stmt.columnInt64(2));
    game.whiteName = stmt.columnText(3);
    game.blackName = stmt.columnText(4);
    game.variant = stmt.columnText(5);
    game.startFen = stmt.columnText(6);
    game.daysPerMove = stmt.columnInt(7);
    game.rated = stmt.columnInt(8) != 0;
    game.finished = stmt.columnText(9) == "finished";
    game.result = stmt.columnInt(10);
    game.reason = stmt.columnInt(11);
    game.sanMoves = stmt.columnText(12);
    game.createdAt = stmt.columnInt64(13);
    game.lastMoveAt = stmt.columnInt64(14);
    game.nextDeadline = stmt.columnInt64(15);
    game.drawOfferBy = stmt.columnInt(16);
    game.drawOfferAt = stmt.columnInt64(17);
}

} // namespace chess::db
