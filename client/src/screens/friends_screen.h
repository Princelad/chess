#pragma once

#include "app.h"
#include "widgets/button.h"
#include "widgets/label.h"
#include "widgets/panel.h"
#include "widgets/text_field.h"

#include <chess/net/messages.h>

#include <cstddef>
#include <string>
#include <vector>

namespace chess::client {

// Friends panel (19.2): account friend list with online-first rows, an
// add-by-name field, and accept/decline/remove/watch/challenge for the
// selected row. Runs on the connect flow's browse-only link; Esc drops it
// (audit 9.4). The list re-requests itself on every FriendNoticeMsg.
class FriendsScreen : public Screen {
public:
    // guestName feeds the challenge hand-off (accounts keep their login
    // name server-side).
    FriendsScreen(App& app, std::string guestName);

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    static constexpr std::size_t MaxVisibleRows = 10;

    void request();
    void layoutWidgets();
    void rebuildRows();
    void refreshActions();
    void addFriend();
    void sendVerb(const chess::net::ClientMessage& msg);
    const chess::net::FriendEntryMsg* selectedFriend() const;
    void watchSelected();
    void challengeSelected();
    void enterGame(const chess::net::WelcomeMsg& welcome);
    void leaveScreen();

    App& app_;
    std::string guestName_;
    float panelX_ = 140.f;
    std::vector<chess::net::FriendEntryMsg> friends_;
    std::size_t topRow_ = 0;
    long selected_ = -1;
    bool watching_ = false;

    Panel bg_;
    Label title_;
    Label status_;
    Label moreLabel_;
    TextField addField_;
    Button addBtn_;
    Button acceptBtn_;
    Button declineBtn_;
    Button removeBtn_;
    Button watchBtn_;
    Button challengeBtn_;
    Button profileBtn_;
    Button backBtn_;
    std::vector<Button> rowButtons_;
};

} // namespace chess::client
