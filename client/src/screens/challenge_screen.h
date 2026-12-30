#pragma once

#include "app.h"
#include "widgets/button.h"
#include "widgets/label.h"
#include "widgets/text_field.h"
#include <chess/net/messages.h>

#include <string>

namespace chess::client {

// Private challenge screen (18.1): create a "play a friend" code with the
// chosen time control / variant / seat, or join one by code. The
// connection is opened by the connect flow before this screen appears; a
// pairing WelcomeMsg hands the seat to GameScreen, Esc disconnects home.
class ChallengeScreen : public Screen {
public:
    // guestName: payload name for guest connections (accounts keep their
    // login name server-side).
    ChallengeScreen(App& app, std::string timeControl, std::string variant,
                    std::string guestName);

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    void createChallenge();
    void joinChallenge();
    void cancelChallenge();
    void leave();
    void enterGame(const chess::net::WelcomeMsg& welcome);
    void cycleTimeControl();
    void cycleVariant();
    void cycleColor();
    void updateLabels();
    void layoutWidgets();

    App& app_;
    float offsetX_ = 0.f;
    std::string timeControl_;
    std::string variant_;
    std::string guestName_;
    std::size_t tcIndex_ = 0;
    std::size_t variantIndex_ = 0;
    int colorIndex_ = 2; // 0 = White, 1 = Black, 2 = random
    // Non-empty while waiting for someone to accept our code.
    std::string code_;

    Label title_;
    Label hint_;
    Label status_;
    Label codeLabel_;
    Label tcLabel_;
    Label variantLabel_;
    Label colorLabel_;
    Label joinLabel_;
    Button tcBtn_;
    Button variantBtn_;
    Button colorBtn_;
    Button createBtn_;
    Button joinBtn_;
    Button copyBtn_;
    Button cancelBtn_;
    TextField joinField_;
};

} // namespace chess::client
