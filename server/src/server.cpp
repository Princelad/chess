#include "server.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include <SFML/Network/SocketSelector.hpp>
#include <SFML/Network/TcpListener.hpp>
#include <SFML/Network/TcpSocket.hpp>

#include <chess/chess960.h>
#include <chess/db/auth.h>
#include <chess/db/daily_store.h>
#include <chess/db/database.h>
#include <chess/db/game_store.h>
#include <chess/db/moderation_store.h>
#include <chess/db/player_store.h>
#include <chess/net/protocol.h>

#include "client.h"
#include "challenges.h"
#include "daily.h"
#include "fair_play.h"
#include "invites.h"
#include "log.h"
#include "match.h"
#include "matchmaker.h"
#include "send.h"
#include "spectate_select.h"
#include "swiss.h"
#include "tournament.h"

#include <map>

using namespace std::chrono_literals;

// Audit 3.2: 4096 could not hold a long game's resume payload (~450+ plies
// of SAN ≈ 4.6 KB) — reconnecting seats got "Packet too large" and lost
// the rated game. 16384 fits any realistic game; MUST stay in sync with
// client/src/connection.cpp's constant.
static constexpr std::size_t MaxPacketSize = 16384;
static constexpr int MaxBadMessages = 3;
static constexpr std::size_t MaxNameLength = 32;

// Canonicalizes the JoinMsg time-control payload for pairing and the
// archive row: anything unparsable ("5+a", no '+', oversized) is the
// unlimited game, valid forms rebuild as "base+increment" from the parsed
// numbers so the stored string always round-trips through parseTimeControl.
static std::string canonicalTimeControl(const std::string& tc)
{
    if (tc.size() > 16)
        return {};
    const auto parsed = chess::net::parseTimeControl(tc);
    if (parsed.unlimited)
        return {};
    return std::to_string(parsed.baseSeconds) + "+"
           + std::to_string(parsed.incrementSeconds);
}

using ClientVec = std::vector<std::unique_ptr<Client>>;
using MatchVec = std::vector<std::unique_ptr<Match>>;

// 19.2: the online connection holding an account right now, or nullptr.
static Client* onlineAccountClient(ClientVec& clients, std::int64_t accountId)
{
    for (const auto& other : clients)
        if (!other->isBot && other->playerId.has_value()
            && *other->playerId == accountId)
            return other.get();
    return nullptr;
}

// Tells every online accepted friend of `accountId` about a presence or
// request change (kind uses FriendNoticeMsg's 0/1/2/3 vocabulary).
static void notifyFriendsOfPresence(ClientVec& clients,
    chess::db::PlayerStore* players, std::int64_t accountId, int kind)
{
    if (players == nullptr)
        return;
    for (const auto& row : players->friendsOf(accountId)) {
        if (row.status != "accepted")
            continue;
        if (Client* target = onlineAccountClient(clients, row.playerId))
            sendTo(*target, chess::net::FriendNoticeMsg{kind});
    }
}

static ClientVec::iterator disconnectClient(
    ClientVec::iterator it, ClientVec& clients,
    sf::SocketSelector& selector, Matchmaker& matchmaker,
    ChallengeRegistry& challenges, InviteRegistry& invites,
    chess::db::PlayerStore* players)
{
    Client& client = **it;
    if (!client.isBot) {
        auto addr = client.socket->getRemoteAddress();
        LOG_INFO("Client disconnected: " + (addr.has_value() ? addr->toString() : "unknown"));
        selector.remove(*client.socket);
    } else {
        LOG_INFO("Bot disconnected: " + client.name);
    }
    if (client.state == ClientState::Queued)
        matchmaker.remove(client);
    else if (client.state == ClientState::InMatch
             || client.state == ClientState::GameOver)
        client.match->handleDisconnect(client);
    // A dropped watcher (12.4) just leaves the stands; the relay on the
    // next move carries the shrunk count to everyone else.
    if (client.spectating)
        client.spectating->removeSpectator(client);
    // A dropped challenge dies with its creator (18.1); a dropped invite
    // dies with its sender (19.4, accept re-validates regardless).
    challenges.removeFor(client);
    invites.removeFor(client);
    // 19.2: the account is offline only when no other connection still
    // holds it — a mere reconnect must not flicker the friend list.
    if (client.playerId.has_value()) {
        const bool stillOnline = std::any_of(clients.begin(), clients.end(),
            [&client](const auto& other) {
                return other.get() != &client && other->playerId.has_value()
                    && *other->playerId == *client.playerId;
            });
        if (!stillOnline)
            notifyFriendsOfPresence(
                clients, players, *client.playerId, 3);
    }
    return clients.erase(it);
}

// Direct invites (19.4): the first live connection carrying this display
// name. Unlike onlineAccountClient this works for guest inviters too; bots
// never hold an invite.
static Client* onlineClientByName(ClientVec& clients, const std::string& name)
{
    for (const auto& other : clients)
        if (!other->isBot
            && chess::server::spectateNameEquals(other->name, name))
            return other.get();
    return nullptr;
}

// Guest display-name resolution shared by the seat-acquisition payloads
// (JoinMsg, TournamentJoinMsg, challenge create/accept): accounts keep the
// login name, guests get the JoinMsg validation. Sends the refusal itself.
static bool resolveGuestName(Client& client, chess::db::PlayerStore* players,
                             const std::string& name)
{
    if (client.playerId.has_value())
        return true;
    if (name.empty()) {
        sendTo(client, chess::net::ErrorMsg{"Name required"});
        return false;
    }
    if (name.size() > MaxNameLength) {
        sendTo(client, chess::net::ErrorMsg{"Name too long"});
        return false;
    }
    if (!chess::db::validAccountName(name)) {
        sendTo(client, chess::net::ErrorMsg{
            "Name contains invalid characters"});
        return false;
    }
    if (players != nullptr) {
        auto account = players->byName(name);
        if (account.has_value()) {
            sendTo(client, chess::net::ErrorMsg{
                "Name '" + account->name + "' belongs to an account - "
                "log in with its password or pick another name"});
            return false;
        }
    }
    client.name = name;
    return true;
}

// 19.2: answers FriendListRequestMsg and every successful mutation with the
// caller's fresh list, online rows first (the client never sorts).
static void sendFriendList(Client& client, ClientVec& clients,
                           chess::db::PlayerStore* players)
{
    if (players == nullptr || client.isBot || !client.playerId.has_value()) {
        sendTo(client, chess::net::ErrorMsg{"Friends need an account"});
        return;
    }
    chess::net::FriendListMsg list;
    for (const auto& row : players->friendsOf(*client.playerId)) {
        if (list.friends.size()
            >= static_cast<std::size_t>(chess::net::MaxFriendEntries))
            break;
        chess::net::FriendEntryMsg entry;
        entry.name = row.name;
        entry.rating = row.rating;
        entry.online = onlineAccountClient(clients, row.playerId) != nullptr;
        entry.status = row.status == "accepted" ? 0 : (row.incoming ? 1 : 2);
        list.friends.push_back(std::move(entry));
    }
    std::stable_sort(list.friends.begin(), list.friends.end(),
        [](const auto& a, const auto& b) { return a.online && !b.online; });
    sendTo(client, list);
}

enum class FriendVerb { Request, Accept, Decline, Remove };

static void handleFriendVerb(Client& client, ClientVec& clients,
    chess::db::PlayerStore* players, FriendVerb verb,
    const std::string& name)
{
    if (players == nullptr || client.isBot || !client.playerId.has_value()) {
        sendTo(client, chess::net::ErrorMsg{"Friends need an account"});
        return;
    }
    auto target = players->byName(name);
    if (!target.has_value()) {
        sendTo(client, chess::net::ErrorMsg{
            "No account named '" + name + "'"});
        return;
    }
    if (target->id == *client.playerId) {
        sendTo(client, chess::net::ErrorMsg{"You can't friend yourself"});
        return;
    }

    // Notice to the OTHER account after a successful mutation; -1 means the
    // verb is silent (decline/remove).
    int notice = -1;
    switch (verb) {
        case FriendVerb::Request: {
            const auto result =
                players->requestFriend(*client.playerId, target->id);
            switch (result) {
                case chess::db::FriendResult::Ok:
                    notice = 0;
                    break;
                case chess::db::FriendResult::AutoAccepted:
                    notice = 1;
                    break;
                case chess::db::FriendResult::AlreadyFriends:
                    sendTo(client, chess::net::ErrorMsg{
                        "Already friends with '" + target->name + "'"});
                    return;
                case chess::db::FriendResult::AlreadyRequested:
                    sendTo(client, chess::net::ErrorMsg{
                        "Friend request already sent to '"
                        + target->name + "'"});
                    return;
                case chess::db::FriendResult::NotFound:
                    sendTo(client, chess::net::ErrorMsg{
                        "No account named '" + target->name + "'"});
                    return;
                case chess::db::FriendResult::Invalid:
                    sendTo(client, chess::net::ErrorMsg{
                        "You can't friend yourself"});
                    return;
                case chess::db::FriendResult::Error:
                    sendTo(client, chess::net::ErrorMsg{
                        players->errorMessage()});
                    return;
            }
            break;
        }
        case FriendVerb::Accept:
            if (!players->acceptFriend(*client.playerId, target->id)) {
                sendTo(client, chess::net::ErrorMsg{
                    "No friend request from '" + target->name + "'"});
                return;
            }
            notice = 1;
            break;
        case FriendVerb::Decline:
            if (!players->declineFriend(*client.playerId, target->id)) {
                sendTo(client, chess::net::ErrorMsg{
                    "No friend request from '" + target->name + "'"});
                return;
            }
            break;
        case FriendVerb::Remove:
            if (!players->removeFriend(*client.playerId, target->id)) {
                sendTo(client, chess::net::ErrorMsg{
                    "No friendship with '" + target->name + "'"});
                return;
            }
            break;
    }

    sendFriendList(client, clients, players);
    if (notice >= 0) {
        if (Client* other = onlineAccountClient(clients, target->id))
            sendTo(*other, chess::net::FriendNoticeMsg{notice});
    }
}

// GameResult name for logs (chess::net's own strings live in its
// anonymous namespace).
static const char* gameResultName(chess::net::GameResult result)
{
    switch (result) {
        case chess::net::GameResult::WhiteWins: return "white wins";
        case chess::net::GameResult::BlackWins: return "black wins";
        case chess::net::GameResult::Draw:      return "draw";
        case chess::net::GameResult::Resignation: return "resignation";
        case chess::net::GameResult::Abort:     return "abort";
        default:                                return "unknown";
    }
}

// The connection owning this arena entrant row, or nullptr when the row
// is orphaned (its connection dropped, moved arenas, or cleared itself).
static Client* findArenaClient(ClientVec& clients, const std::string& arenaKey,
                               std::int64_t entrantId)
{
    for (auto& c : clients)
        if (c->arenaKey == arenaKey && c->arenaEntrantId == entrantId)
            return c.get();
    return nullptr;
}

// Arena pairing eligibility for a member's connection: idle-in-lobby
// (Connected) or on a finished game's game-over screen — the retention
// shell detaches right before the row is re-seated. Anything mid-life
// (queued... can't coexist with membership; live/notice states) waits.
// A spectator is never idle (audit 1.10): their watch binding must not
// survive a seating — two concurrent move streams would interleave.
static bool isArenaIdle(const Client& client)
{
    if (client.spectating)
        return false;
    if (client.state == ClientState::Connected)
        return true;
    return client.state == ClientState::GameOver && client.match != nullptr
        && !client.match->isActive();
}

// Audit 1.10: acquiring a seat (queue join, arena join, resume) while
// still bound to the stands of another match would deliver two
// concurrent ServerMoveMsg/GameOverMsg streams to one connection. Any
// seat acquisition unbinds the watch first — the exact discipline the
// SpectateStop verb applies.
static void unbindSpectator(Client& client)
{
    if (client.spectating) {
        client.spectating->removeSpectator(client);
        client.spectating = nullptr;
    }
}

// A pairing may re-seat a client whose match still sits in retention
// (their game-over screen). Detach its seats first — the exact discipline
// the 11.7 rematch hook applies before startMatch.
static void detachFinishedMatchFor(Client& client)
{
    if (client.match != nullptr && !client.match->isActive())
        client.match->detachAllSeats();
}

namespace chess::server {

// ── Auth (phase 10.2) ───────────────────────────────────────────────────────

static void sendProfileTo(Client& client, const chess::db::Player& player,
                          chess::server::DailyManager* daily = nullptr)
{
    chess::net::ProfileMsg msg{
        player.name, player.rating, player.ratingDeviation, false};
    if (daily != nullptr && client.playerId.has_value())
        msg.dailyYourMove = daily->yourMoveCount(*client.playerId);
    sendTo(client, msg);
}

// ── Daily games (22.3) ──────────────────────────────────────────────────────

static chess::net::DailyGameRowMsg dailyRowOf(const DailyGameView& view)
{
    chess::net::DailyGameRowMsg row;
    row.id = view.row.id;
    row.whiteName = view.row.whiteName;
    row.blackName = view.row.blackName;
    row.variant = view.row.variant;
    row.daysPerMove = view.row.daysPerMove;
    row.yourColor = static_cast<int>(view.yourColor);
    row.finished = view.row.finished;
    row.result = view.row.result;
    row.reason = view.row.reason;
    row.yourTurn = view.yourTurn;
    row.drawOfferBy = view.row.drawOfferBy;
    row.nextDeadline = view.row.nextDeadline;
    row.lastMoveAt = view.row.lastMoveAt;
    return row;
}

static chess::net::DailyStateMsg dailyStateOf(const DailyGameView& view)
{
    chess::net::DailyStateMsg msg;
    msg.row = dailyRowOf(view);
    msg.startFen = view.row.startFen;
    msg.sanMoves = view.row.sanMoves;
    msg.rated = view.row.rated;
    msg.createdAt = view.row.createdAt;
    return msg;
}

// Accounts only; a missing daily store answers like a missing archive.
static bool dailyGuard(Client& client, chess::server::DailyManager* daily)
{
    if (!client.playerId.has_value()) {
        sendTo(client, chess::net::ErrorMsg{"Daily games need an account"});
        return false;
    }
    if (daily == nullptr) {
        sendTo(client, chess::net::ErrorMsg{"This server has no daily games"});
        return false;
    }
    return true;
}

// Tells the other seat about a change (kind 0 joined, 1 moved, 2 finished,
// 3 draw offered, 4 draw declined) when that account is online.
static void notifyDaily(ClientVec& clients, const chess::db::DailyGame& row,
                        std::int64_t actorId, int kind)
{
    std::int64_t other = 0;
    if (row.whiteId.has_value() && *row.whiteId == actorId)
        other = row.blackId.value_or(0);
    else
        other = row.whiteId.value_or(0);
    if (other <= 0)
        return;
    if (Client* target = onlineAccountClient(clients, other))
        sendTo(*target, chess::net::DailyNoticeMsg{row.id, kind});
}

// Tells both seats about a server-driven finish (deadline sweep) when online.
static void notifyDailyBoth(ClientVec& clients,
                            const chess::db::DailyGame& row, int kind)
{
    const std::int64_t ids[2] = {row.whiteId.value_or(0),
                                 row.blackId.value_or(0)};
    for (const std::int64_t id : ids) {
        if (id <= 0)
            continue;
        if (Client* target = onlineAccountClient(clients, id))
            sendTo(*target, chess::net::DailyNoticeMsg{row.id, kind});
    }
}

// Keeps the "your move" badge on online clients in sync after a daily
// state change (offline accounts get the fresh count at login).
static void refreshDailyProfiles(ClientVec& clients,
                                 chess::db::PlayerStore* players,
                                 chess::server::DailyManager* daily,
                                 const chess::db::DailyGame& row)
{
    if (players == nullptr || daily == nullptr)
        return;
    const std::int64_t ids[2] = {row.whiteId.value_or(0),
                                 row.blackId.value_or(0)};
    for (const std::int64_t id : ids) {
        if (id <= 0)
            continue;
        Client* target = onlineAccountClient(clients, id);
        if (target == nullptr)
            continue;
        if (auto player = players->byId(id))
            sendProfileTo(*target, *player, daily);
    }
}

// Answers a daily action that found the deadline already lapsed: the actor
// gets the fresh finished state and the other seat a finished notice.
static void sendDailyTimeout(Client& client, ClientVec& clients,
                             chess::db::PlayerStore* players,
                             chess::server::DailyManager* daily,
                             std::int64_t id, std::int64_t now)
{
    if (auto view = daily->stateOf(id, *client.playerId, now)) {
        sendTo(client, dailyStateOf(*view));
        notifyDaily(clients, view->row, *client.playerId, 2);
        refreshDailyProfiles(clients, players, daily, view->row);
    }
}

// ── Token resume (11.2) ─────────────────────────────────────────────────────

// Full resync for a rejoining seat: everything Replay needs to rebuild —
// seat identity, final board via the SAN chain, fresh clock figures —
// sampled at a single timestamp.
static void sendResumeState(Client& rejoiner, const Match& match,
                            chess::Color myColor, std::int64_t nowMs)
{
    const auto mine = match.seat(myColor);
    const auto other = match.seat(
        myColor == chess::Color::White ? chess::Color::Black : chess::Color::White);
    chess::net::ResumeStateMsg msg;
    msg.color = myColor;
    msg.opponent = other.name;
    msg.rating = other.rating;
    msg.deviation = other.deviation;
    // 20.5/20.3: rule-changing variants (and unrated events) must not
    // reappear as rated after a resume.
    msg.rated = mine.playerId.has_value() && other.playerId.has_value()
        && chess::variantIsRated(match.variant());
    msg.timeControl = match.timeControl();
    msg.fen = match.currentFen();
    msg.sans = match.sanHistory();
    auto clocks = match.clockSnapshotMs(nowMs);
    msg.whiteRemainingMs = clocks.first;
    msg.blackRemainingMs = clocks.second;
    sendTo(rejoiner, msg);
}

// Refreshes the rejoiner's account profile from storage: rated results may
// have landed while the seat was away, and the client caches the old figure.
static void sendFreshProfile(Client& rejoiner, const Match& match,
                             chess::Color seatColor, chess::db::PlayerStore* players,
                             chess::server::DailyManager* daily)
{
    const auto seat = match.seat(seatColor);
    if (players == nullptr || !seat.playerId.has_value()) return;
    auto row = players->byId(*seat.playerId);
    if (row.has_value())
        sendProfileTo(rejoiner, *row, daily);
}

// The SpectateStateMsg for one match (12.4) — Match owns the snapshot so
// the takeback path re-sends it identically.
static chess::net::SpectateStateMsg spectateSnapshotOf(const Match& match)
{
    return match.spectateSnapshot();
}

// Binds a connection as a live-game watcher (12.4): the non-empty name
// picks the match whose seat carries it (either side); the empty name is
// 18.4's TV channel — the highest combined-rated live game. Only idle
// (Connected) connections may spectate; seated/queued ones have their own
// game to mind.
static void handleSpectate(Client& client, const chess::net::SpectateMsg& msg,
                           const MatchVec& matches)
{
    if (client.state != ClientState::Connected) {
        sendTo(client, chess::net::ErrorMsg{
            "You have a game of your own - spectate afterwards"});
        return;
    }

    // Audit 3.6: the spectate target used to be echoed verbatim into the
    // error string and the log — a control-byte payload gets the same
    // charset gate the join verbs apply (generic message, nothing echoed).
    if (!msg.name.empty() && !chess::db::validAccountName(msg.name)) {
        sendTo(client, chess::net::ErrorMsg{"No games in progress"});
        return;
    }

    // Switching games? Release the current watch first so membership and
    // the count stay consistent either way the lookup below lands.
    if (client.spectating) {
        client.spectating->removeSpectator(client);
        client.spectating = nullptr;
    }

    Match* target = chess::server::selectSpectateTarget(matches, msg.name);

    if (target == nullptr) {
        sendTo(client, chess::net::ErrorMsg{
            msg.name.empty() ? "No games in progress"
                             : "No game in progress for '" + msg.name + "'"});
        return;
    }
    if (!target->addSpectator(client)) {
        sendTo(client, chess::net::ErrorMsg{
            "That game's stands are full"});
        return;
    }

    client.spectating = target;
    auto snapshot = spectateSnapshotOf(*target);
    sendTo(client, snapshot);
    LOG_INFO("Spectate: " + client.name + " -> " + snapshot.whiteName
             + " vs " + snapshot.blackName + " (watchers="
             + std::to_string(target->spectatorCount()) + ")");
}

// Routes ResumeMsg{token} into the match that owns that seat token.
static void handleResume(Client& newcomer, const chess::net::ResumeMsg& msg,
                         MatchVec& matches, chess::db::PlayerStore* players,
                         chess::server::DailyManager* daily)
{
    for (auto& match : matches) {
        chess::Color rebound = chess::Color::White;
        auto outcome = match->resume(msg.token, newcomer, rebound);
        if (outcome == Match::ResumeOutcome::NoSeat)
            continue; // tokens are unique per seat; keep searching
        if (outcome == Match::ResumeOutcome::AlreadyConnected) {
            sendTo(newcomer, chess::net::ErrorMsg{"That seat is already connected"});
            return;
        }

        // Audit 1.10: taking the seat unbinds the stands (a resumed
        // connection must not also be bound as a watcher of another
        // match — two move streams on one link).
        unbindSpectator(newcomer);

        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        sendResumeState(newcomer, *match, rebound, nowMs);
        sendFreshProfile(newcomer, *match, rebound, players, daily);

        if (outcome == Match::ResumeOutcome::ReboundOver) {
            // The game ended while the seat was away: replay the outcome so
            // the client still lands on its result screen.
            auto over = match->lastGameOver();
            if (over)
                sendTo(newcomer, *over);
        } else {
            // Live game: seated again for the message routing.
            newcomer.state = ClientState::InMatch;
            newcomer.match = match.get();
        }
        return;
    }
    sendTo(newcomer, chess::net::ErrorMsg{"No game to resume - session expired"});
}

static void handleLogin(Client& client, const chess::net::LoginMsg& login,
                        chess::db::PlayerStore* players,
                        chess::server::DailyManager* daily,
                        chess::db::ModerationStore* moderation)
{
    if (players == nullptr) {
        sendTo(client, chess::net::ErrorMsg{"This server has no account support"});
        return;
    }
    if (login.name.empty()) {
        sendTo(client, chess::net::ErrorMsg{"Name required"});
        return;
    }
    if (login.name.size() > MaxNameLength) {
        sendTo(client, chess::net::ErrorMsg{"Name too long"});
        return;
    }

    // Login throttle (R2): consecutive failures on a connection back off
    // exponentially (1 s doubling, 60 s cap) so password guessing by byte
    // count is slowed to a crawl. The lock only delays new attempts — no
    // error carries the account's existence.
    const auto now = std::chrono::steady_clock::now();
    if (now < client.loginLockedUntil) {
        const auto wait = std::chrono::duration_cast<std::chrono::seconds>(
            client.loginLockedUntil - now).count() + 1;
        sendTo(client, chess::net::ErrorMsg{
            "Too many failed logins - try again in "
            + std::to_string(wait) + " seconds"});
        return;
    }

    auto failLogin = [&client](const std::string& why) {
        ++client.failedLogins;
        // A single failure never locks: one typo followed by the correct
        // password must stay instant. The backoff arms from the second
        // consecutive failure (1 s doubling, 60 s cap).
        if (client.failedLogins >= 2) {
            // Clamp the exponent before shifting: the failure count is
            // unbounded, so the raw shift would run past int width (UB) on a
            // spammed connection — six steps of doubling (64 s) already hit
            // the 60 s cap, so nothing past six can be distinguishing anyway.
            const int exponent = std::min(client.failedLogins - 2, 6);
            const auto stepMs = std::min<std::int64_t>(
                std::int64_t(1000) << exponent, 60000);
            client.loginLockedUntil = std::chrono::steady_clock::now()
                + std::chrono::milliseconds(stepMs);
        }
        sendTo(client, chess::net::ErrorMsg{why});
    };

    auto existing = players->byName(login.name);
    if (existing.has_value()) {
        if (login.password.empty()) {
            sendTo(client, chess::net::ErrorMsg{
                "Account '" + existing->name + "' is password protected - "
                "enter the password to log in, or pick another name for guest play"});
            return;
        }
        if (!players->authenticate(login.name, login.password)) {
            failLogin("Wrong password for account '" + existing->name + "'");
            return;
        }
        // 23.5: an active ban refuses login after the password check (so a
        // banned status is never an oracle for unauthenticated probes) and
        // is not counted as a failed login.
        if (moderation != nullptr
            && moderation->isBanned(existing->id, chess::db::nowSeconds())) {
            sendTo(client, chess::net::ErrorMsg{
                "Account '" + existing->name + "' is banned"});
            return;
        }
        client.playerId = existing->id;
        client.name = existing->name;
        client.failedLogins = 0;
        client.loginLockedUntil = {};
        // Glicko-2 idle periods grow RD since the last rated game; the
        // profile is sent from the freshly grown row.
        auto fresh = players->applyIdleGrowth(existing->id, chess::db::nowSeconds());
        if (fresh.has_value())
            existing = *fresh;
        sendProfileTo(client, *existing, daily);
        LOG_INFO("Client logged in: " + existing->name);
        return;
    }

    // Unknown name + password = transparent account registration.
    if (login.password.empty()) {
        sendTo(client, chess::net::ErrorMsg{
            "Enter a password to create an account with this name, "
            "or leave it empty to play as an unrated guest"});
        return;
    }
    auto created = players->registerPlayer(login.name, login.password);
    if (!created.has_value()) {
        failLogin(players->errorMessage());
        return;
    }
    client.playerId = created->id;
    client.name = created->name;
    sendProfileTo(client, *created, daily);
    LOG_INFO("Client registered: " + created->name);
}

// Archive rows → wire entries. The rated flag means "both participants
// registered AND the rules variant feeds the rating tables" (20.5): a KOTH
// game between two accounts is archived as casual, like the welcome said.
static bool archiveIsRated(const chess::db::Game& game)
{
    return game.whiteId.has_value() && game.blackId.has_value()
        && chess::variantIsRated(chess::variantFromTag(game.variant)
                                     .value_or(chess::Variant::Standard));
}
static std::vector<chess::net::ArchiveEntryMsg> toArchiveEntries(
    const std::vector<chess::db::Game>& games)
{
    std::vector<chess::net::ArchiveEntryMsg> entries;
    entries.reserve(games.size());
    for (const auto& game : games) {
        chess::net::ArchiveEntryMsg entry;
        entry.id = game.id;
        entry.whiteName = game.whiteName;
        entry.blackName = game.blackName;
        entry.result = game.result;
        entry.playedAt = game.playedAt;
        entry.rated = archiveIsRated(game);
        entries.push_back(std::move(entry));
    }
    return entries;
}

// 19.3: answers PlayerProfileRequestMsg. Read-only and answerable in any
// connection state; a missing database or account is an error, never an
// empty profile. Friendship status is from the viewer's perspective.
static void sendPlayerProfile(Client& client, ClientVec& clients,
    chess::db::PlayerStore* players, chess::db::GameStore* games,
    const std::string& name)
{
    if (players == nullptr) {
        sendTo(client, chess::net::ErrorMsg{"This server has no profiles"});
        return;
    }
    if (name.empty() || name.size() > MaxNameLength) {
        sendTo(client, chess::net::ErrorMsg{"Name required"});
        return;
    }
    auto target = players->byName(name);
    if (!target.has_value()) {
        // 19.3 guest-shaped profiles: an account always wins the name, so
        // this branch is only reached when no account exists. A guest has
        // no rating rows and no joined date; the archive is the only
        // source of their games.
        std::vector<chess::db::Game> guestGames;
        if (games != nullptr)
            guestGames = games->latestForName(
                name, chess::net::MaxProfileGames);
        if (guestGames.empty()) {
            sendTo(client, chess::net::ErrorMsg{
                "No account named '" + name + "'"});
            return;
        }
        chess::net::PlayerProfileMsg out;
        // Show the stored spelling of the name, not the request's casing.
        const auto& newest = guestGames.front();
        const auto sameName = [&](const std::string& other) {
            if (other.size() != name.size())
                return false;
            for (std::size_t i = 0; i < name.size(); ++i)
                if (std::tolower(static_cast<unsigned char>(other[i]))
                    != std::tolower(static_cast<unsigned char>(name[i])))
                    return false;
            return true;
        };
        out.name = sameName(newest.whiteName) ? newest.whiteName
                                              : newest.blackName;
        out.isGuest = true;
        out.recentGames = toArchiveEntries(guestGames);
        sendTo(client, out);
        return;
    }

    chess::net::PlayerProfileMsg out;
    out.name = target->name;
    out.online = onlineAccountClient(clients, target->id) != nullptr;
    out.joinedAt = target->createdAt;
    out.rating = target->rating;
    out.deviation = target->ratingDeviation;
    out.wins = target->wins;
    out.losses = target->losses;
    out.draws = target->draws;
    if (client.playerId.has_value()) {
        for (const auto& row : players->friendsOf(*client.playerId)) {
            if (row.playerId != target->id)
                continue;
            out.friendStatus = row.status == "accepted"
                ? 1 : (row.incoming ? 2 : 3);
            break;
        }
    }
    for (const auto& row : players->classRatingsFor(target->id)) {
        if (out.classes.size()
            >= static_cast<std::size_t>(chess::net::MaxProfileClasses))
            break;
        chess::net::ProfileClassRowMsg entry{
            row.ratingClass, row.rating, row.ratingDeviation,
            row.wins, row.losses, row.draws, {}};
        entry.history = players->ratingHistory(
            target->id, row.ratingClass, chess::net::MaxProfileHistory);
        out.classes.push_back(std::move(entry));
    }
    if (games != nullptr)
        out.recentGames = toArchiveEntries(
            games->latestForPlayer(target->id, chess::net::MaxProfileGames));
    sendTo(client, out);
}

// Leaderboard rows → wire entries (10.4): name, rating and the rated-game
// counters; rank is the entry's position in the list.
static std::vector<chess::net::LeaderboardEntryMsg> toLeaderboardEntries(
    const std::vector<chess::db::Player>& players)
{
    std::vector<chess::net::LeaderboardEntryMsg> entries;
    entries.reserve(players.size());
    for (const auto& player : players) {
        chess::net::LeaderboardEntryMsg entry;
        entry.name = player.name;
        entry.rating = player.rating;
        entry.deviation = player.ratingDeviation;
        entry.wins = player.wins;
        entry.losses = player.losses;
        entry.draws = player.draws;
        entries.push_back(std::move(entry));
    }
    return entries;
}

unsigned short runServer(const ServerConfig& config, std::atomic<bool>& shutdownFlag,
                         std::atomic<unsigned short>* boundPortOut){
    auto ipOpt = sf::IpAddress::fromString(config.host);
    if (!ipOpt.has_value()) {
        LOG_ERROR("Invalid address: " + config.host);
        return 0;
    }

    sf::TcpListener listener;
    auto status = listener.listen(config.port, *ipOpt);
    if (status != sf::Socket::Status::Done) {
        LOG_ERROR("Failed to bind listener on " + config.host + ":" + std::to_string(config.port));
        return 0;
    }
    unsigned short boundPort = listener.getLocalPort();
    // The port hand-off is cross-thread (the e2e harness polls it while this
    // loop runs), so the out-param is atomic.
    if (boundPortOut) boundPortOut->store(boundPort, std::memory_order_release);
    LOG_INFO("Listening on " + config.host + ":" + std::to_string(boundPort));

    // Persistent storage (phase 10.1). A hard failure is preferable to a
    // silently unrated server when the operator asked for a database.
    chess::db::Database database;
    std::optional<chess::db::PlayerStore> playerStoreOpt;
    std::optional<chess::db::GameStore> gameStoreOpt;
    std::optional<chess::db::DailyStore> dailyStoreOpt;
    std::optional<chess::server::DailyManager> dailyManagerOpt;
    std::optional<chess::db::ModerationStore> moderationStoreOpt;
    if (!config.dbPath.empty()) {
        if (!database.open(config.dbPath)) {
            LOG_ERROR("Failed to open database " + config.dbPath + ": "
                + database.errorMessage());
            return 0;
        }
        playerStoreOpt.emplace(database);
        gameStoreOpt.emplace(database);
        // 21.1: fill the opening-explorer index from archive rows that
        // predate it (idempotent — already-indexed games are skipped).
        const int indexed = gameStoreOpt->backfillMoveIndex();
        if (indexed > 0)
            LOG_INFO("Opening explorer indexed " + std::to_string(indexed)
                + " archived games");
        // 22.1: daily games survive restarts, so every open row is replayed
        // through the rules engine before the loop starts.
        dailyStoreOpt.emplace(database);
        dailyManagerOpt.emplace(*dailyStoreOpt, &*playerStoreOpt);
        moderationStoreOpt.emplace(database);
        const int resumed = dailyManagerOpt->load();
        if (resumed > 0)
            LOG_INFO("Resumed " + std::to_string(resumed) + " daily games");
        LOG_INFO("Database opened: " + config.dbPath);
    } else {
        // Silent degradation is the worst failure mode: every persistence
        // feature answers "not available" with no clue why.
        LOG_WARN("No --db given: accounts, ratings, archive and leaderboard are disabled");
    }
    chess::db::PlayerStore* players =
        playerStoreOpt.has_value() ? &*playerStoreOpt : nullptr;
    chess::db::GameStore* games =
        gameStoreOpt.has_value() ? &*gameStoreOpt : nullptr;
    chess::server::DailyManager* daily =
        dailyManagerOpt.has_value() ? &*dailyManagerOpt : nullptr;
    chess::db::ModerationStore* moderation =
        moderationStoreOpt.has_value() ? &*moderationStoreOpt : nullptr;

    ClientVec clients;
    MatchVec matches;
    Matchmaker matchmaker;
    // Private challenges (18.1): one live "play a friend" code per
    // connection, swept by the pass below.
    ChallengeRegistry challenges;
    // Direct invites (19.4): one live invite per inviter, 60 s lifetime.
    InviteRegistry invites;
    std::size_t botNameCounter = 0;

    // Arenas (12.3): one running tournament per (timeControl, variant)
    // pair, keyed "tc|variant" — the same key Match carries on its games.
    // An Ended arena stays in the map to keep serving its final table
    // until the last member leaves; a fresh join reopens it.
    std::map<std::string, Tournament> arenas;

    // Swiss (18.3): one event per (timeControl, variant, rounds) triple,
    // keyed "swiss|tc|variant|rounds" so the shared connection slot
    // (arenaKey/arenaEntrantId) can identify the membership and Match's
    // game-over hook can tell the two formats apart by key.
    std::map<std::string, SwissTournament> swissEvents;

    // One personalized standings copy for `recipient` (only their own row
    // carries the self flag). Also the arena's phase driver: when every
    // member played the full quota mid-broadcast, the phase flips to
    // Ended and this broadcast IS the final table.
    auto sendArenaSnapshot = [&](Tournament& arena, Client& recipient) {
        // Final-table driver: the moment the last quota lands (mid-
        // broadcast), the phase flips to Ended and this snapshot IS the
        // final table — no member is pairable any more, so the lobby
        // would otherwise run open forever.
        if (arena.phase() == ArenaPhase::Open && arena.everyoneFinished())
            arena.endArena();
        auto rows = arena.entrants();
        std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
            const int pa = arenaPoints(a);
            const int pb = arenaPoints(b);
            if (pa != pb) return pa > pb;
            return a.name < b.name;
        });
        chess::net::TournamentStateMsg state;
        state.phase = arena.phase() == ArenaPhase::Ended ? 1 : 0;
        state.roundsTarget = arena.roundsTarget();
        for (const auto& row : rows) {
            chess::net::TournamentRowMsg wire;
            wire.name = row.name;
            wire.points = arenaPoints(row);
            wire.wins = row.wins;
            wire.losses = row.losses;
            wire.draws = row.draws;
            wire.self = row.id == recipient.arenaEntrantId
                && recipient.arenaKey == arena.key();
            wire.playing = row.inGame;
            state.rows.push_back(std::move(wire));
        }
        sendTo(recipient, state);
    };

    // Fresh standings for every live member of the arena (joins, leaves,
    // finished games). Empty arenas have nobody left: the loop skips
    // through, and the pass sweep erases the shell afterwards.
    auto broadcastArena = [&](Tournament& arena) {
        for (auto& c : clients)
            if (c->arenaKey == arena.key())
                sendArenaSnapshot(arena, *c);
    };

    // Swiss standings (18.3): the same personalized snapshot shape, with
    // mode = 1 and half-point scores (the client halves them for display).
    auto sendSwissSnapshot = [&](SwissTournament& event, Client& recipient) {
        auto rows = event.entrants();
        std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
            const int pa = swissPoints(a);
            const int pb = swissPoints(b);
            if (pa != pb) return pa > pb;
            if (a.wins != b.wins) return a.wins > b.wins;
            return a.name < b.name;
        });
        chess::net::TournamentStateMsg state;
        state.phase = event.phase() == SwissPhase::Finished ? 1 : 0;
        state.roundsTarget = event.rounds();
        state.mode = 1;
        state.round = event.round();
        for (const auto& row : rows) {
            chess::net::TournamentRowMsg wire;
            wire.name = row.name;
            wire.points = swissPoints(row);
            wire.wins = row.wins;
            wire.losses = row.losses;
            wire.draws = row.draws;
            wire.self = row.id == recipient.arenaEntrantId
                && recipient.arenaKey == event.key();
            wire.playing = row.inGame;
            state.rows.push_back(std::move(wire));
        }
        sendTo(recipient, state);
    };

    auto broadcastSwiss = [&](SwissTournament& event) {
        for (auto& c : clients)
            if (c->arenaKey == event.key())
                sendSwissSnapshot(event, *c);
    };

    // Drops this connection's membership from whichever format owns its
    // tournament slot (arena or Swiss), broadcasting the shrunk table.
    auto leaveMembership = [&](Client& c) {
        if (c.arenaKey.empty() || c.arenaEntrantId == 0) return;
        if (c.arenaKey.rfind("swiss|", 0) == 0) {
            auto it = swissEvents.find(c.arenaKey);
            if (it != swissEvents.end() && it->second.leave(c.arenaEntrantId))
                broadcastSwiss(it->second);
        } else {
            auto it = arenas.find(c.arenaKey);
            if (it != arenas.end() && it->second.leave(c.arenaEntrantId))
                broadcastArena(it->second);
        }
        c.arenaKey.clear();
        c.arenaEntrantId = 0;
    };

    // Rated update on game over (phase 10.2): both participants must be
    // registered; guests and bots keep unrated games. Runs after the
    // GameOverMsg broadcast to present seats, while seats are still attached.
    auto onGameOver = [&](const Match& match, chess::net::GameResult result,
                          chess::net::GameOverReason reason) {
        // Seat snapshots (11.2), not live connections: a departed player
        // still owns their half of the record and the rated update.
        const auto white = match.seat(chess::Color::White);
        const auto black = match.seat(chess::Color::Black);

        // Archive (10.3): any game with at least one accepted move is
        // persisted — rated or not, guests get no players-row linkage.
        if (games != nullptr && !match.sanHistory().empty()) {
            chess::db::Game row;
            row.whiteId = white.playerId;
            row.blackId = black.playerId;
            row.whiteName = white.name;
            row.blackName = black.name;
            row.result = static_cast<int>(result);
            row.reason = static_cast<int>(reason);
            row.timeControl = match.timeControl();
            row.startFen = match.startFen();  // empty = standard start (12.1)
            row.variant = std::string(chess::variantTag(match.variant()));
            std::string sanJoined;
            for (const auto& san : match.sanHistory()) {
                if (!sanJoined.empty()) sanJoined += ' ';
                sanJoined += san;
            }
            row.sanMoves = std::move(sanJoined);
            row.playedAt = std::time(nullptr);
            // 23.5: heuristic flag stored on the archive row; never bans.
            row.flagged = chess::server::fairplay::evaluate(
                match.startFen(), match.variant(), match.sanHistory(),
                match.moveTimesMs());
            if (!games->insert(row).has_value())
                LOG_WARN("Failed to archive game: " + games->errorMessage());
            else
                LOG_INFO("Game archived (plies=" + std::to_string(match.sanHistory().size()) + ")");
        }

        // Arena scoring (12.3): a tournament game never rates — the lobby
        // standings absorb it instead. Rows are found by seat name; a seat
        // that already left (their connection dropped, row reaped) simply
        // makes no row, so the survivor still gets their point.
        if (match.isArena()) {
            // Swiss (18.3) shares the tournament marker; the key's prefix
            // selects the right standings table.
            if (match.arenaKey().rfind("swiss|", 0) == 0) {
                auto swissIt = swissEvents.find(match.arenaKey());
                if (swissIt != swissEvents.end()
                    && swissIt->second.applyResult(white.name, black.name,
                                                   result)) {
                    LOG_INFO("Swiss result applied: " + white.name + " vs "
                        + black.name + " (" + std::string(gameResultName(result)) + ")");
                    broadcastSwiss(swissIt->second);
                }
                return;
            }
            auto arenaIt = arenas.find(match.arenaKey());
            if (arenaIt != arenas.end()
                && arenaIt->second.applyResult(white.name, black.name, result)) {
                LOG_INFO("Arena result applied: " + white.name + " vs "
                    + black.name + " (" + std::string(gameResultName(result)) + ")");
                broadcastArena(arenaIt->second);
            }
            return;
        }

        // Rated update (phase 10.2, per class since 11.1b): both
        // participants must be registered; guests and bots keep unrated
        // games. The time control keys the rating class. 20.5: the
        // rule-changing variants ship unrated and must not touch the
        // rating tables at all (the welcome already says so).
        if (!chess::variantIsRated(match.variant()))
            return;
        if (players == nullptr || !white.playerId.has_value()
            || !black.playerId.has_value())
            return;
        auto update = players->applyRatedGame(*white.playerId, *black.playerId,
                                              result, match.timeControl());
        if (!update.has_value()) {
            LOG_WARN("Rated update failed: " + players->errorMessage());
            return;
        }
        LOG_INFO("Rated " + update->white.name + " -> "
            + std::to_string(static_cast<int>(update->white.rating))
            + " / " + update->black.name + " -> "
            + std::to_string(static_cast<int>(update->black.rating)));
        // Profiles reach whoever is still here; departed seats see the fresh
        // row the next time they log in.
        if (match.white()) sendProfileTo(*match.white(), update->white, daily);
        if (match.black()) sendProfileTo(*match.black(), update->black, daily);
    };

    sf::SocketSelector selector;
    selector.add(listener);

    // Pairing helper (phase 10.2): creates the match, wires the rated hook
    // and broadcasts the richer WelcomeMsg (opponent rating + rated flag)
    // made from fresh rows; guests fall back to the default 1500 ± 350.
    // Held as a std::function because the rematch callback (11.7) is
    // mutually recursive with it: an accept pairs the same two clients
    // again with swapped colors and needs startMatch, and every fresh
    // match in turn needs that hook wired. The trailing `arena` flag
    // (12.3) marks a tournament pairing: never rated, the game carries
    // its arena key, and its rematch gates refuse inside Match itself.
    // `rounds` + `tournamentKey` are the Swiss form (18.3): a non-empty key
    // is stamped on the match instead of the derived arena key, and the
    // welcome carries the round count for the return-to-lobby path.
    std::function<Match*(Client&, Client&, bool arena, int rounds,
                         const std::string& tournamentKey)> startMatch;

    // 17.3 persona lookup: a spawned bot's display name IS its persona
    // name, so an exact match over the config table restores the preset a
    // bot was spawned under (rematches re-run startBot with it).
    auto botPersonaFor = [&config](const Client& bot) -> const BotPersona* {
        if (config.botPersonas.empty())
            return nullptr;
        for (const auto& p : config.botPersonas)
            if (p.name == bot.name)
                return &p;
        return nullptr;
    };

    // Rematch hook (11.7): only fires from a finished match with both
    // seats attached on their game-over screens. Colors swap (startMatch's
    // first client takes White), the finished match keeps only its
    // retention shell, and a rematched bot restarts against its new color.
    auto onRematch = [&](Match& finished) {
        Client* white = finished.white();
        Client* black = finished.black();
        if (!white || !black) {
            LOG_WARN("Rematch fired with an absent seat - dropped");
            return;
        }
        Client* bot = white->isBot ? white : (black->isBot ? black : nullptr);
        const bool botSeatWhiteNext = bot == black;
        finished.detachAllSeats();
        Match* match = startMatch(*black, *white, false, 0, {});
        if (match != nullptr && bot != nullptr) {
            // 17.3: the rematched bot keeps the persona it was spawned
            // under (its name is the persona name when one was assigned).
            const BotPersona* persona = botPersonaFor(*bot);
            match->startBot(botSeatWhiteNext ? chess::Color::White
                                             : chess::Color::Black,
                            persona ? persona->depth : config.botDepth,
                            config.botEnginePath,
                            persona ? persona->movetimeMs : 0,
                            persona ? persona->skill : -1);
        }
    };

    startMatch = [&](Client& first, Client& second, bool arena, int rounds,
                     const std::string& tournamentKey) -> Match* {
        first.state = ClientState::InMatch;
        second.state = ClientState::InMatch;
        // Chess960 (12.1): every fresh pairing rolls a random Start
        // Position number and carries its FEN through Match + both
        // WelcomeMsgs — including rematches, which deliberately regenerate
        // (fresh position, same variant). Other variants start standard.
        const chess::Variant variant =
            chess::variantFromTag(first.variant).value_or(chess::Variant::Standard);
        std::string startFen;
        if (variant == chess::Variant::Chess960) {
            auto fen = chess960StartFen(chess960RandomId());
            if (fen.has_value())
                startFen = *fen;
        }
        auto match = std::make_unique<Match>(first, second, first.timeControl,
                                             startFen,
                                             config.reconnectGraceMs,
                                             variant);
        // Arena game (12.3): the lobby key travels with the game so the
        // game-over hook finds the right standings table, and Match itself
        // refuses the rematch trio. Swiss (18.3) stamps its own key.
        if (arena)
            match->setArenaKey(tournamentKey.empty()
                ? first.timeControl + "|" + first.variant
                : tournamentKey);
        match->setGameOverCallback(onGameOver);
        match->setRematchCallback(onRematch);
        first.match = match.get();
        second.match = match.get();

        const bool rated = !arena && players != nullptr
            && first.playerId.has_value() && second.playerId.has_value()
            // 20.5: the new variants ship unrated so no rating class is
            // polluted; Chess960 keeps its TC-keyed behaviour.
            && chess::variantIsRated(variant);
        auto opponentRow = [&](const Client& c,
                               const std::string& timeControl)
            -> std::pair<double, double> {
            if (players != nullptr && c.playerId.has_value()) {
                // Per class (11.1b): the match's time control selects the
                // rating figures the opponents see on the welcome line.
                if (auto row =
                        players->classRatingFor(*c.playerId, timeControl);
                    row.has_value())
                    return {row->rating, row->ratingDeviation};
            }
            return {1500.0, 350.0};
        };
        const auto [firstRating, firstDeviation] =
            opponentRow(first, first.timeControl);
        const auto [secondRating, secondDeviation] =
            opponentRow(second, second.timeControl);
        // Stamps the resolved pairing figures onto the seats: welcome and
        // later resume resyncs then agree on the same numbers.
        match->seedRatings({firstRating, firstDeviation}, {secondRating, secondDeviation});

        const std::string variantTag(chess::variantTag(variant));
        sendTo(first, chess::net::WelcomeMsg{
            chess::Color::White, second.name, secondRating, secondDeviation, rated,
            first.timeControl, match->resumeToken(chess::Color::White),
            variantTag, std::move(startFen), arena, rounds});
        // Black's seat must see the same rolled position — a copy, since
        // first's message already consumed the value via std::move above.
        sendTo(second, chess::net::WelcomeMsg{
            chess::Color::Black, first.name, firstRating, firstDeviation, rated,
            first.timeControl, match->resumeToken(chess::Color::Black),
            variantTag, match->startFen(), arena, rounds});
        Match* rawMatch = match.get();
        matches.push_back(std::move(match));
        return rawMatch;
    };

    // A challenge verb (18.1) takes the connection out of the matchmaking
    // queue, exactly like an arena join: one pairing intent at a time.
    auto leaveQueue = [&](Client& client) {
        if (client.state == ClientState::Queued) {
            matchmaker.remove(client);
            client.state = ClientState::Connected;
        }
    };

    while (!shutdownFlag.load(std::memory_order_relaxed)) {
        bool hasThinkingBot = false;
        bool hasRunningClock = false;
        for (const auto& m : matches) {
            if (!m->isActive())
                continue;
            if (m->isBotTurn())
                hasThinkingBot = true;
            if (m->clockRuns() || m->reconnecting())
                hasRunningClock = true;
        }
        // An open Swiss join window needs the pass to fire at its deadline
        // (18.3): shrink the wait exactly like a live clock does.
        bool swissJoinOpen = false;
        for (const auto& [key, event] : swissEvents) {
            (void)key;
            if (event.phase() == SwissPhase::Joining) {
                swissJoinOpen = true;
                break;
            }
        }
        // The loop samples clocks and reconnect grace deadlines on each pass,
        // so shrink the select wait whenever either is running: flags and
        // grace expiries fire within ~100ms.
        auto waitTime = hasThinkingBot ? std::chrono::milliseconds(50)
            : (hasRunningClock || swissJoinOpen) ? std::chrono::milliseconds(100)
            : std::chrono::seconds(1);
        // The polls run every pass even when the wait expired with no
        // events — a flag may fall (or a grace lapse) for a player simply
        // sitting still.
        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        for (auto& match : matches) {
            match->pollClock(nowMs);
            match->pollReconnect(nowMs);
        }

        for (auto& match : matches) {
            if (match->isActive()) {
                match->pollBotMove();
            } else {
                // Finished matches keep the game-over seats (11.7); they
                // linger only for the token-resume retention window with
                // the bot already quiesced.
                match->stopBot();
            }
        }

        // Retention cleanup (11.2/11.7): finished matches age out of the
        // token-resume window; game-over seats still attached (rematch
        // offers unanswered) return to the Connected lobby state quietly —
        // their next rematch attempt answers "no recent game" from there.
        // Runs on every pass, before the select: an idle server must still
        // age out matches on the clock of the sweep itself.
        for (auto it = matches.begin(); it != matches.end();) {
            Match& m = **it;
            if (!m.retentionEnded(nowMs)) {
                ++it;
                continue;
            }
            for (auto& c : clients) {
                if (c->match == &m) {
                    c->state = ClientState::Connected;
                    c->match = nullptr;
                }
            }
            it = matches.erase(it);
        }

        // Private challenges (18.1) expire ten minutes after creation;
        // sweeping on every pass keeps a stale code unreachable even if
        // nobody asks for it.
        challenges.sweep(nowMs);
        invites.sweep(nowMs);
        // Daily deadlines are wall-clock days, so the sweep reads the civil
        // clock — a game flags even if the process was down when it lapsed.
        if (daily != nullptr) {
            std::vector<chess::db::DailyGame> timedOut;
            if (daily->sweep(chess::db::nowSeconds(), &timedOut) > 0) {
                LOG_INFO("Daily deadline sweep finished games");
                for (const auto& row : timedOut) {
                    notifyDailyBoth(clients, row, 2);
                    refreshDailyProfiles(clients, players, daily, row);
                }
            }
        }

        auto botIt = clients.begin();
        while (botIt != clients.end()) {
            Client& c = **botIt;
            // A bot seats a rematch offer only while its finished match is
            // still retained (the human may still ask); match == nullptr
            // after the retention sweep releases it for real.
            const bool botSeatedForRematch =
                c.state == ClientState::GameOver && c.match != nullptr;
            if (c.isBot && c.state != ClientState::InMatch && !botSeatedForRematch) {
                // A spawned-but-unpaired bot still sits in the matchmaker
                // queue; erasing it without removing that entry leaves a
                // dangling Client* behind (audit 1.1).
                if (c.state == ClientState::Queued)
                    matchmaker.remove(c);
                botIt = clients.erase(botIt);
            } else {
                ++botIt;
            }
        }

        // ── Arena pass (12.3) ────────────────────────────────────────────
        // Runs every loop pass BEFORE the selector wait (audit 1.7): an
        // arena game ended by the sweeps above (clock timeout, grace
        // expiry) must re-pair its survivors without waiting for the
        // next socket event — pings are 30 s apart, so the old post-wait
        // position stalled quiet servers for up to a full ping interval.
        // Reaps rows without a living connection (disconnect paths don't
        // need special handling), reaps empty arenas, and pairs the idle
        // members of every running arena.
        for (auto arenaIt = arenas.begin(); arenaIt != arenas.end();) {
            Tournament& arena = arenaIt->second;

            // Orphan rows: no connection carries (arenaKey, row id) — a
            // disconnect or a move-over left this one behind. Rows are
            // snapshotted before the removals (leave() erases in place).
            bool reaped = false;
            {
                std::vector<std::int64_t> ids;
                for (const auto& row : arena.entrants())
                    ids.push_back(row.id);
                for (const auto id : ids)
                    if (findArenaClient(clients, arena.key(), id) == nullptr)
                        reaped = arena.leave(id) || reaped;
            }

            if (arena.entrants().empty()) {
                arenaIt = arenas.erase(arenaIt);
                continue;
            }
            if (reaped)
                broadcastArena(arena);

            if (arena.phase() == ArenaPhase::Open) {
                // Idle members: quota unmet, not seated, connection live
                // and not in the middle of anything. A GameOver seat still
                // holding a finished match's retention shell is fair game —
                // its seats detach first (the rematch hook's discipline).
                std::vector<ArenaEntrant> idle;
                for (const auto& row : arena.entrants()) {
                    if (arenaGames(row) >= arena.roundsTarget() || row.inGame)
                        continue;
                    const Client* c =
                        findArenaClient(clients, arena.key(), row.id);
                    if (c == nullptr)
                        continue;
                    if (!isArenaIdle(*c))
                        continue;
                    idle.push_back(row);
                }

                bool seated = false;
                for (const auto& [leftIdx, rightIdx] : arenaPairIdle(idle)) {
                    Client* left = findArenaClient(
                        clients, arena.key(), idle[leftIdx].id);
                    Client* right = findArenaClient(
                        clients, arena.key(), idle[rightIdx].id);
                    if (left == nullptr || right == nullptr || left == right)
                        continue;
                    detachFinishedMatchFor(*left);
                    detachFinishedMatchFor(*right);
                    Match* match = startMatch(*left, *right, true, 0, {});
                    if (match == nullptr)
                        continue;
                    // Seat the rows for the next pass: both are in game,
                    // and neither may be paired against the other again
                    // immediately.
                    auto markRow = [&](std::int64_t rowId, std::int64_t opponentId) {
                        if (auto* row = arena.entrant(rowId)) {
                            row->inGame = true;
                            row->lastOpponentId = opponentId;
                        }
                    };
                    markRow(idle[leftIdx].id, idle[rightIdx].id);
                    markRow(idle[rightIdx].id, idle[leftIdx].id);
                    seated = true;
                }

                // A pairing broadcast announces the fresh inGame flags —
                // the lobby shows who is playing. Quiet passes (everyone
                // seated or unpairable) don't resend the table.
                if (seated)
                    broadcastArena(arena);
            }

            ++arenaIt;
        }

        // ── Swiss pass (18.3) ────────────────────────────────────────────
        // Same cadence as the arena pass (before the select wait): a join
        // window closing or the last round game resolving must pair the
        // next round without waiting for a socket event.
        for (auto swissIt = swissEvents.begin(); swissIt != swissEvents.end();) {
            SwissTournament& event = swissIt->second;

            // Orphan rows: a dropped connection's row is reaped here
            // (snapshot the ids first — leave() erases in place).
            bool reaped = false;
            {
                std::vector<std::int64_t> ids;
                for (const auto& row : event.entrants())
                    ids.push_back(row.id);
                for (const auto id : ids)
                    if (findArenaClient(clients, event.key(), id) == nullptr)
                        reaped = event.leave(id) || reaped;
            }
            if (event.entrants().empty()) {
                swissIt = swissEvents.erase(swissIt);
                continue;
            }
            if (reaped)
                broadcastSwiss(event);

            // Join window elapsed: open round 1; the pairing below seats it.
            if (event.joinWindowElapsed(nowMs)) {
                event.startEvent();
                broadcastSwiss(event);
            }

            if (event.phase() == SwissPhase::Playing) {
                // A resolved round advances (or finishes the event).
                if (event.roundComplete()) {
                    event.advance();
                    broadcastSwiss(event);
                }
                // Pair every member this round has not consumed yet whose
                // connection is free.
                if (event.phase() == SwissPhase::Playing) {
                    std::vector<SwissEntrant> idle;
                    for (const auto& row : event.entrants()) {
                        if (row.inGame || row.pairedThisRound)
                            continue;
                        const Client* c =
                            findArenaClient(clients, event.key(), row.id);
                        if (c == nullptr || !isArenaIdle(*c))
                            continue;
                        idle.push_back(row);
                    }

                    bool seated = false;
                    const SwissPairing pairing = swissPair(idle);
                    if (pairing.bye.has_value()) {
                        event.giveBye(idle[*pairing.bye].id);
                        seated = true;
                    }
                    for (const auto& [leftIdx, rightIdx] : pairing.pairs) {
                        Client* left = findArenaClient(
                            clients, event.key(), idle[leftIdx].id);
                        Client* right = findArenaClient(
                            clients, event.key(), idle[rightIdx].id);
                        if (left == nullptr || right == nullptr || left == right)
                            continue;
                        detachFinishedMatchFor(*left);
                        detachFinishedMatchFor(*right);
                        Match* match = startMatch(*left, *right, true,
                                                  event.rounds(), event.key());
                        if (match == nullptr)
                            continue;
                        auto markRow = [&](std::int64_t rowId,
                                           std::int64_t opponentId) {
                            if (auto* row = event.entrant(rowId)) {
                                row->opponents.push_back(opponentId);
                                event.markPlaying(rowId, true);
                            }
                        };
                        markRow(idle[leftIdx].id, idle[rightIdx].id);
                        markRow(idle[rightIdx].id, idle[leftIdx].id);
                        seated = true;
                    }
                    if (seated)
                        broadcastSwiss(event);
                }
            }

            ++swissIt;
        }

        if (!selector.wait(waitTime))
            continue;

        if (selector.isReady(listener)) {
            auto newClient = std::make_unique<Client>();
            newClient->socket = std::make_unique<sf::TcpSocket>();
            newClient->lastActivity = std::chrono::steady_clock::now();

            if (listener.accept(*newClient->socket) == sf::Socket::Status::Done) {
                if (clients.size() >= config.maxClients) {
                    LOG_WARN("Max clients reached (" + std::to_string(config.maxClients) + "), rejecting");
                    newClient->socket->disconnect();
                    continue;
                }
                auto addr = newClient->socket->getRemoteAddress();
                LOG_INFO("Client connected from " + (addr.has_value() ? addr->toString() : "unknown"));
                if (!selector.add(*newClient->socket)) {
                    LOG_WARN("Failed to add client to selector");
                    newClient->socket->disconnect();
                    continue;
                }
                clients.push_back(std::move(newClient));
            } else {
                LOG_WARN("Failed to accept connection");
            }
        }

        // Bot spawns requested during the pass below are deferred until the
        // client loop left iteration range: pushing into `clients` while
        // iterating it reallocates the vector and invalidates the loop's
        // own iterator (a fresh bot is the classic trigger — one join, two
        // Clients).
        std::vector<std::pair<std::string, std::string>> botSpawnQueue;
        // ^ {time control, variant} requested by the human the bot pairs
        // with (12.1): the spawn loop already runs post-loop, so the pair
        // must survive that hop.
        for (auto it = clients.begin(); it != clients.end(); ) {
            Client& client = **it;
            if (client.isBot) {
                ++it;
                continue;
            }
            if (selector.isReady(*client.socket)) {
                sf::Packet packet;
                auto recvStatus = client.socket->receive(packet);

                if (recvStatus == sf::Socket::Status::Done) {
                    client.lastActivity = std::chrono::steady_clock::now();

                    if (packet.getDataSize() > MaxPacketSize) {
                        LOG_WARN("Packet too large (" + std::to_string(packet.getDataSize()) + " bytes), disconnecting");
                        it = disconnectClient(it, clients, selector, matchmaker, challenges, invites, players);
                        continue;
                    }

                    auto msg = chess::net::deserializeClient(packet);
                    if (msg.has_value()) {
                        // Audit 3.1: the bad-message budget is a burst
                        // condition, not a connection-lifetime one — the
                        // client-side mirror resets on every good message,
                        // so three truncated packets spread over a
                        // two-hour rated game must not kick the player.
                        client.badMessages = 0;
                        LOG_INFO("Received: " + chess::net::debugString(*msg));

                        // Archive browsing is answered in every state (it
                        // never disturbs queues or running matches). Same
                        // for the leaderboard (10.4), another read-only
                        // store query answered from any connection state.
                        if (auto* archiveReq =
                                std::get_if<chess::net::ArchiveRequestMsg>(&*msg)) {
                            constexpr int DefaultArchiveLimit = 50;
                            // Matches the MaxArchiveEntries wire guard: a
                            // larger clamp would make the server send lists
                            // the client deserializer rejects as hostile.
                            constexpr int MaxArchiveLimit = 100;
                            int limit = archiveReq->limit <= 0
                                ? DefaultArchiveLimit : archiveReq->limit;
                            limit = std::min(limit, MaxArchiveLimit);
                            // A missing store answers like ArchiveGet does: a
                            // silent empty list reads as "no games yet", not
                            // as "this server has no persistence".
                            if (games == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "This server has no game archive"});
                            } else {
                                chess::net::ArchiveListMsg list;
                                if (archiveReq->mineOnly && client.playerId.has_value())
                                    list.games = toArchiveEntries(
                                        games->latestForPlayer(*client.playerId, limit));
                                else
                                    list.games = toArchiveEntries(games->latest(limit));
                                sendTo(client, list);
                            }
                        }
                        else if (auto* leaderboardReq = std::get_if<
                                     chess::net::LeaderboardRequestMsg>(&*msg)) {
                            constexpr int DefaultLeaderboardLimit = 50;
                            constexpr int MaxLeaderboardLimit = 100;
                            int limit = leaderboardReq->limit <= 0
                                ? DefaultLeaderboardLimit : leaderboardReq->limit;
                            limit = std::min(limit, MaxLeaderboardLimit);
                            if (players == nullptr)
                                sendTo(client, chess::net::ErrorMsg{
                                    "This server has no leaderboard"});
                            else {
                                chess::net::LeaderboardListMsg list;
                                list.players =
                                    toLeaderboardEntries(players->topPlayers(limit));
                                sendTo(client, list);
                            }
                        }
                        else if (auto* explorerReq = std::get_if<
                                     chess::net::ExplorerRequestMsg>(&*msg)) {
                            // 21.1: opening explorer, another read-only
                            // store query answered from any state.
                            constexpr int DefaultExplorerLimit = 10;
                            int limit = explorerReq->limit <= 0
                                ? DefaultExplorerLimit : explorerReq->limit;
                            limit = std::min(limit, static_cast<int>(
                                chess::net::MaxExplorerRows));
                            if (games == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "This server has no game archive"});
                            } else {
                                chess::net::ExplorerReplyMsg reply;
                                reply.fen = explorerReq->fen;
                                for (const auto& row : games->explore(
                                         explorerReq->fen, limit))
                                    reply.rows.push_back({
                                        row.san, row.games, row.whiteWins,
                                        row.draws, row.blackWins,
                                        row.avgRating});
                                sendTo(client, reply);
                            }
                        }
                        else if (auto* report = std::get_if<
                                     chess::net::ReportPlayerMsg>(&*msg)) {
                            // 23.5: fair-play report, accepted in every state
                            // (the game-over screen is the only client sender).
                            [&] {
                                if (moderation == nullptr) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        "This server has no moderation"});
                                    return;
                                }
                                if (!client.name.empty()
                                    && spectateNameEquals(report->target,
                                                          client.name)) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        "You can't report yourself"});
                                    return;
                                }
                                constexpr int MaxReports = 5;
                                constexpr auto Window =
                                    std::chrono::seconds(10);
                                const auto now = std::chrono::steady_clock::now();
                                if (now - client.reportWindow >= Window) {
                                    client.reportWindow = now;
                                    client.reportLines = 0;
                                }
                                if (client.reportLines >= MaxReports) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        "Slow down - too many reports"});
                                    return;
                                }
                                ++client.reportLines;
                                if (!moderation->addReport(
                                        client.playerId, report->target, 0,
                                        report->reason, chess::db::nowSeconds())) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        moderation->errorMessage()});
                                    return;
                                }
                                LOG_INFO("Player reported: target="
                                         + report->target);
                            }();
                        }
                        else if (auto* dailyCreate = std::get_if<
                                     chess::net::DailyCreateMsg>(&*msg)) {
                            // Daily games (22.3) are top-level: answered from
                            // any connection state, accounts only. IIFE as
                            // everywhere in this loop (audit 1.2).
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            const auto now = chess::db::nowSeconds();
                            DailyCreateRequest req;
                            req.whiteId = *client.playerId;
                            req.whiteName = client.name;
                            req.variant =
                                chess::net::sanitizeVariant(dailyCreate->variant);
                            req.daysPerMove = dailyCreate->daysPerMove;
                            if (req.variant == chess::net::Chess960Variant) {
                                if (auto fen =
                                        chess960StartFen(chess960RandomId()))
                                    req.startFen = *fen;
                            }
                            std::string error;
                            const auto id = daily->create(req, now, &error);
                            if (!id.has_value()) {
                                sendTo(client, chess::net::ErrorMsg{error});
                                return;
                            }
                            if (auto view =
                                    daily->stateOf(*id, *client.playerId, now))
                                sendTo(client, dailyStateOf(*view));
                            }();
                        }
                        else if (auto* dailyJoin = std::get_if<
                                     chess::net::DailyJoinMsg>(&*msg)) {
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            const auto now = chess::db::nowSeconds();
                            std::string error;
                            if (daily->join(dailyJoin->id, *client.playerId,
                                            client.name, now, &error)
                                != DailyJoinResult::Ok) {
                                sendTo(client, chess::net::ErrorMsg{error});
                                return;
                            }
                            if (auto view = daily->stateOf(
                                    dailyJoin->id, *client.playerId, now)) {
                                sendTo(client, dailyStateOf(*view));
                                notifyDaily(clients, view->row,
                                            *client.playerId, 0);
                                refreshDailyProfiles(clients, players, daily,
                                                     view->row);
                            }
                            }();
                        }
                        else if (std::get_if<
                                     chess::net::DailyListRequestMsg>(&*msg)) {
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            chess::net::DailyListMsg list;
                            for (const auto& view : daily->listFor(
                                     *client.playerId, chess::db::nowSeconds()))
                                list.games.push_back(dailyRowOf(view));
                            sendTo(client, list);
                            }();
                        }
                        else if (auto* dailyOpen = std::get_if<
                                     chess::net::DailyOpenMsg>(&*msg)) {
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            auto view = daily->stateOf(
                                dailyOpen->id, *client.playerId,
                                chess::db::nowSeconds());
                            if (!view.has_value()) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "No such daily game"});
                                return;
                            }
                            sendTo(client, dailyStateOf(*view));
                            }();
                        }
                        else if (auto* dailyMove = std::get_if<
                                     chess::net::DailyMoveMsg>(&*msg)) {
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            const auto now = chess::db::nowSeconds();
                            std::string error;
                            const auto moveResult =
                                daily->playMove(dailyMove->id, *client.playerId,
                                                dailyMove->san, now, &error);
                            if (moveResult == DailyMoveResult::TimedOut) {
                                sendDailyTimeout(client, clients, players,
                                                 daily, dailyMove->id, now);
                                return;
                            }
                            if (moveResult != DailyMoveResult::Ok) {
                                sendTo(client, chess::net::ErrorMsg{error});
                                return;
                            }
                            if (auto view = daily->stateOf(
                                    dailyMove->id, *client.playerId, now)) {
                                sendTo(client, dailyStateOf(*view));
                                notifyDaily(clients, view->row,
                                            *client.playerId,
                                            view->row.finished ? 2 : 1);
                                refreshDailyProfiles(clients, players, daily,
                                                     view->row);
                            }
                            }();
                        }
                        else if (auto* dailyResign = std::get_if<
                                     chess::net::DailyResignMsg>(&*msg)) {
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            const auto now = chess::db::nowSeconds();
                            std::string error;
                            const auto resignResult =
                                daily->resign(dailyResign->id, *client.playerId,
                                              now, &error);
                            if (resignResult == DailyActionResult::TimedOut) {
                                sendDailyTimeout(client, clients, players,
                                                 daily, dailyResign->id, now);
                                return;
                            }
                            if (resignResult != DailyActionResult::Ok) {
                                sendTo(client, chess::net::ErrorMsg{error});
                                return;
                            }
                            if (auto view = daily->stateOf(
                                    dailyResign->id, *client.playerId, now)) {
                                sendTo(client, dailyStateOf(*view));
                                notifyDaily(clients, view->row,
                                            *client.playerId, 2);
                                refreshDailyProfiles(clients, players, daily,
                                                     view->row);
                            }
                            }();
                        }
                        else if (auto* dailyOffer = std::get_if<
                                     chess::net::DailyDrawOfferMsg>(&*msg)) {
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            const auto now = chess::db::nowSeconds();
                            std::string error;
                            const auto offerResult =
                                daily->offerDraw(dailyOffer->id,
                                                 *client.playerId, now, &error);
                            if (offerResult == DailyActionResult::TimedOut) {
                                sendDailyTimeout(client, clients, players,
                                                 daily, dailyOffer->id, now);
                                return;
                            }
                            if (offerResult != DailyActionResult::Ok) {
                                sendTo(client, chess::net::ErrorMsg{error});
                                return;
                            }
                            if (auto view = daily->stateOf(
                                    dailyOffer->id, *client.playerId, now)) {
                                sendTo(client, dailyStateOf(*view));
                                notifyDaily(clients, view->row,
                                            *client.playerId, 3);
                                refreshDailyProfiles(clients, players, daily,
                                                     view->row);
                            }
                            }();
                        }
                        else if (auto* dailyAnswer = std::get_if<
                                     chess::net::DailyDrawAnswerMsg>(&*msg)) {
                            [&] {
                            if (!dailyGuard(client, daily)) return;
                            const auto now = chess::db::nowSeconds();
                            std::string error;
                            const auto answerResult =
                                daily->answerDraw(dailyAnswer->id,
                                                  *client.playerId,
                                                  dailyAnswer->accept, now,
                                                  &error);
                            if (answerResult == DailyActionResult::TimedOut) {
                                sendDailyTimeout(client, clients, players,
                                                 daily, dailyAnswer->id, now);
                                return;
                            }
                            if (answerResult != DailyActionResult::Ok) {
                                sendTo(client, chess::net::ErrorMsg{error});
                                return;
                            }
                            if (auto view = daily->stateOf(
                                    dailyAnswer->id, *client.playerId, now)) {
                                sendTo(client, dailyStateOf(*view));
                                notifyDaily(clients, view->row,
                                            *client.playerId,
                                            dailyAnswer->accept ? 2 : 4);
                                refreshDailyProfiles(clients, players, daily,
                                                     view->row);
                            }
                            }();
                        }
                        else if (auto* profileReq = std::get_if<
                                     chess::net::PlayerProfileRequestMsg>(&*msg)) {
                            sendPlayerProfile(client, clients, players, games,
                                              profileReq->name);
                        }
                        else if (auto* invite = std::get_if<
                                     chess::net::InviteMsg>(&*msg)) {
                            // Direct invite (19.4): the target is an online
                            // account; the inviter stays put until accept
                            // (accept re-validates both sides).
                            // IIFE (audit 1.2): refusal means `return`.
                            [&] {
                            if (client.state == ClientState::InMatch
                                || client.state == ClientState::GameOver) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Finish the game first"});
                                return;
                            }
                            if (!resolveGuestName(client, players,
                                    invite->name))
                                return;
                            if (players == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "This server has no accounts"});
                                return;
                            }
                            auto target = players->byName(invite->target);
                            if (!target.has_value()) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "No account named '"
                                    + invite->target + "'"});
                                return;
                            }
                            if (client.playerId.has_value()
                                && *client.playerId == target->id) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "That is your own account"});
                                return;
                            }
                            Client* other = onlineAccountClient(
                                clients, target->id);
                            if (other == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "That player is not online"});
                                return;
                            }
                            if (other->state != ClientState::Connected
                                && other->state != ClientState::Queued) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "That player is busy"});
                                return;
                            }
                            auto created = invites.create(client,
                                client.name, other->name,
                                canonicalTimeControl(invite->timeControl),
                                chess::net::sanitizeVariant(invite->variant),
                                static_cast<chess::Color>(invite->color),
                                nowMs);
                            if (!created.has_value()) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "You already have a pending invite"});
                                return;
                            }
                            sendTo(*other, chess::net::ServerInviteMsg{
                                client.name, created->timeControl,
                                created->variant,
                                static_cast<int>(created->color)});
                            LOG_INFO("Invite sent: " + client.name + " -> "
                                + other->name);
                            }();
                        }
                        else if (auto* accept = std::get_if<
                                     chess::net::InviteAcceptMsg>(&*msg)) {
                            [&] {
                            if (client.state == ClientState::InMatch
                                || client.state == ClientState::GameOver) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Finish the game first"});
                                return;
                            }
                            if (!resolveGuestName(client, players,
                                    accept->name))
                                return;
                            auto* pending = invites.find(accept->from,
                                client.name, nowMs);
                            if (pending == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Unknown or expired invite"});
                                return;
                            }
                            Client& inviter = *pending->from;
                            if (&inviter == &client
                                || (inviter.state != ClientState::Connected
                                    && inviter.state != ClientState::Queued)) {
                                invites.removeFor(inviter);
                                sendTo(client, chess::net::ErrorMsg{
                                    "The inviter is no longer free"});
                                return;
                            }
                            const std::string timeControl =
                                pending->timeControl;
                            const std::string variant = pending->variant;
                            const chess::Color color = pending->color;
                            invites.removeFor(inviter);
                            // The acceptor's own pending invite dies too; tell
                            // its target so a stale prompt does not linger
                            // (unless that target is the inviter we just
                            // paired with).
                            const auto ownInvite = invites.removeFor(client);
                            if (ownInvite.has_value()
                                && !spectateNameEquals(ownInvite->targetName,
                                                       inviter.name))
                                if (Client* target = onlineClientByName(
                                        clients, ownInvite->targetName))
                                    sendTo(*target, chess::net::InviteDeclinedMsg{
                                        client.name});
                            leaveQueue(inviter);
                            leaveQueue(client);
                            unbindSpectator(inviter);
                            unbindSpectator(client);
                            // startMatch reads the pairing terms off the
                            // seats (arena/challenge discipline).
                            inviter.timeControl = timeControl;
                            inviter.variant = variant;
                            client.timeControl = timeControl;
                            client.variant = variant;
                            if (color == chess::Color::White)
                                startMatch(inviter, client, false, 0, {});
                            else
                                startMatch(client, inviter, false, 0, {});
                            LOG_INFO("Invite accepted: " + inviter.name
                                + " vs " + client.name);
                            }();
                        }
                        else if (auto* decline = std::get_if<
                                     chess::net::InviteDeclineMsg>(&*msg)) {
                            // Withdrawing one's own invite, or declining an
                            // incoming one. Either way the other side (when
                            // online) gets the notice; a name with no live
                            // invite is a silent no-op.
                            [&] {
                            if (!resolveGuestName(client, players,
                                    decline->name))
                                return;
                            if (auto* outgoing = invites.findForOwner(
                                    client, nowMs);
                                outgoing != nullptr
                                && spectateNameEquals(outgoing->targetName,
                                                      decline->from)) {
                                const std::string targetName =
                                    outgoing->targetName;
                                invites.removeFor(client);
                                if (Client* other = onlineClientByName(
                                        clients, targetName))
                                    sendTo(*other,
                                        chess::net::InviteDeclinedMsg{
                                            client.name});
                                return;
                            }
                            auto* incoming = invites.find(decline->from,
                                client.name, nowMs);
                            if (incoming == nullptr)
                                return;
                            Client* inviter = incoming->from;
                            // Remove the exact invite that was declined: a
                            // target can hold several pending invites, and
                            // removeTo(any target) could erase another one.
                            if (inviter != nullptr) {
                                invites.removeFor(*inviter);
                                sendTo(*inviter,
                                    chess::net::InviteDeclinedMsg{
                                        client.name});
                            }
                            }();
                        }
                        else if (auto* lobbyChat = std::get_if<
                                     chess::net::LobbyChatMsg>(&*msg)) {
                            // Lobby chat (19.5): idle connections only, so
                            // a seat or a spectator can never talk over the
                            // lobby. IIFE (audit 1.2) for the refusals.
                            [&] {
                            if (client.state != ClientState::Connected
                                || client.spectating != nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Lobby chat is for the lobby only"});
                                return;
                            }
                            if (!resolveGuestName(client, players,
                                    lobbyChat->name))
                                return;
                            constexpr int MaxLines = 5;
                            constexpr auto Window = std::chrono::seconds(10);
                            const auto now = std::chrono::steady_clock::now();
                            if (now - client.lobbyChatWindow >= Window) {
                                client.lobbyChatWindow = now;
                                client.lobbyChatLines = 0;
                            }
                            if (client.lobbyChatLines >= MaxLines) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Slow down - too many lobby messages"});
                                return;
                            }
                            ++client.lobbyChatLines;
                            // The sender's own echo is the client's only
                            // append point (it must not log the send).
                            const chess::net::LobbyChatBroadcastMsg line{
                                client.name, lobbyChat->text};
                            for (auto& other : clients) {
                                // Lobby members only: a watcher is Connected
                                // too, but is not in the lobby.
                                if (other->isBot
                                    || other->spectating != nullptr
                                    || other->state != ClientState::Connected)
                                    continue;
                                sendTo(*other, line);
                            }
                            }();
                        }
                        else if (auto* archiveGet =
                                std::get_if<chess::net::ArchiveGetMsg>(&*msg)) {
                            if (games == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "This server has no game archive"});
                            } else {
                                auto row = games->byId(archiveGet->id);
                                if (!row.has_value()) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        "Game not found in the archive"});
                                } else {
                                    chess::net::ArchiveGameMsg record;
                                    record.id = row->id;
                                    record.whiteName = row->whiteName;
                                    record.blackName = row->blackName;
                                    record.result = row->result;
                                    record.reason = row->reason;
                                    record.timeControl = row->timeControl;
                                    record.startFen = row->startFen;
                                    record.variant = row->variant;
                                    record.sanMoves = row->sanMoves;
                                    record.playedAt = row->playedAt;
                                    record.rated = archiveIsRated(*row);
                                    // Audit 3.2: refuse records whose payload
                                    // could never survive the packet budget
                                    // instead of hard-disconnecting the
                                    // browser with "Packet too large".
                                    if (record.sanMoves.size() > 14000) {
                                        sendTo(client, chess::net::ErrorMsg{
                                            "Game record too large to replay"});
                                    } else {
                                        sendTo(client, record);
                                    }
                                }
                            }
                        }
                        else if (std::get_if<chess::net::LobbyRequestMsg>(&*msg)) {
                            // 18.2: a read-only snapshot answered in every
                            // state (archive/leaderboard parity).
                            chess::net::LobbyListMsg list;
                            for (Client* queued : matchmaker.waiting()) {
                                if (list.waiting.size() >= static_cast<std::size_t>(
                                        chess::net::MaxLobbyRows))
                                    break;
                                chess::net::LobbyPlayerMsg row;
                                row.name = queued->name;
                                row.timeControl = queued->timeControl;
                                row.variant = queued->variant;
                                if (players != nullptr && queued->playerId.has_value()) {
                                    if (auto r = players->classRatingFor(
                                            *queued->playerId, queued->timeControl);
                                        r.has_value())
                                        row.rating = r->rating;
                                }
                                list.waiting.push_back(std::move(row));
                            }
                            for (const auto& match : matches) {
                                if (list.games.size() >= static_cast<std::size_t>(
                                        chess::net::MaxLobbyRows))
                                    break;
                                if (!match->isActive())
                                    continue;
                                const auto white = match->seat(chess::Color::White);
                                const auto black = match->seat(chess::Color::Black);
                                if (!white.present && !black.present)
                                    continue;
                                chess::net::LobbyGameMsg row;
                                row.whiteName = white.name;
                                row.blackName = black.name;
                                row.timeControl = match->timeControl();
                                // Match carries its rules tag since phase 20;
                                // deriving it from the start FEN alone hid the
                                // new variants from the lobby (only 960 has one).
                                row.variant = std::string(
                                    chess::variantTag(match->variant()));
                                row.spectators = match->spectatorCount();
                                list.games.push_back(std::move(row));
                            }
                            sendTo(client, list);
                        }
                        else if (std::get_if<chess::net::FriendListRequestMsg>(
                                     &*msg)) {
                            // 19.2: friends are answered in every state
                            // (archive/leaderboard parity); guests are
                            // refused inside the helper.
                            sendFriendList(client, clients, players);
                        }
                        else if (auto* friendReq =
                                std::get_if<chess::net::FriendRequestMsg>(&*msg)) {
                            handleFriendVerb(client, clients, players,
                                FriendVerb::Request, friendReq->name);
                        }
                        else if (auto* friendAccept =
                                std::get_if<chess::net::FriendAcceptMsg>(&*msg)) {
                            handleFriendVerb(client, clients, players,
                                FriendVerb::Accept, friendAccept->name);
                        }
                        else if (auto* friendDecline =
                                std::get_if<chess::net::FriendDeclineMsg>(&*msg)) {
                            handleFriendVerb(client, clients, players,
                                FriendVerb::Decline, friendDecline->name);
                        }
                        else if (auto* friendRemove =
                                std::get_if<chess::net::FriendRemoveMsg>(&*msg)) {
                            handleFriendVerb(client, clients, players,
                                FriendVerb::Remove, friendRemove->name);
                        }
                        else if (auto* arenaJoin =
                                std::get_if<chess::net::TournamentJoinMsg>(&*msg)) {
                            // The body runs in an IIFE (audit 1.2): there
                            // is no switch between the message handlers
                            // and the per-client loop, so a bare `break`
                            // here would escape the loop and starve every
                            // client after this one for the whole pass —
                            // "stop handling this message" must be a
                            // `return` inside the lambda instead.
                            [&] {
                            // Arena join (12.3): refused while seated in a
                            // live game (the lobby return happens after it);
                            // answered from every other state — Connected
                            // (new member), Queued (drops the matchmaking
                            // queue on the way in) and GameOver (re-affirm
                            // from the return-to-arena path).
                            if (client.state == ClientState::InMatch) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Finish the game first"});
                                return;
                            }

                            // Guests carry their name in the payload (same
                            // validation as JoinMsg); accounts keep the
                            // login name and must not be overridable.
                            if (!resolveGuestName(client, players, arenaJoin->name))
                                return;
                            const std::string playerName = client.name;

                            // On the way out of the matchmaking queue (if
                            // any): the arena owns this connection now.
                            if (client.state == ClientState::Queued) {
                                matchmaker.remove(client);
                                client.state = ClientState::Connected;
                            }
                            // Audit 1.10: arena seating unbinds the stands.
                            unbindSpectator(client);

                            const std::string variant =
                                chess::net::sanitizeVariant(arenaJoin->variant);
                            const std::string canonicalTc =
                                canonicalTimeControl(arenaJoin->timeControl);

                            // Swiss (18.3): `rounds` > 0 selects the format.
                            // The key carries the round count so two events on
                            // the same terms with different lengths never
                            // share a table.
                            if (arenaJoin->rounds > 0) {
                                const std::string key = "swiss|" + canonicalTc
                                    + "|" + variant + "|"
                                    + std::to_string(arenaJoin->rounds);
                                auto eventIt = swissEvents.find(key);
                                if (eventIt == swissEvents.end()) {
                                    eventIt = swissEvents.try_emplace(
                                        key, key, arenaJoin->rounds).first;
                                    eventIt->second.setJoinDeadline(
                                        nowMs + config.swissJoinMs);
                                }
                                SwissTournament& event = eventIt->second;
                                if (client.arenaKey == key
                                    && event.has(client.arenaEntrantId)) {
                                    // Return-to-lobby re-affirmation.
                                    sendSwissSnapshot(event, client);
                                    return;
                                }
                                std::string joinError;
                                auto rowId = event.join(playerName, joinError);
                                if (!rowId.has_value()) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        joinError});
                                    return;
                                }
                                // A fresh or reopened event (Finished ->
                                // Joining on join) starts its window with
                                // the first member.
                                if (event.entrants().size() == 1)
                                    event.setJoinDeadline(
                                        nowMs + config.swissJoinMs);
                                if (!client.arenaKey.empty()
                                    && client.arenaKey != key)
                                    leaveMembership(client);
                                client.timeControl = canonicalTc;
                                client.variant = variant;
                                client.name = playerName;
                                client.arenaKey = key;
                                client.arenaEntrantId = *rowId;
                                broadcastSwiss(event);
                                LOG_INFO("Swiss join: " + client.name
                                    + " (" + key + ", rows="
                                    + std::to_string(event.entrants().size()) + ")");
                                return;
                            }

                            const std::string key = canonicalTc + "|" + variant;

                            auto arenaIt = arenas.find(key);
                            if (arenaIt == arenas.end()) {
                                // Tournament's roundsTarget is fixed at
                                // creation: try_emplace keeps an existing
                                // arena's original quota untouched.
                                arenaIt = arenas.try_emplace(
                                    key, key, config.arenaRounds).first;
                            }
                            Tournament& arena = arenaIt->second;

                            if (client.arenaKey == key
                                && arena.has(client.arenaEntrantId)) {
                                // Re-affirmation (return-to-arena member):
                                // the row survives with its score, no
                                // quota resets, just the fresh snapshot.
                                sendArenaSnapshot(arena, client);
                                return;
                            }

                            std::string joinError;
                            auto rowId = arena.join(playerName, joinError);
                            if (!rowId.has_value()) {
                                // Audit 1.2: refuse BEFORE mutating the
                                // connection — the old order stamped the
                                // new time control and dropped the old
                                // arena's row, stranding the member with
                                // no row and a hijacked TC.
                                sendTo(client, chess::net::ErrorMsg{joinError});
                                return;
                            }

                            // Moving over from a different event? Leave it
                            // quietly first (only now that the new row is
                            // secured) — the old slot may be an arena or a
                            // Swiss event.
                            if (!client.arenaKey.empty() && client.arenaKey != key)
                                leaveMembership(client);

                            client.timeControl = canonicalTc;
                            // Audit: the variant must live on the
                            // connection exactly like the TC — startMatch
                            // reads first.variant to roll the SP and to
                            // stamp Match's arena key ("tc|variant"), and
                            // a stale variant from an earlier queue join
                            // would poison a standard arena the same way.
                            client.variant = variant;
                            client.name = playerName;
                            client.arenaKey = key;
                            client.arenaEntrantId = *rowId;
                            broadcastArena(arena);
                            LOG_INFO("Arena join: " + client.name
                                + " (" + key + ", rows="
                                + std::to_string(arena.entrants().size()) + ")");
                            }();
                        }
                        else if (std::get_if<chess::net::TournamentLeaveMsg>(&*msg)) {
                            // IIFE as above (audit 1.2): no bare `break` at
                            // client-loop scope.
                            [&] {
                            if (client.state == ClientState::InMatch) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Finish the game first"});
                                return;
                            }
                            leaveMembership(client);
                            }();
                        }
                        else if (std::get_if<
                                     chess::net::TournamentStandingsRequestMsg>(
                                     &*msg)) {
                            // Snapshot for the requester only (the other
                            // members already have the live table).
                            if (client.arenaKey.empty()
                                || client.arenaEntrantId == 0) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "This connection is not in an arena"});
                            } else if (client.arenaKey.rfind("swiss|", 0) == 0) {
                                auto swissIt = swissEvents.find(client.arenaKey);
                                if (swissIt == swissEvents.end()
                                    || !swissIt->second.has(
                                        client.arenaEntrantId)) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        "This connection is not in an arena"});
                                } else {
                                    sendSwissSnapshot(swissIt->second, client);
                                }
                            } else {
                                auto arenaIt = arenas.find(client.arenaKey);
                                if (arenaIt == arenas.end()
                                    || !arenaIt->second.has(
                                        client.arenaEntrantId)) {
                                    sendTo(client, chess::net::ErrorMsg{
                                        "This connection is not in an arena"});
                                } else {
                                    sendArenaSnapshot(arenaIt->second, client);
                                }
                            }
                        }
                        else if (auto* spectate =
                                     std::get_if<chess::net::SpectateMsg>(&*msg)) {
                            // Watch a live game (12.4): idle connections
                            // only — anything else gets a clear refusal.
                            handleSpectate(client, *spectate, matches);
                        }
                        else if (std::get_if<chess::net::SpectateStopMsg>(&*msg)) {
                            // Leave the stands; the connection stays open
                            // for spectating something else (or idling).
                            if (client.spectating) {
                                client.spectating->removeSpectator(client);
                                client.spectating = nullptr;
                            }
                        }
                        else if (auto* create = std::get_if<
                                     chess::net::ChallengeCreateMsg>(&*msg)) {
                            // Play a friend (18.1): answered before the
                            // state switch so a queued connection can
                            // switch intent without a round trip. IIFE as
                            // everywhere in this loop (audit 1.2).
                            [&] {
                            if (client.state == ClientState::InMatch
                                || client.state == ClientState::GameOver) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Finish the game first"});
                                return;
                            }
                            if (!resolveGuestName(client, players, create->name))
                                return;
                            auto challenge = challenges.create(
                                client,
                                canonicalTimeControl(create->timeControl),
                                chess::net::sanitizeVariant(create->variant),
                                static_cast<chess::Color>(create->color),
                                nowMs);
                            if (!challenge.has_value()) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "You already have a challenge"});
                                return;
                            }
                            // Only a real challenge changes the connection's
                            // intent: a refused create must not silently
                            // de-queue a waiting player.
                            leaveQueue(client);
                            unbindSpectator(client);
                            sendTo(client, chess::net::ChallengeCreatedMsg{
                                challenge->code, challenge->timeControl,
                                challenge->variant});
                            LOG_INFO("Challenge created: " + challenge->code
                                + " by " + client.name);
                            }();
                        }
                        else if (auto* accept = std::get_if<
                                     chess::net::ChallengeAcceptMsg>(&*msg)) {
                            [&] {
                            if (client.state == ClientState::InMatch
                                || client.state == ClientState::GameOver) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Finish the game first"});
                                return;
                            }
                            auto* challenge =
                                challenges.find(accept->code, nowMs);
                            // A creator who got seated elsewhere (queue,
                            // arena) no longer has a live code.
                            if (challenge != nullptr
                                && challenge->owner->state != ClientState::Connected
                                && challenge->owner->state != ClientState::Queued) {
                                challenges.remove(challenge->code);
                                challenge = nullptr;
                            }
                            if (challenge == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Unknown or expired code"});
                                return;
                            }
                            if (challenge->owner == &client) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "That is your own challenge"});
                                return;
                            }
                            if (!resolveGuestName(client, players, accept->name))
                                return;

                            Client& creator = *challenge->owner;
                            const std::string timeControl = challenge->timeControl;
                            const std::string variant = challenge->variant;
                            const chess::Color color = challenge->color;
                            challenges.remove(challenge->code);
                            // The acceptor's own code dies too: they are
                            // seated now and could never cancel it.
                            challenges.removeFor(client);
                            leaveQueue(creator);
                            leaveQueue(client);
                            unbindSpectator(creator);
                            unbindSpectator(client);
                            // startMatch reads the pairing terms off the
                            // seats (same stamping discipline as arena
                            // joins).
                            creator.timeControl = timeControl;
                            creator.variant = variant;
                            client.timeControl = timeControl;
                            client.variant = variant;
                            // The creator picked a seat; White is always
                            // startMatch's first argument.
                            if (color == chess::Color::White)
                                startMatch(creator, client, false, 0, {});
                            else
                                startMatch(client, creator, false, 0, {});
                            LOG_INFO("Challenge accepted: " + creator.name
                                + " vs " + client.name);
                            }();
                        }
                        else if (auto* cancel = std::get_if<
                                     chess::net::ChallengeCancelMsg>(&*msg)) {
                            // Silent by design: the client clears its own
                            // waiting state. Only the owner's code goes.
                            auto* challenge =
                                challenges.find(cancel->code, nowMs);
                            if (challenge != nullptr
                                && challenge->owner == &client)
                                challenges.remove(challenge->code);
                        }
                        else if (auto* pair =
                                     std::get_if<chess::net::PairWithMsg>(&*msg)) {
                            // 18.2 directed pairing: re-validate the clicked
                            // row against the live queue so a stale click can
                            // never seat a match on terms the player left.
                            // IIFE (audit 1.2): refusal means `return`.
                            [&] {
                            if (client.state == ClientState::InMatch
                                || client.state == ClientState::GameOver) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "Finish the game first"});
                                return;
                            }
                            if (!resolveGuestName(client, players, pair->name))
                                return;
                            const std::string timeControl =
                                canonicalTimeControl(pair->timeControl);
                            const std::string variant =
                                chess::net::sanitizeVariant(pair->variant);

                            Client* target = nullptr;
                            for (Client* queued : matchmaker.waiting()) {
                                if (!spectateNameEquals(queued->name,
                                                        pair->opponent))
                                    continue;
                                if (queued->timeControl != timeControl
                                    || queued->variant != variant)
                                    continue;
                                target = queued;
                                break;
                            }
                            if (target == &client) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "That is your own pairing request"});
                                return;
                            }
                            if (target == nullptr) {
                                sendTo(client, chess::net::ErrorMsg{
                                    "That player is no longer waiting"});
                                return;
                            }
                            leaveQueue(client);
                            leaveQueue(*target);
                            unbindSpectator(client);
                            // startMatch reads the terms off the first seat;
                            // queue parity puts the waiting player White.
                            client.timeControl = target->timeControl;
                            client.variant = target->variant;
                            startMatch(*target, client, false, 0, {});
                            LOG_INFO("Lobby pair: " + target->name + " vs "
                                + client.name);
                            }();
                        }
                        else if (std::get_if<chess::net::PingMsg>(&*msg)) {
                            // Keepalive pings are answered for EVERY
                            // connection state here — the client
                            // heartbeats unconditionally and self-kills a
                            // link after ~90 s without a Pong, which used
                            // to kick every lobby-dwelling session
                            // (archive/leaderboard browsing, arena
                            // waiting, post-failed-login retries) whose
                            // state fell through to the "Join first"
                            // fallback. This top-level branch is the ONE
                            // Pong source now: seated matches never see a
                            // PingMsg (their Match::handlePing route is
                            // unreachable from this dispatch).
                            sendTo(client, chess::net::PongMsg{});
                        }
                        else switch (client.state) {
                        case ClientState::Connected:
                            if (auto* login = std::get_if<chess::net::LoginMsg>(&*msg)) {
                                // Audit 1.8: a login re-brands the connection
                                // (guest name → account name). Tournament
                                // rows are scored by NAME, so the membership
                                // must go — a kept row would never match the
                                // post-game scoring call and the member would
                                // strand the event (row stuck inGame).
                                leaveMembership(client);
                                const auto priorAccount = client.playerId;
                                handleLogin(client, *login, players, daily,
                                            moderation);
                                // 19.2: a fresh login announces the account
                                // as online to its accepted friends.
                                if (client.playerId.has_value()
                                    && client.playerId != priorAccount) {
                                    // A rebrand off an account leaves the old
                                    // one offline to its friends — unless
                                    // another connection still holds it.
                                    if (priorAccount.has_value()
                                        && onlineAccountClient(clients,
                                               *priorAccount) == nullptr)
                                        notifyFriendsOfPresence(clients, players,
                                            *priorAccount, 3);
                                    notifyFriendsOfPresence(clients, players,
                                        *client.playerId, 2);
                                }
                            } else if (auto* join = std::get_if<chess::net::JoinMsg>(&*msg)) {
                                // Audit 1.10: queueing unbinds the stands.
                                unbindSpectator(client);
                                // One intent at a time: a stale arena/Swiss
                                // row must not re-seat this connection while
                                // it waits in the ordinary queue.
                                leaveMembership(client);
                                // IIFE (audit 1.2): the guest-join refusals
                                // below must not escape the per-client loop
                                // with a bare break — there is no switch at
                                // this scope, so a break starves every client
                                // after this one for the whole pass.
                                [&] {
                                if (!resolveGuestName(client, players, join->name))
                                    return;
                                // Authenticated clients keep the (canonical)
                                // account name set during LoginMsg; allowing
                                // re-joining after a finished game.
                                client.timeControl =
                                    canonicalTimeControl(join->timeControl);
                                // 12.1: the variant tag is sanitized once at
                                // join; pairing and Start-Position rolling
                                // both key off this string.
                                client.variant =
                                    chess::net::sanitizeVariant(join->variant);
                                client.state = ClientState::Queued;
                                auto pair = matchmaker.enqueue(client);
                                if (pair.has_value()) {
                                    startMatch(*pair->first, *pair->second, false, 0, {});
                                } else if (config.botsEnabled
                                           // Bots are UCI engines: they can
                                           // play standard and Chess960, not
                                           // the rule-changing variants.
                                           && (client.variant.empty()
                                               || client.variant
                                                   == chess::net::Chess960Variant)) {
                                    auto botCount = std::count_if(clients.begin(), clients.end(),
                                        [](const auto& c) { return c->isBot; });
                                    if (static_cast<std::size_t>(botCount) < config.maxBots) {
                                        // Deferred: pushing a new bot into
                                        // `clients` here would reallocate the
                                        // vector mid-iteration and invalidate
                                        // this very loop's iterator (the bot
                                        // spawn runs after the loop instead).
                                        botSpawnQueue.emplace_back(
                                            client.timeControl, client.variant);
                                    }
                                }
                                } ();
                            } else if (std::get_if<chess::net::ResumeMsg>(&*msg)) {
                                // Token rejoin (11.2) — checked before the
                                // generic "Join first" fallback below.
                                handleResume(client,
                                    std::get<chess::net::ResumeMsg>(*msg),
                                    matches, players, daily);                            } else if (std::get_if<chess::net::RematchRequestMsg>(
                                           &*msg)) {
                                // Rematch (11.7) after the retention sweep
                                // reset the game-over seat: "Join first"
                                // would be cryptic.
                                sendTo(client, chess::net::ErrorMsg{
                                    "No game to rematch - session expired"});
                            } else {
                                sendTo(client, chess::net::ErrorMsg{"Join first"});
                            }
                            break;
                        case ClientState::Queued:
                            // PingMsg never reaches this switch (the
                            // top-level keepalive branch answers first);
                            // anything else has no meaning while queued.
                            sendTo(client, chess::net::ErrorMsg{"Waiting for match"});
                            break;
                        case ClientState::InMatch:
                        case ClientState::GameOver:
                            // Game-over seats (11.7) stay members of their
                            // finished match for the retention window: the
                            // rematch trio routes through the match, and
                            // Match::handleMessage clears anything else it
                            // refuses.
                            client.match->handleMessage(client, *msg);
                            break;
                        }
                    } else {
                        client.badMessages++;
                        LOG_WARN("Failed to deserialize message (bad " + std::to_string(client.badMessages) + "/" + std::to_string(MaxBadMessages) + ")");
                        if (client.badMessages >= MaxBadMessages) {
                            LOG_WARN("Too many bad messages, disconnecting");
                            it = disconnectClient(it, clients, selector, matchmaker, challenges, invites, players);
                            continue;
                        }
                    }
                } else {
                    it = disconnectClient(it, clients, selector, matchmaker, challenges, invites, players);
                    continue;
                }
            }
            ++it;
        }

        // Spawn the bots this pass requested (post-loop, so the pushes
        // cannot disturb an in-flight iteration). Every queued enqueue
        // resolves against whatever is waiting — its requesting human has
        // already been queued, so the pairing outcome matches the old
        // mid-loop form.
        for (const auto& [botTimeControl, botVariant] : botSpawnQueue) {
            auto botCount = std::count_if(clients.begin(), clients.end(),
                [](const auto& c) { return c->isBot; });
            if (static_cast<std::size_t>(botCount) >= config.maxBots)
                break;
            auto bot = std::make_unique<Client>();
            bot->isBot = true;
            // 17.3: bots cycle through the persona table (round-robin on
            // the spawn counter) and take its names; without personas the
            // flat Bot-N naming stays. The counter keeps counting in both
            // shapes so cycling is stable across the server's lifetime.
            ++botNameCounter;
            const BotPersona* persona = config.botPersonas.empty()
                ? nullptr
                : &config.botPersonas[(botNameCounter - 1)
                                          % config.botPersonas.size()];
            bot->name = persona ? persona->name
                                : ("Bot-" + std::to_string(botNameCounter));
            bot->state = ClientState::Queued;
            // Bots mirror the waiting human's time control (11.1) and game
            // variant (12.1: a Chess960 request pairs a Chess960 bot game).
            bot->timeControl = botTimeControl;
            bot->variant = botVariant;
            bot->lastActivity = std::chrono::steady_clock::now();
            Client* botPtr = bot.get();
            clients.push_back(std::move(bot));

            auto botPair = matchmaker.enqueue(*botPtr);
            if (botPair.has_value()) {
                auto match = startMatch(*botPair->first, *botPair->second, false, 0, {});
                chess::Color botColor = botPair->first->isBot ? chess::Color::White : chess::Color::Black;
                match->startBot(botColor,
                                persona ? persona->depth : config.botDepth,
                                config.botEnginePath,
                                persona ? persona->movetimeMs : 0,
                                persona ? persona->skill : -1);
            }
        }

        if (config.timeout > 0) {
            auto now = std::chrono::steady_clock::now();
            for (auto it = clients.begin(); it != clients.end(); ) {
                Client& client = **it;
                // Audit 1.9: the idle sweep must never kill live games.
                // Bots emit no traffic, so their timestamps went stale the
                // moment they spawned (any bot game longer than the
                // timeout dropped the bot mid-game); humans legitimately
                // sit silent while thinking. Both stay.
                if (client.isBot) {
                    client.lastActivity = now;
                    ++it;
                    continue;
                }
                if (client.state == ClientState::InMatch
                    || (client.state == ClientState::GameOver
                        && client.match != nullptr)) {
                    ++it;
                    continue;
                }
                auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - client.lastActivity).count();
                if (elapsed > config.timeout) {
                    LOG_INFO("Client idle timeout (" + std::to_string(elapsed) + "s), disconnecting");
                    it = disconnectClient(it, clients, selector, matchmaker, challenges, invites, players);
                    continue;
                }
                ++it;
            }
        }
    }

    LOG_INFO("Shutting down with " + std::to_string(clients.size()) + " client(s) connected");
    for (auto& client : clients)
        if (!client->isBot && client->socket)
            client->socket->disconnect();
    clients.clear();
    matches.clear();
    listener.close();
    return boundPort;
}

void stopServer(std::atomic<bool>& shutdownFlag)
{
    shutdownFlag.store(true, std::memory_order_relaxed);
}

} // namespace chess::server
