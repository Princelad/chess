#include "daily.h"

#include <sstream>
#include <utility>

#include <chess/fen.h>
#include <chess/movegen.h>
#include <chess/san.h>
#include <chess/variant.h>

#include "log.h"
#include "result_classify.h"

namespace chess::server {

namespace {

constexpr std::int64_t SecondsPerDay = 86400;

chess::Board startBoardOf(const chess::db::DailyGame& row)
{
    chess::Board board;
    if (row.startFen.empty()) {
        board = chess::Board::fromStartPos();
    } else {
        auto parsed = chess::fromFen(row.startFen);
        board = parsed.has_value() ? *parsed : chess::Board::fromStartPos();
    }
    board.setVariant(
        chess::variantFromTag(row.variant).value_or(chess::Variant::Standard));
    return board;
}

bool replayChain(chess::Board& board, const std::string& sanMoves)
{
    std::istringstream in(sanMoves);
    std::string san;
    while (in >> san) {
        auto move = chess::san::fromSan(board, san);
        if (!move.has_value() || !chess::isLegalMove(board, *move))
            return false;
        board.makeMove(*move);
    }
    return true;
}

} // namespace

DailyManager::DailyManager(chess::db::DailyStore& store,
                           chess::db::PlayerStore* players)
    : store_(store), players_(players)
{
}

std::string DailyManager::timeControlFor(int daysPerMove)
{
    return std::to_string(daysPerMove) + "d";
}

int DailyManager::load()
{
    live_.clear();
    for (auto row : store_.openGames()) {
        chess::Board board = startBoardOf(row);
        if (!replayChain(board, row.sanMoves)) {
            LOG_ERROR("Daily game " + std::to_string(row.id)
                      + " has an unreplayable SAN chain - aborting");
            store_.finish(row.id, int(chess::net::GameResult::Abort),
                          int(chess::net::GameOverReason::Abort));
            continue;
        }
        const std::int64_t id = row.id;
        live_.emplace(id, Live{std::move(row), std::move(board)});
    }
    return static_cast<int>(live_.size());
}

std::optional<std::int64_t> DailyManager::create(
    const DailyCreateRequest& request, std::int64_t now, std::string* error)
{
    auto fail = [&](const char* why) -> std::optional<std::int64_t> {
        if (error != nullptr)
            *error = why;
        return std::nullopt;
    };
    if (request.whiteId <= 0 || request.blackId <= 0)
        return fail("Daily games need two accounts");
    if (request.whiteName.empty() || request.blackName.empty())
        return fail("Both players need a name");
    // The persisted "<days>d" form is the wire vocabulary (22.2): a pacing
    // the parser refuses would leave a row with a time control that reads
    // as unlimited.
    if (!chess::net::parseDailyTimeControl(timeControlFor(request.daysPerMove)))
        return fail("Days per move must be 1-14");
    if (!request.startFen.empty()
        && !chess::fromFen(request.startFen).has_value())
        return fail("Invalid start position");

    const auto variant =
        chess::variantFromTag(request.variant).value_or(chess::Variant::Standard);

    chess::db::DailyGame row;
    row.whiteId = request.whiteId;
    row.blackId = request.blackId;
    row.whiteName = request.whiteName;
    row.blackName = request.blackName;
    row.variant = std::string(chess::variantTag(variant));
    row.startFen = request.startFen;
    row.daysPerMove = request.daysPerMove;
    row.rated = chess::variantIsRated(variant);
    row.createdAt = now;
    row.lastMoveAt = now;
    row.nextDeadline = now + std::int64_t(request.daysPerMove) * SecondsPerDay;

    const auto id = store_.create(row);
    if (!id.has_value()) {
        if (error != nullptr)
            *error = store_.errorMessage();
        return std::nullopt;
    }
    chess::Board board = startBoardOf(row);
    row.id = *id;
    live_.emplace(*id, Live{std::move(row), std::move(board)});
    return id;
}

DailyMoveResult DailyManager::playMove(std::int64_t id, std::int64_t playerId,
                                       const std::string& san,
                                       std::int64_t now, std::string* error)
{
    auto it = live_.find(id);
    if (it == live_.end()) {
        if (error != nullptr)
            *error = "No such daily game";
        return DailyMoveResult::NotFound;
    }
    Live& live = it->second;
    const bool whiteToMove = live.board.sideToMove() == chess::Color::White;
    const std::int64_t moverId =
        whiteToMove ? live.row.whiteId.value_or(0)
                    : live.row.blackId.value_or(0);
    if (moverId != playerId) {
        if (error != nullptr)
            *error = "Not your turn";
        return DailyMoveResult::NotYourTurn;
    }

    auto move = chess::san::fromSan(live.board, san);
    if (!move.has_value() || !chess::isLegalMove(live.board, *move)) {
        if (error != nullptr)
            *error = "Illegal move";
        return DailyMoveResult::IllegalMove;
    }
    const std::string canonical = chess::san::toSan(live.board, *move);
    live.board.makeMove(*move);

    chess::db::DailyMoveWrite write;
    write.san = canonical;
    write.lastMoveAt = now;
    const int days = live.row.daysPerMove;
    write.nextDeadline = now + std::int64_t(days) * SecondsPerDay;

    const auto state = chess::evaluateGameState(live.board);
    if (state == chess::GameState::Ongoing) {
        if (!store_.recordMove(id, write)) {
            if (error != nullptr)
                *error = store_.errorMessage();
            return DailyMoveResult::Error;
        }
        live.row.sanMoves = live.row.sanMoves.empty()
            ? canonical
            : live.row.sanMoves + " " + canonical;
        live.row.lastMoveAt = now;
        live.row.nextDeadline = write.nextDeadline;
        return DailyMoveResult::Ok;
    }

    const auto [result, reason] = classifyGameState(live.board, state);
    write.finished = true;
    write.result = int(result);
    write.reason = int(reason);
    write.nextDeadline = 0;
    if (!store_.recordMove(id, write)) {
        if (error != nullptr)
            *error = store_.errorMessage();
        return DailyMoveResult::Error;
    }
    finishGame(it, result, reason);
    return DailyMoveResult::Ok;
}

int DailyManager::sweep(std::int64_t now)
{
    int finished = 0;
    for (auto it = live_.begin(); it != live_.end();) {
        auto current = it++;
        if (current->second.row.nextDeadline <= 0
            || now < current->second.row.nextDeadline)
            continue;
        // Flag fall: the side to move loses on time, exactly like a live
        // clock. The board has not changed, so this is the only result the
        // stored chain can produce.
        const bool whiteToMove =
            current->second.board.sideToMove() == chess::Color::White;
        const auto result = whiteToMove ? chess::net::GameResult::BlackWins
                                        : chess::net::GameResult::WhiteWins;
        if (!store_.finish(current->first, int(result),
                           int(chess::net::GameOverReason::Timeout))) {
            // Retry next pass rather than rating a row still marked open
            // (a restart would otherwise flag and rate it a second time).
            LOG_WARN("Daily deadline finish failed: " + store_.errorMessage());
            continue;
        }
        finishGame(current, result, chess::net::GameOverReason::Timeout);
        ++finished;
    }
    return finished;
}

void DailyManager::finishGame(std::map<std::int64_t, Live>::iterator it,
                              chess::net::GameResult result,
                              chess::net::GameOverReason reason)
{
    const chess::db::DailyGame row = it->second.row;
    live_.erase(it);

    if (!row.rated || players_ == nullptr || !row.whiteId.has_value()
        || !row.blackId.has_value())
        return;
    if (result == chess::net::GameResult::Abort)
        return;
    if (!players_->applyRatedGame(*row.whiteId, *row.blackId, result,
                                  timeControlFor(row.daysPerMove))
             .has_value()) {
        LOG_WARN("Daily rated update failed: " + players_->errorMessage());
        return;
    }
    LOG_INFO("Daily game " + std::to_string(row.id) + " rated (result "
             + std::to_string(int(result)) + ")");
}

} // namespace chess::server
