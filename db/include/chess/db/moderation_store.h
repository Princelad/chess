#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <chess/db/database.h>

namespace chess::db {

// One player report (23.5). Guests have no account, so playerId == 0 when
// the reporter was a guest and the reported target is always a display name.
struct ReportRow {
    std::int64_t playerId = 0;
    std::string reporter;
    std::string target;
    std::int64_t gameId = 0;
    std::string reason;
    std::int64_t createdAt = 0;
};

// One account ban (23.5). `until` is epoch seconds; 0 means permanent.
// `name` is filled from the joined players row on reads.
struct BanRow {
    std::int64_t playerId = 0;
    std::string name;
    std::int64_t until = 0;
    std::string reason;
};

// SQL-backed moderation records over a Database. No automatic bans: `ban`
// only runs from the admin CLI, `addReport` stores the report verbatim.
class ModerationStore {
public:
    explicit ModerationStore(Database& db);

    // Stores one report; playerId empty = guest reporter. Returns false on a
    // database error (e.g. an unknown reporter id).
    bool addReport(std::optional<std::int64_t> playerId,
                   const std::string& target, std::int64_t gameId,
                   const std::string& reason, std::int64_t createdAt);

    // All reports, newest first. Reporter name comes from the players join
    // (empty for guests).
    std::vector<ReportRow> listReports();

    // Creates or replaces the account's ban. Returns false when playerId
    // does not exist.
    bool banPlayer(std::int64_t playerId, std::int64_t until,
                   const std::string& reason);

    // The account's active ban at nowSec (until == 0 is permanent), or
    // std::nullopt when unbanned/expired.
    std::optional<BanRow> activeBan(std::int64_t playerId, std::int64_t nowSec);

    bool isBanned(std::int64_t playerId, std::int64_t nowSec);

    const std::string& errorMessage() const { return errorMessage_; }

private:
    Database& db_;
    std::string errorMessage_;
};

} // namespace chess::db
