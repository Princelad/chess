#include "daily.h"

#include <sstream>
#include <utility>

#include <chess/fen.h>
#include <chess/movegen.h>
#include <chess/net/protocol.h>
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

std::size_t sanCount(const std::string& sanMoves)
{
    std::istringstream in(sanMoves);
    std::string token;
    std::size_t count = 0;
    while (in >> token)
        ++count;
    return count;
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
    if (request.whiteId <= 0)
        return fail("Daily games need an account");
    if (request.whiteName.empty())
        return fail("The creator needs a name");
    const bool hasBlack = request.blackId > 0;
    if (hasBlack && request.blackName.empty())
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
    if (hasBlack)
        row.blackId = request.blackId;
    row.whiteName = request.whiteName;
    row.blackName = hasBlack ? request.blackName : std::string();
    row.variant = std::string(chess::variantTag(variant));
    row.startFen = request.startFen;
    row.daysPerMove = request.daysPerMove;
    row.rated = hasBlack && chess::variantIsRated(variant);
    row.createdAt = now;
    row.lastMoveAt = now;
    row.nextDeadline = hasBlack
        ? now + std::int64_t(request.daysPerMove) * SecondsPerDay
        : 0;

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
    // A message handled after the deadline must not slip a move in before
    // the next sweep pass flags the game.
    if (expireIfDue(it, now)) {
        if (error != nullptr)
            *error = "The game ended on time";
        return DailyMoveResult::TimedOut;
    }
    Live& live = it->second;
    if (!live.row.blackId.has_value()) {
        if (error != nullptr)
            *error = "Waiting for an opponent";
        return DailyMoveResult::WaitingForOpponent;
    }
    const bool whiteToMove = live.board.sideToMove() == chess::Color::White;
    const std::int64_t moverId =
        whiteToMove ? live.row.whiteId.value_or(0)
                    : live.row.blackId.value_or(0);
    if (moverId != playerId) {
        if (error != nullptr)
            *error = "Not your turn";
        return DailyMoveResult::NotYourTurn;
    }

    // Game-length cap: sanMoves rides DailyStateMsg whose wire guard refuses
    // chains past MaxDailySanLength, and the match records end at
    // MaxResumeMoves plies. End the game as a draw before an oversize packet
    // can exist (mirrors Match::handleMoveSAN).
    auto finishByCap = [&]() -> DailyMoveResult {
        LOG_INFO("Daily game " + std::to_string(id)
                 + " reached the record cap - auto-draw");
        if (!store_.finish(id, int(chess::net::GameResult::Draw),
                           int(chess::net::GameOverReason::AgreedDraw))) {
            if (error != nullptr)
                *error = store_.errorMessage();
            return DailyMoveResult::Error;
        }
        finishGame(it, chess::net::GameResult::Draw,
                   chess::net::GameOverReason::AgreedDraw);
        return DailyMoveResult::Ok;
    };
    if (sanCount(live.row.sanMoves)
        >= static_cast<std::size_t>(chess::net::MaxResumeMoves))
        return finishByCap();

    auto move = chess::san::fromSan(live.board, san);
    if (!move.has_value() || !chess::isLegalMove(live.board, *move)) {
        if (error != nullptr)
            *error = "Illegal move";
        return DailyMoveResult::IllegalMove;
    }
    const std::string canonical = chess::san::toSan(live.board, *move);
    const std::size_t newLength = live.row.sanMoves.empty()
        ? canonical.size()
        : live.row.sanMoves.size() + 1 + canonical.size();
    if (newLength > chess::net::MaxDailySanLength)
        return finishByCap();

    // Validate on a copy so a failed store write leaves the live board in
    // lockstep with the stored SAN chain.
    chess::Board next = live.board;
    next.makeMove(*move);

    chess::db::DailyMoveWrite write;
    write.san = canonical;
    write.lastMoveAt = now;
    const int days = live.row.daysPerMove;
    write.nextDeadline = now + std::int64_t(days) * SecondsPerDay;

    const auto state = chess::evaluateGameState(next);
    if (state == chess::GameState::Ongoing) {
        if (!store_.recordMove(id, write)) {
            if (error != nullptr)
                *error = store_.errorMessage();
            return DailyMoveResult::Error;
        }
        live.board = std::move(next);
        live.row.sanMoves = live.row.sanMoves.empty()
            ? canonical
            : live.row.sanMoves + " " + canonical;
        live.row.lastMoveAt = now;
        live.row.nextDeadline = write.nextDeadline;
        live.row.drawOfferBy = 0;
        live.row.drawOfferAt = 0;
        return DailyMoveResult::Ok;
    }

    const auto [result, reason] = classifyGameState(next, state);
    write.finished = true;
    write.result = int(result);
    write.reason = int(reason);
    write.nextDeadline = 0;
    if (!store_.recordMove(id, write)) {
        if (error != nullptr)
            *error = store_.errorMessage();
        return DailyMoveResult::Error;
    }
    live.board = std::move(next);
    live.row.sanMoves = live.row.sanMoves.empty()
        ? canonical
        : live.row.sanMoves + " " + canonical;
    live.row.lastMoveAt = now;
    live.row.nextDeadline = 0;
    live.row.drawOfferBy = 0;
    live.row.drawOfferAt = 0;
    finishGame(it, result, reason);
    return DailyMoveResult::Ok;
}

DailyJoinResult DailyManager::join(std::int64_t id, std::int64_t playerId,
                                   const std::string& playerName,
                                   std::int64_t now, std::string* error)
{
    auto it = live_.find(id);
    if (it == live_.end()) {
        if (error != nullptr)
            *error = "No such daily game";
        return DailyJoinResult::NotFound;
    }
    Live& live = it->second;
    if (live.row.blackId.has_value()) {
        if (error != nullptr)
            *error = "That game already has two players";
        return DailyJoinResult::SeatTaken;
    }
    if (live.row.whiteId.value_or(0) == playerId) {
        if (error != nullptr)
            *error = "That is your own game";
        return DailyJoinResult::OwnGame;
    }
    const std::int64_t deadline =
        now + std::int64_t(live.row.daysPerMove) * SecondsPerDay;
    const bool rated = chess::variantIsRated(
        chess::variantFromTag(live.row.variant)
            .value_or(chess::Variant::Standard));
    if (!store_.join(id, playerId, playerName, rated, deadline)) {
        if (error != nullptr)
            *error = store_.errorMessage();
        return DailyJoinResult::Error;
    }
    live.row.blackId = playerId;
    live.row.blackName = playerName;
    live.row.rated = rated;
    live.row.nextDeadline = deadline;
    return DailyJoinResult::Ok;
}

DailyActionResult DailyManager::resign(std::int64_t id, std::int64_t playerId,
                                       std::int64_t now, std::string* error)
{
    auto it = live_.find(id);
    if (it == live_.end()) {
        if (error != nullptr)
            *error = "No such daily game";
        return DailyActionResult::NotFound;
    }
    if (expireIfDue(it, now)) {
        if (error != nullptr)
            *error = "The game ended on time";
        return DailyActionResult::TimedOut;
    }
    Live& live = it->second;
    const bool isWhite = live.row.whiteId.value_or(0) == playerId;
    const bool isBlack = live.row.blackId.value_or(0) == playerId;
    if (!isWhite && !isBlack) {
        if (error != nullptr)
            *error = "You are not playing this game";
        return DailyActionResult::NotSeat;
    }

    // A waiting game's owner resigns = cancel the open seat.
    if (!live.row.blackId.has_value()) {
        if (!store_.finish(id, int(chess::net::GameResult::Abort),
                           int(chess::net::GameOverReason::Abort))) {
            if (error != nullptr)
                *error = store_.errorMessage();
            return DailyActionResult::Error;
        }
        finishGame(it, chess::net::GameResult::Abort,
                   chess::net::GameOverReason::Abort);
        return DailyActionResult::Ok;
    }

    const auto result = isWhite ? chess::net::GameResult::BlackWins
                                : chess::net::GameResult::WhiteWins;
    if (!store_.finish(id, int(result),
                       int(chess::net::GameOverReason::Resignation))) {
        if (error != nullptr)
            *error = store_.errorMessage();
        return DailyActionResult::Error;
    }
    finishGame(it, result, chess::net::GameOverReason::Resignation);
    return DailyActionResult::Ok;
}

DailyActionResult DailyManager::offerDraw(std::int64_t id,
                                          std::int64_t playerId,
                                          std::int64_t now, std::string* error)
{
    auto it = live_.find(id);
    if (it == live_.end()) {
        if (error != nullptr)
            *error = "No such daily game";
        return DailyActionResult::NotFound;
    }
    if (expireIfDue(it, now)) {
        if (error != nullptr)
            *error = "The game ended on time";
        return DailyActionResult::TimedOut;
    }
    Live& live = it->second;
    const bool isWhite = live.row.whiteId.value_or(0) == playerId;
    const bool isBlack = live.row.blackId.value_or(0) == playerId;
    if (!isWhite && !isBlack) {
        if (error != nullptr)
            *error = "You are not playing this game";
        return DailyActionResult::NotSeat;
    }
    if (!live.row.blackId.has_value()) {
        if (error != nullptr)
            *error = "Waiting for an opponent";
        return DailyActionResult::NoOpponent;
    }

    clearStaleOffer(live, now);
    const int seat = isWhite ? 1 : 2;
    if (live.row.drawOfferBy != 0) {
        if (error != nullptr)
            *error = live.row.drawOfferBy == seat
                ? "You already offered a draw" : "A draw offer is pending";
        return DailyActionResult::AlreadyOffered;
    }
    if (!store_.setDrawOffer(id, seat, now)) {
        if (error != nullptr)
            *error = store_.errorMessage();
        return DailyActionResult::Error;
    }
    live.row.drawOfferBy = seat;
    live.row.drawOfferAt = now;
    return DailyActionResult::Ok;
}

DailyActionResult DailyManager::answerDraw(std::int64_t id,
                                           std::int64_t playerId,
                                           bool accept, std::int64_t now,
                                           std::string* error)
{
    auto it = live_.find(id);
    if (it == live_.end()) {
        if (error != nullptr)
            *error = "No such daily game";
        return DailyActionResult::NotFound;
    }
    if (expireIfDue(it, now)) {
        if (error != nullptr)
            *error = "The game ended on time";
        return DailyActionResult::TimedOut;
    }
    Live& live = it->second;
    const bool isWhite = live.row.whiteId.value_or(0) == playerId;
    const bool isBlack = live.row.blackId.value_or(0) == playerId;
    if (!isWhite && !isBlack) {
        if (error != nullptr)
            *error = "You are not playing this game";
        return DailyActionResult::NotSeat;
    }
    if (live.row.drawOfferBy == 0) {
        if (error != nullptr)
            *error = "No draw offer pending";
        return DailyActionResult::NoOffer;
    }
    if (live.row.drawOfferBy == (isWhite ? 1 : 2)) {
        if (error != nullptr)
            *error = "That is your own draw offer";
        return DailyActionResult::OwnOffer;
    }
    if (now - live.row.drawOfferAt >= DrawOfferTtlSeconds) {
        clearStaleOffer(live, now);
        if (error != nullptr)
            *error = "The draw offer expired";
        return DailyActionResult::Expired;
    }

    if (!accept) {
        if (!store_.clearDrawOffer(id)) {
            if (error != nullptr)
                *error = store_.errorMessage();
            return DailyActionResult::Error;
        }
        live.row.drawOfferBy = 0;
        live.row.drawOfferAt = 0;
        return DailyActionResult::Ok;
    }

    if (!store_.finish(id, int(chess::net::GameResult::Draw),
                       int(chess::net::GameOverReason::AgreedDraw))) {
        if (error != nullptr)
            *error = store_.errorMessage();
        return DailyActionResult::Error;
    }
    finishGame(it, chess::net::GameResult::Draw,
               chess::net::GameOverReason::AgreedDraw);
    return DailyActionResult::Ok;
}

std::optional<DailyGameView> DailyManager::stateOf(std::int64_t id,
                                                   std::int64_t playerId,
                                                   std::int64_t now)
{
    auto it = live_.find(id);
    if (it != live_.end()) {
        Live& live = it->second;
        clearStaleOffer(live, now);
        const bool isWhite = live.row.whiteId.value_or(0) == playerId;
        const bool isBlack = live.row.blackId.value_or(0) == playerId;
        if (!isWhite && !isBlack)
            return std::nullopt;
        DailyGameView view;
        view.row = live.row;
        view.yourColor = isWhite ? chess::Color::White : chess::Color::Black;
        view.yourTurn = live.row.blackId.has_value()
            && (live.board.sideToMove() == view.yourColor);
        return view;
    }
    auto row = store_.byId(id);
    if (!row.has_value())
        return std::nullopt;
    const bool isWhite = row->whiteId.value_or(0) == playerId;
    const bool isBlack = row->blackId.value_or(0) == playerId;
    if (!isWhite && !isBlack)
        return std::nullopt;
    DailyGameView view;
    view.row = *row;
    view.yourColor = isWhite ? chess::Color::White : chess::Color::Black;
    return view;
}

std::vector<DailyGameView> DailyManager::listFor(std::int64_t playerId,
                                                 std::int64_t now)
{
    std::vector<DailyGameView> views;
    for (auto& row : store_.listForPlayer(playerId)) {
        auto it = live_.find(row.id);
        if (it != live_.end())
            clearStaleOffer(it->second, now);
        const bool isWhite = row.whiteId.value_or(0) == playerId;
        const bool isBlack = row.blackId.value_or(0) == playerId;
        if (!isWhite && !isBlack)
            continue;
        DailyGameView view;
        view.row = it != live_.end() ? it->second.row : row;
        view.yourColor = isWhite ? chess::Color::White : chess::Color::Black;
        view.yourTurn = it != live_.end() && row.blackId.has_value()
            && (it->second.board.sideToMove() == view.yourColor);
        views.push_back(std::move(view));
    }
    return views;
}

int DailyManager::yourMoveCount(std::int64_t playerId) const
{
    int count = 0;
    for (const auto& [id, live] : live_) {
        (void)id;
        if (!live.row.blackId.has_value())
            continue;
        const bool isWhite = live.row.whiteId.value_or(0) == playerId;
        const bool isBlack = live.row.blackId.value_or(0) == playerId;
        if (!isWhite && !isBlack)
            continue;
        const auto turn = live.board.sideToMove();
        if ((isWhite && turn == chess::Color::White)
            || (isBlack && turn == chess::Color::Black))
            ++count;
    }
    return count;
}

void DailyManager::clearStaleOffer(Live& live, std::int64_t now)
{
    if (live.row.drawOfferBy == 0)
        return;
    if (now - live.row.drawOfferAt < DrawOfferTtlSeconds)
        return;
    if (!store_.clearDrawOffer(live.row.id))
        return;
    live.row.drawOfferBy = 0;
    live.row.drawOfferAt = 0;
}

int DailyManager::sweep(std::int64_t now,
                        std::vector<chess::db::DailyGame>* finishedOut)
{
    int finished = 0;
    for (auto it = live_.begin(); it != live_.end();) {
        auto current = it++;
        const std::int64_t id = current->first;
        if (!expireIfDue(current, now))
            continue;
        ++finished;
        if (finishedOut != nullptr) {
            if (auto row = store_.byId(id))
                finishedOut->push_back(*row);
        }
    }
    return finished;
}

bool DailyManager::expireIfDue(std::map<std::int64_t, Live>::iterator it,
                               std::int64_t now)
{
    Live& live = it->second;
    if (live.row.nextDeadline <= 0 || now < live.row.nextDeadline)
        return false;
    // Flag fall: the side to move loses on time, exactly like a live
    // clock. The board has not changed, so this is the only result the
    // stored chain can produce.
    const bool whiteToMove =
        live.board.sideToMove() == chess::Color::White;
    const auto result = whiteToMove ? chess::net::GameResult::BlackWins
                                    : chess::net::GameResult::WhiteWins;
    if (!store_.finish(live.row.id, int(result),
                       int(chess::net::GameOverReason::Timeout))) {
        // Retry next pass rather than rating a row still marked open
        // (a restart would otherwise flag and rate it a second time).
        LOG_WARN("Daily deadline finish failed: " + store_.errorMessage());
        return false;
    }
    finishGame(it, result, chess::net::GameOverReason::Timeout);
    return true;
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
