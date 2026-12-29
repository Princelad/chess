#pragma once

#include "board_layout.h"
#include "widgets/move_navigator.h"
#include "widgets/player_card.h"
#include "widgets/panel.h"
#include "widgets/label.h"
#include "eco.h"
#include <chess/move.h>
#include <chess/types.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chess::client {

class App;

class Hud {
public:
    // 15.1: the Hud is a pure consumer of the shared board composer — it
    // owns no rect math, it reads the card-stack rows the composer lays
    // out for the screen.
    Hud(App& app, const layout::BoardLayout& panelLayout);
    // Adaptive canvas: adopt recomposed panel geometry (no state reset).
    void relayout(const layout::BoardLayout& panelLayout);

    void setGame(const Board& initialBoard, std::vector<chess::Move> moves,
                 std::vector<std::string> sans);
    void appendMove(const chess::Move& move, const std::string& san);
    MoveNavigator& navigator() { return navigator_; }

    void setInfo(const std::string& opponentName, Color myColor,
                 bool myTurn, bool gameOver);
    void setRatings(std::optional<std::pair<double, double>> local,
                    std::optional<std::pair<double, double>> opponent);
    // Spectator view (12.4): both name cards speak in seat names (no
    // "You"/turn ownership) and the watcher count annotates the white
    // card. ratingsSuffix reuse: localRating_ renders on the WHITE card
    // and opponentRating_ on the BLACK one — the screen maps both seats
    // accordingly.
    void setSpectatorMode(bool on) { spectatorMode_ = on; }
    void setSpectatorNames(const std::string& whiteName,
                           const std::string& blackName)
    {
        spectatorWhite_ = whiteName;
        spectatorBlack_ = blackName;
    }
    void setWatcherCount(int count)
    {
        watcherCount_ = count > 0 ? count : 0;
    }
    void setWatcherNames(std::vector<std::string> names)
    {
        watcherNames_ = std::move(names);
    }
    // 20.4: spectator variant tag on the Moves header row (empty = standard).
    void setVariantLabel(std::string label)
    {
        variantLabel_.setText(std::move(label));
    }
    // Re-sync point from the (authoritative) server: `sideToMove` now owns
    // `sideRemainingMs` (11.1). Unlimited games feed 0, which disables the
    // display until the first clocked sync arrives.
    void syncClocks(Color sideToMove, std::int64_t sideRemainingMs);
    // Full-resync shape for a token resume (11.2): both figures sampled at
    // one instant plus the side that is on the move.
    void syncClocks(std::int64_t whiteRemainingMs, std::int64_t blackRemainingMs,
                    Color sideToMove);
    void setStatus(const std::string& msg, float duration);
    void setGameOver(bool gameOver) { gameOver_ = gameOver; }
    // 15.2 state affordances: opponent presence (link icon; 0 none,
    // 1 connected, 2 away) and the queued-premove badge on the own card.
    void setOpponentConnection(int state) { opponentConnection_ = state; }
    void setOpponentThinking(bool thinking) { opponentThinking_ = thinking; }
    void setPremoveVisible(bool visible) { premovePending_ = visible; }
    // Crazyhouse (20.3): captured pieces live in the pockets, so the card's
    // captured row and material diff would duplicate (and mis-count) them.
    void setPocketMode(bool on) { pocketMode_ = on; }
    void handleScroll(float delta) { navigator_.handleScroll(delta); }
    void update(float dtSec);
    void draw(sf::RenderWindow& window, const sf::Font& font);

    float contentBottom() const;
    float moveListBottom() const;

private:
    // Current shown remaining of one side, honoring local ticking since the
    // last server sync for the side on the move.
    double shownRemainingMs(Color side) const;
    // Re-runs the ECO prefix-match (11.5) over the SAN history; called
    // wherever the move list changes (setGame / appendMove).
    void refreshOpening();

    App& app_;
    layout::BoardLayout panel_;

    std::string opponentName_;
    std::optional<std::pair<double, double>> localRating_;
    std::optional<std::pair<double, double>> opponentRating_;
    Color myColor_ = Color::White;
    bool myTurn_ = false;
    bool gameOver_ = false;

    // Spectator view (12.4).
    bool spectatorMode_ = false;
    std::string spectatorWhite_;
    std::string spectatorBlack_;
    int watcherCount_ = 0;
    std::vector<std::string> watcherNames_;

    // 15.2 card affordances.
    int opponentConnection_ = 0; // Link icon: 0 none / 1 connected / 2 away
    bool opponentThinking_ = false;
    bool premovePending_ = false;
    bool pocketMode_ = false;

    // 15.2: the player card widget renders both seats (spectator mode
    // speaks in seat names; local mode wraps opponent/local).
    PlayerCard opponentCard_;
    PlayerCard localCard_;

    // Chess clocks (11.1). remainingMs_[0]=White, [1]=Black, values sampled
    // at the last server move; the side on the move ticks locally in
    // update() between syncs. Infinite clocks stay disabled.
    bool clocksOn_ = false;
    Color clockTurn_ = Color::White;
    std::array<double, 2> remainingMs_ = {0.0, 0.0};
    double sinceSyncSec_ = 0.f;

    MoveNavigator navigator_;

    std::string statusMsg_;
    float statusTimer_ = 0.f;

    // Opening name (11.5), recomputed from the SAN history; empty label
    // when the position does not name a known line.
    std::optional<Opening> opening_;
    Label openingLabel_;
    Label variantLabel_;

    Label statusLabel_;
    Label headerLabel_;
};

} // namespace chess::client