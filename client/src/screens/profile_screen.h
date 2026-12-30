#pragma once

#include "app.h"
#include "widgets/button.h"
#include "widgets/label.h"
#include "widgets/panel.h"

#include <string>

namespace chess::client {

// Read-only public profile (19.3): per-class ratings, record, presence,
// friendship state and recent games. Pushed over the opener's browse link,
// so leaving is goBack() and never disconnects.
class ProfileScreen : public Screen {
public:
    ProfileScreen(App& app, std::string playerName);

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    enum class Phase { Busy, Loaded, Failed };

    void request();
    void apply(const chess::net::PlayerProfileMsg& profile);
    void invite();
    void report();
    void cycleReportReason();
    void updateReportReasonLabel();
    void leave();
    void layoutWidgets();

    App& app_;
    std::string playerName_;
    float panelX_ = 170.f;
    Phase phase_ = Phase::Busy;
    std::vector<chess::net::ProfileClassRowMsg> classes_;
    std::vector<chess::net::ArchiveEntryMsg> recentGames_;
    // 19.3: recent-game row hitboxes (rebuilt every draw) open the archive
    // viewer on that game.
    std::vector<std::pair<sf::FloatRect, std::int64_t>> gameHits_;

    Panel bg_;
    Label title_;
    Label subtitle_;
    Label status_;
    Label classesHeader_;
    Label classesLabel_;
    Label gamesHeader_;
    Label gamesLabel_;
    Button okBtn_;
    // 19.4: invite an online account on the persisted TC/variant.
    Button inviteBtn_;
    // 23.5: report this profile over the opener's live link.
    Button reportReasonBtn_;
    Button reportBtn_;
    int reportReason_ = 0;
    bool reportable_ = false;
    bool reportSent_ = false;
    bool inviteSent_ = false;
    bool inviteable_ = false;
};

} // namespace chess::client
