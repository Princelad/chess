#pragma once

#include "app.h"
#include "widgets/button.h"
#include "widgets/label.h"
#include "widgets/panel.h"
#include <chess/net/messages.h>

#include <string>
#include <vector>

namespace chess::client {

// Arena tournament lobby (12.3): joins the arena for one time-control/
// variant pair on entry (idempotent for a returning member), shows the
// live standings broadcast, and hands this seat over to GameScreen when
// the server's pairing WelcomeMsg arrives. Pure-per-screen logic — the
// scoring/pairing rules live server-side (Tournament), so nothing here is
// worth unit testing.
class TournamentLobbyScreen : public Screen {
public:
    // joinName: guest join name (accounts ignore it server-side; empty is
    // fine for them, as app_.lastName() covers guests). rounds: 0 = arena
    // (each member plays `roundsTarget` games), 3/5/7 = Swiss (18.3).
    TournamentLobbyScreen(App& app, std::string timeControl,
                          std::string variant, std::string joinName = {},
                          int rounds = 0);

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    void sendJoin();
    void leave();
    void enterGame(const chess::net::WelcomeMsg& welcome);
    void layoutWidgets();
    void rebuildRows();
    void layoutRows();
    // 18.3: mode/rounds cyclers only while the join window is open.
    void setMode(int rounds);
    void refreshCyclers();

    App& app_;
    float offsetX_ = 0.f;
    std::string timeControl_;
    std::string variant_;
    std::string joinName_;
    bool joinSent_ = false;
    // 0 = arena, 3/5/7 = Swiss rounds (18.3).
    int rounds_ = 0;

    // Latest snapshot from TournamentStateMsg.
    std::vector<chess::net::TournamentRowMsg> rows_;
    int phase_ = 0; // 0 = running, 1 = ended
    int roundsTarget_ = 0;
    int mode_ = 0;  // 0 = arena, 1 = Swiss
    int round_ = 0; // 0 = join window, else 1..N

    // One label per rendered cell, rebuilt per snapshot: name, points and
    // the W-L-D column of each row plus the table header.
    struct RowWidgets {
        Label name;
        Label points;
        Label record;
    };
    std::vector<RowWidgets> rowWidgets_;
    Label title_;
    Label subtitle_;
    Label headerName_;
    Label headerPoints_;
    Label headerRecord_;
    // 15.6: the standings table got the list screens' Panel chrome and
    // zebra rows (pal::rowStripe, same recipe as the 15.3 navigator).
    Panel tablePanel_;
    // Audit 8.2: "+N more entrants" under a truncated standings table.
    Label moreLabel_;
    Label statusLabel_;
    Label resultLabel_;
    Button modeBtn_;
    Button roundsBtn_;
    Button leaveBtn_;
};

} // namespace chess::client
