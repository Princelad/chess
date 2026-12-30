#pragma once

#include "app.h"
#include "chat_log.h"
#include "widgets/button.h"
#include "widgets/label.h"
#include "widgets/panel.h"
#include "widgets/text_field.h"
#include <chess/net/messages.h>
#include <chess/net/protocol.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace chess::client {

// Open-game browser (18.2): a read-only lobby snapshot refreshed every 2 s
// over the browse-only connection. A waiting-row click asks for a directed
// pairing; a game-row click binds as a spectator. Esc drops the connection
// and goes home (audit 9.4: a browse-only link dies with its screen).
class LobbyScreen : public Screen {
public:
    // guestName: payload name for guest connections (accounts keep their
    // login name server-side).
    LobbyScreen(App& app, std::string guestName);

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    static constexpr std::size_t MaxVisibleRows = 8;
    static constexpr std::size_t MaxChatLog = 50;
    void request();
    void layoutWidgets();
    void rebuildRows();
    void pairWith(const chess::net::LobbyPlayerMsg& row);
    void joinGame(const chess::net::LobbyGameMsg& row);
    void enterGame(const chess::net::WelcomeMsg& welcome);
    void sendChat();
    void addSystemChat(const std::string& text);
    void acceptInvite();
    void declineInvite();
    void leave();

    App& app_;
    std::string guestName_;
    float panelX_ = 40.f;
    std::vector<chess::net::LobbyPlayerMsg> waiting_;
    std::vector<chess::net::LobbyGameMsg> games_;
    bool pairing_ = false;
    bool watching_ = false;
    float refreshSec_ = 0.f;
    // 19.4: the incoming invite on screen (60 s server lifetime; the local
    // copy expires on the same clock so a dead prompt never lingers).
    std::optional<chess::net::ServerInviteMsg> invite_;
    float inviteAge_ = 0.f;

    Panel bg_;
    Label title_;
    Label waitingHeader_;
    Label gamesHeader_;
    Label moreWaiting_;
    Label moreGames_;
    Label status_;
    Label inviteLabel_;
    Button inviteAcceptBtn_;
    Button inviteDeclineBtn_;
    Button backBtn_;
    std::vector<Button> waitingRows_;
    std::vector<Button> gameRows_;

    // 19.5: the lobby chat band under the two tables. Lines arrive as the
    // server's echo (the client never logs its own send); /mute stays local.
    Label chatHeader_;
    Panel chatLogBg_;
    TextField chatInput_;
    std::vector<ChatEntry> chatLog_;
};

} // namespace chess::client
