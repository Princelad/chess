#include <chess/db/moderation_store.h>

namespace chess::db {

ModerationStore::ModerationStore(Database& db) : db_(db) {}

bool ModerationStore::addReport(std::optional<std::int64_t> playerId,
                                const std::string& target,
                                std::int64_t gameId,
                                const std::string& reason,
                                std::int64_t createdAt)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "INSERT INTO reports (player_id, target, game_id, reason, "
            "created_at) VALUES (?, ?, ?, ?, ?)")) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    bool ok = playerId.has_value() ? stmt.bind(1, *playerId)
                                   : stmt.bindNull(1);
    if (ok) ok = stmt.bind(2, target);
    if (ok) ok = stmt.bind(3, gameId);
    if (ok) ok = stmt.bind(4, reason);
    if (ok) ok = stmt.bind(5, createdAt);
    if (!ok) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "report insert failed";
        return false;
    }
    return true;
}

std::vector<ReportRow> ModerationStore::listReports()
{
    errorMessage_.clear();
    std::vector<ReportRow> rows;
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "SELECT r.player_id, COALESCE(p.name, ''), r.target, r.game_id, "
            "r.reason, r.created_at FROM reports r "
            "LEFT JOIN players p ON p.id = r.player_id "
            "ORDER BY r.created_at DESC, r.rowid DESC")) {
        errorMessage_ = stmt.errorMessage();
        return rows;
    }
    while (stmt.step() == Statement::Step::Ready) {
        ReportRow row;
        row.playerId = stmt.columnInt64(0);
        row.reporter = stmt.columnText(1);
        row.target = stmt.columnText(2);
        row.gameId = stmt.columnInt64(3);
        row.reason = stmt.columnText(4);
        row.createdAt = stmt.columnInt64(5);
        rows.push_back(std::move(row));
    }
    if (!stmt.errorMessage().empty())
        errorMessage_ = stmt.errorMessage();
    return rows;
}

bool ModerationStore::banPlayer(std::int64_t playerId, std::int64_t until,
                                const std::string& reason)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "INSERT INTO bans (player_id, until, reason) VALUES (?, ?, ?) "
            "ON CONFLICT(player_id) DO UPDATE SET until = excluded.until, "
            "reason = excluded.reason")) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (!stmt.bind(1, playerId) || !stmt.bind(2, until)
        || !stmt.bind(3, reason)) {
        errorMessage_ = stmt.errorMessage();
        return false;
    }
    if (stmt.step() != Statement::Step::Done) {
        errorMessage_ = stmt.errorMessage();
        if (errorMessage_.empty())
            errorMessage_ = "ban insert failed";
        return false;
    }
    return true;
}

std::optional<BanRow> ModerationStore::activeBan(std::int64_t playerId,
                                                 std::int64_t nowSec)
{
    errorMessage_.clear();
    Statement stmt;
    if (!stmt.prepare(db_.handle(),
            "SELECT b.player_id, p.name, b.until, b.reason FROM bans b "
            "JOIN players p ON p.id = b.player_id "
            "WHERE b.player_id = ? AND (b.until = 0 OR b.until > ?)")
        || !stmt.bind(1, playerId) || !stmt.bind(2, nowSec)) {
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
    BanRow row;
    row.playerId = stmt.columnInt64(0);
    row.name = stmt.columnText(1);
    row.until = stmt.columnInt64(2);
    row.reason = stmt.columnText(3);
    return row;
}

bool ModerationStore::isBanned(std::int64_t playerId, std::int64_t nowSec)
{
    return activeBan(playerId, nowSec).has_value();
}

} // namespace chess::db
