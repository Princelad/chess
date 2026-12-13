#pragma once

#include "app.h"
#include "screens/game_screen.h"

#include <chess/net/messages.h>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace chess::client {

// Audit 9.2: screens reachable over a live connection that do NOT own the
// rematch conversation (Analysis and Report, pushed from GameOverScreen)
// must still pump the link — the heartbeat, the pong bookkeeping and every
// message read all ride poll(), and the arena's GameOver pass re-pairs
// idle seats ~1 s after a game ends, so a pairing WelcomeMsg can be in
// flight the moment these screens open. A screen that never pumps strands
// the socket: the pairing is never consumed and the opponent is left in a
// phantom game.
//
// Audit 13: the drain used to stop at the first message the caller did not
// own and unread it back onto the inbox front, so that same message was
// re-read every frame and everything behind it starved forever — an arena
// TournamentStateMsg in front of a pairing WelcomeMsg left the opponent in
// a phantom game, and an explorer reply never arrived. Drain the whole
// batch, then hand the unclaimed messages back in their original order.
//
// A WelcomeMsg is the handover: `onWelcome` runs it (the screen switch) and
// the drain stops — nothing of the caller may touch the screen afterwards.
inline bool drainPairing(Connection& connection,
    const std::function<void(const chess::net::WelcomeMsg&)>& onWelcome,
    const std::function<void(const chess::net::ProfileMsg&)>& onProfile,
    const std::function<bool(const chess::net::ServerMessage&)>& extra = {})
{
    std::vector<chess::net::ServerMessage> unowned;
    bool handover = false;
    while (connection.hasMessages()) {
        auto msg = connection.nextMessage();
        if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            onWelcome(*welcome);
            handover = true;
            break;
        }
        if (auto* profile = std::get_if<chess::net::ProfileMsg>(&msg)) {
            onProfile(*profile);
            continue;
        }
        if (extra && extra(msg))
            continue;
        unowned.push_back(std::move(msg));
    }
    // unreadMessage pushes to the front: restore backwards to keep order.
    for (auto it = unowned.rbegin(); it != unowned.rend(); ++it)
        connection.unreadMessage(std::move(*it));
    return handover;
}

inline bool pumpPairing(App& app,
    const std::function<bool(const chess::net::ServerMessage&)>& extra = {})
{
    app.connection().poll();
    return drainPairing(app.connection(),
        [&app](const chess::net::WelcomeMsg& welcome) {
            std::optional<std::pair<double, double>> opponentRating;
            if (welcome.rated)
                opponentRating = std::make_pair(welcome.rating,
                                                welcome.deviation);
            app.switchScreen(std::make_unique<GameScreen>(
                app, welcome.color, welcome.opponent, opponentRating,
                welcome.rated, welcome.timeControl, welcome.resumeToken,
                welcome.startFen, welcome.arena, false, welcome.rounds,
                welcome.variant));
        },
        [&app](const chess::net::ProfileMsg& profile) {
            app.setProfile(profile);
        },
        extra);
}

// Audit 10.2: a screen pushed over the LIVE match link (the game-over
// screen's "Match archive") may find the rematch conversation arriving
// while it is open. Those messages belong to GameOverScreen, not to the
// pushed screen: hand them back through unreadMessage so the result screen
// still owns the offer/decline state when the user returns.
inline bool isRematchConversation(const chess::net::ServerMessage& msg)
{
    return std::holds_alternative<chess::net::ServerRematchRequestMsg>(msg)
        || std::holds_alternative<chess::net::ServerRematchDeclineMsg>(msg);
}

} // namespace chess::client
