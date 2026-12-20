#include <chess/db/game_store.h>

#include <chess/board.h>
#include <chess/san.h>
#include <chess/variant.h>

#include <optional>
#include <sstream>
#include <utility>

namespace chess::db {

namespace {

constexpr const char* SelectColumns =
    "SELECT id, white_id, black_id, white_name, black_name, result, reason, "
    "time_control, start_fen, san_moves, played_at, variant, flagged FROM games";

// The explorer's identity for a position: the four-field FEN (placement,
// side to move, castling rights, en passant). The clocks and move number are
// noise. Input shorter than four fields is used as given.
std::string positionKeyOf(const std::string& fen)
{
    std::size_t pos = 0;
    for (int field = 0; field < 4; ++field) {
        pos = fen.find(' ', pos);
        if (pos == std::string::npos)
            return fen;
        ++pos;
    }
    return fen.substr(0, pos - 1);
}

} // namespace

GameStore::GameStore(Database& db) : db_(db) {}

std::optional<std::int64_t> GameStore::insert(const Game& game)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "INSERT INTO games (white_id, black_id, white_name, black_name, "
            "result, reason, time_control, start_fen, san_moves, played_at, "
            "variant, flagged) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    if (game.whiteId.has_value())
        stmt.bind(1, *game.whiteId);
    else
        stmt.bindNull(1);
    if (game.blackId.has_value())
        stmt.bind(2, *game.blackId);
    else
        stmt.bindNull(2);
    if (!stmt.bind(3, game.whiteName) || !stmt.bind(4, game.blackName)
        || !stmt.bind(5, std::int64_t(game.result)) || !stmt.bind(6, std::int64_t(game.reason))
        || !stmt.bind(7, game.timeControl) || !stmt.bind(8, game.startFen)
        || !stmt.bind(9, game.sanMoves) || !stmt.bind(10, game.playedAt)
        || !stmt.bind(11, game.variant)
        || !stmt.bind(12, std::int64_t(game.flagged ? 1 : 0))) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "game insert failed";
        return std::nullopt;
    }
    const std::int64_t id = sqlite3_last_insert_rowid(db_.handle());
    // Best-effort derived index: a game whose SAN chain does not replay
    // stays archived (the row above is the source of truth) but is invisible
    // to the explorer.
    indexGameMoves(id, game);
    return id;
}

std::optional<Game> GameStore::byId(std::int64_t id)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(), std::string(SelectColumns) + " WHERE id = ?")
        || !stmt.bind(1, id)) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    const auto result = stmt.step();
    if (result == Statement::Step::Error) {
        errorMessage_ = stmt.errorMessage();
        return std::nullopt;
    }
    if (result == Statement::Step::Done)
        return std::nullopt;
    Game game;
    scanRow(stmt, game);
    return game;
}

std::vector<Game> GameStore::latest(int limit)
{
    errorMessage_.clear();
    std::vector<Game> games;
    if (limit <= 0)
        return games;
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            std::string(SelectColumns) + " ORDER BY id DESC LIMIT ?")
        || !stmt.bind(1, std::int64_t(limit))) {
        errorMessage_ = stmt.errorMessage();
        return games;
    }
    while (stmt.step() == Statement::Step::Ready) {
        Game game;
        scanRow(stmt, game);
        games.push_back(std::move(game));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return games;
}

std::vector<Game> GameStore::latestForPlayer(std::int64_t playerId, int limit)
{
    errorMessage_.clear();
    std::vector<Game> games;
    if (playerId <= 0 || limit <= 0)
        return games;
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            std::string(SelectColumns)
            + " WHERE white_id = ? OR black_id = ? ORDER BY id DESC LIMIT ?")
        || !stmt.bind(1, playerId) || !stmt.bind(2, playerId)
        || !stmt.bind(3, std::int64_t(limit))) {
        errorMessage_ = stmt.errorMessage();
        return games;
    }
    while (stmt.step() == Statement::Step::Ready) {
        Game game;
        scanRow(stmt, game);
        games.push_back(std::move(game));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return games;
}

std::vector<Game> GameStore::latestForName(const std::string& name, int limit)
{
    errorMessage_.clear();
    std::vector<Game> games;
    if (name.empty() || limit <= 0)
        return games;
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            std::string(SelectColumns)
            + " WHERE white_name = ? COLLATE NOCASE OR black_name = ? COLLATE NOCASE"
              " ORDER BY id DESC LIMIT ?")
        || !stmt.bind(1, name) || !stmt.bind(2, name)
        || !stmt.bind(3, std::int64_t(limit))) {
        errorMessage_ = stmt.errorMessage();
        return games;
    }
    while (stmt.step() == Statement::Step::Ready) {
        Game game;
        scanRow(stmt, game);
        games.push_back(std::move(game));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return games;
}

std::vector<Game> GameStore::flagged(int limit)
{
    errorMessage_.clear();
    std::vector<Game> games;
    if (limit <= 0)
        return games;
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            std::string(SelectColumns)
            + " WHERE flagged = 1 ORDER BY id DESC LIMIT ?")
        || !stmt.bind(1, std::int64_t(limit))) {
        errorMessage_ = stmt.errorMessage();
        return games;
    }
    while (stmt.step() == Statement::Step::Ready) {
        Game game;
        scanRow(stmt, game);
        games.push_back(std::move(game));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return games;
}

bool GameStore::indexGameMoves(std::int64_t gameId, const Game& game)
{
    if (game.sanMoves.empty())
        return false;
    std::optional<Board> board = game.startFen.empty()
        ? std::optional<Board>(Board::fromStartPos())
        : Board::fromFen(game.startFen);
    if (!board)
        return false;
    board->setVariant(
        chess::variantFromTag(game.variant).value_or(chess::Variant::Standard));

    // Validate the whole chain before writing: a half-indexed game would
    // pollute the explorer with a truncated line.
    std::vector<std::pair<std::string, std::string>> rows; // (key, san)
    std::istringstream in(game.sanMoves);
    std::string san;
    while (in >> san) {
        auto move = chess::san::fromSan(*board, san);
        if (!move)
            return false;
        rows.emplace_back(positionKeyOf(board->toFen()), san);
        board->makeMove(*move);
    }
    if (rows.empty())
        return false;

    // One transaction for the whole line: a per-ply autocommit would fsync
    // hundreds of times on the server loop, and a crash mid-write must not
    // leave a truncated line.
    Transaction tx(db_);
    if (!tx)
        return false;

    Statement del;
    if (!del.prepare(db_.handle(), "DELETE FROM game_moves WHERE game_id = ?")
        || !del.bind(1, gameId) || del.step() != Statement::Step::Done)
        return false;

    Statement ins;
    if (!ins.prepare(db_.handle(),
            "INSERT OR IGNORE INTO game_moves (game_id, ply, san, position_key) "
            "VALUES (?, ?, ?, ?)"))
        return false;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (!ins.bind(1, gameId)
            || !ins.bind(2, std::int64_t(i) + 1)
            || !ins.bind(3, rows[i].second)
            || !ins.bind(4, rows[i].first)
            || ins.step() != Statement::Step::Done)
            return false;
        ins.reset();
    }
    return tx.commit();
}

std::vector<ExplorerRow> GameStore::explore(const std::string& fen, int limit)
{
    errorMessage_.clear();
    std::vector<ExplorerRow> rows;
    const std::string key = positionKeyOf(fen);
    if (limit <= 0 || key.empty())
        return rows;
    // DISTINCT (game, move) so a game that revisits the same position
    // counts once. Rating = the mover's CURRENT account rating (the archive
    // stores no per-game rating); guests read 1500.
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "SELECT san, COUNT(*), "
            "SUM(result = 0), SUM(result = 2), SUM(result = 1), "
            "AVG(COALESCE(rating, 1500.0)) FROM ("
            "  SELECT DISTINCT gm.game_id, gm.san, g.result, p.rating"
            "  FROM game_moves gm"
            "  JOIN games g ON g.id = gm.game_id"
            "  LEFT JOIN players p ON p.id = CASE WHEN gm.ply % 2 = 1"
            "    THEN g.white_id ELSE g.black_id END"
            "  WHERE gm.position_key = ?"
            "    AND g.result IN (0, 1, 2)" // decisive/draw; aborts are no stat
            "    AND g.variant IN ('', 'chess960')" // standard rules only
            ") GROUP BY san ORDER BY COUNT(*) DESC, san LIMIT ?")
        || !stmt.bind(1, key) || !stmt.bind(2, std::int64_t(limit))) {
        errorMessage_ = stmt.errorMessage();
        return rows;
    }
    while (stmt.step() == Statement::Step::Ready) {
        ExplorerRow row;
        row.san = stmt.columnText(0);
        row.games = stmt.columnInt(1);
        row.whiteWins = stmt.columnInt(2);
        row.draws = stmt.columnInt(3);
        row.blackWins = stmt.columnInt(4);
        row.avgRating = stmt.columnDouble(5);
        rows.push_back(std::move(row));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return rows;
}

int GameStore::backfillMoveIndex()
{
    errorMessage_.clear();
    // Audit 13: index in id-ordered batches. The old one-shot select held the
    // whole unindexed archive (full SAN strings) in memory before writing a
    // single row; a large archive meant a startup spike proportional to the
    // database. Unreplayable rows still match on every startup and are
    // re-replayed once per start (bounded, never indexed), but the id cursor
    // always advances so they cannot starve the rows behind them.
    constexpr int BatchSize = 64;
    int indexed = 0;
    std::int64_t afterId = 0;
    for (;;) {
        std::vector<Game> batch;
        {
            Statement stmt;
            if (!stmt.prepare(db_.handle(),
                    std::string(SelectColumns)
                    + " WHERE id > ? AND san_moves <> '' AND NOT EXISTS"
                      " (SELECT 1 FROM game_moves gm WHERE gm.game_id = games.id)"
                      " ORDER BY id LIMIT ?")
                || !stmt.bind(1, afterId)
                || !stmt.bind(2, std::int64_t(BatchSize))) {
                errorMessage_ = stmt.errorMessage();
                return indexed;
            }
            while (stmt.step() == Statement::Step::Ready) {
                Game game;
                scanRow(stmt, game);
                batch.push_back(std::move(game));
            }
            if (!stmt.errorMessage().empty()) {
                errorMessage_ = stmt.errorMessage();
                return indexed;
            }
        }
        if (batch.empty())
            break;
        for (const auto& game : batch) {
            afterId = game.id; // advance even for an unreplayable row
            if (indexGameMoves(game.id, game))
                ++indexed;
        }
    }
    return indexed;
}

void GameStore::scanRow(const Statement& stmt, Game& game)
{
    game.id = stmt.columnInt64(0);
    game.whiteId = stmt.columnIsNull(1)
        ? std::nullopt : std::optional<std::int64_t>(stmt.columnInt64(1));
    game.blackId = stmt.columnIsNull(2)
        ? std::nullopt : std::optional<std::int64_t>(stmt.columnInt64(2));
    game.whiteName = stmt.columnText(3);
    game.blackName = stmt.columnText(4);
    game.result = stmt.columnInt(5);
    game.reason = stmt.columnInt(6);
    game.timeControl = stmt.columnText(7);
    game.startFen = stmt.columnText(8);
    game.sanMoves = stmt.columnText(9);
    game.playedAt = stmt.columnInt64(10);
    game.variant = stmt.columnText(11);
    game.flagged = stmt.columnInt(12) != 0;
}

} // namespace chess::db
