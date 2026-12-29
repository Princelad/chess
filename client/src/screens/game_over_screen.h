#pragma once

#include "app.h"
#include "widgets/button.h"
#include "widgets/label.h"
#include "widgets/panel.h"
#include <chess/board.h>
#include <chess/move.h>
#include <chess/net/messages.h>

#include <string>
#include <vector>

namespace chess::client {

class GameOverScreen : public Screen {
public:
    GameOverScreen(App& app,
                   net::GameResult result,
                   net::GameOverReason reason,
                   Board initialBoard,
                   std::vector<chess::Move> moves,
                   std::vector<std::string> sanMoves,
                   bool arena = false,
                   const std::string& arenaTimeControl = {},
                   const std::string& arenaVariant = {},
                   int arenaRounds = 0,
                   const std::string& opponentName = {});
    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    // Rematch (11.7) lifecycle from this seat's side:
    // Idle     — nothing on the table; the Rematch button is live.
    // Sent     — our offer is out, waiting for the opponent to answer.
    // Offered  — the opponent's offer is on screen; accept/decline live.
    enum class RematchPhase { Idle, Sent, Offered };

    void activateRematch();
    void activateMenu();
    void activateArchive();
    // 19.3: the opponent's read-only profile over the live match link.
    void activateProfile();
    // 23.5: fair-play report of the opponent over the live match link.
    void activateReportPlayer();
    void cycleReportReason();
    void updateReportReasonLabel();
    void activateAnalyze();
    // 16.3: opens the engine-evaluated game report on this finished game.
    void activateReport();
    // Arena games (12.3) run their own post-game flow: the rematch button
    // becomes the return-to-the-lobby switch (the lobby re-affirms the
    // membership and shows the standings; the next pairing arrives there.
    void activateArenaLobby();
    void acceptRematch();
    void declineRematch();
    void cycleFocus();
    void layoutWidgets();
    void setStatusText(const std::string& text);
    void enterIdleRematch(const std::string& note);

    App& app_;
    std::string resultText_;
    std::string reasonText_;
    Board initialBoard_;
    std::vector<chess::Move> moves_;
    std::vector<std::string> sanMoves_;
    RematchPhase rematchPhase_ = RematchPhase::Idle;
    // Arena game (12.3): true when the finished game was a tournament
    // pairing; its tc/variant re-enter the lobby.
    bool arena_ = false;
    std::string arenaTimeControl_;
    std::string arenaVariant_;
    int arenaRounds_ = 0;
    std::string opponentName_;

    Button rematchBtn_;
    Button offerAcceptBtn_;
    Button offerDeclineBtn_;
    Button archiveBtn_;
    Button profileBtn_;
    Button reportReasonBtn_;
    Button reportPlayerBtn_;
    Button analyzeBtn_;
    Button reportBtn_;
    Button menuBtn_;
    Label resultLabel_;
    Label reasonLabel_;
    Label statusLabel_;
    Label hint_;
    // 15.6: a rounded card backs the whole result stack, matching the
    // list screens' Panel chrome (bgPanel + panel stroke).
    Panel backdrop_;
    int focus_ = 0;
    int reportReason_ = 0;
};

} // namespace chess::client
