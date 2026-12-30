#include "lobby_screen.h"

#include "canvas_layout.h"
#include "game_screen.h"
#include "lobby_format.h"
#include "profile_screen.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "ui_helpers.h"

#include <algorithm>
#include <ctime>
#include <optional>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {

constexpr float PanelY = 40.f;
constexpr float PanelW = 880.f;
constexpr float PanelH = 560.f;
constexpr float ColumnW = 420.f;
constexpr float HeaderY = PanelY + 56.f;
constexpr float RowsY = PanelY + 84.f;
constexpr float RowH = 26.f;
constexpr float RowStep = 28.f;
constexpr float RefreshSec = 2.f;

// 19.5 chat band: 8 visible rows per table end well above it.
constexpr float ChatHeaderY = PanelY + 326.f;
constexpr float ChatLogY = PanelY + 344.f;
constexpr float ChatLogH = 90.f;
constexpr float ChatW = PanelW - 40.f;
constexpr float ChatInputY = PanelY + 438.f;
constexpr float ChatInputH = 30.f;
constexpr float ChatLineH = 17.f;

} // namespace

LobbyScreen::LobbyScreen(App& app, std::string guestName)
    : app_(app)
    , guestName_(std::move(guestName))
    , panelX_(canvas::centeredX(app.canvasWidth(), PanelW))
    , bg_(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                        sf::Vector2f(PanelW, PanelH)),
          ui::pal::bgPanel, ui::overlay::panelStroke, 1.f)
{
    title_.setText(tr("Lobby"));
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::textPrimary);

    waitingHeader_.setText(tr("Waiting players"));
    gamesHeader_.setText(tr("Live games"));
    for (auto* label : {&waitingHeader_, &gamesHeader_}) {
        label->setFontSize(ui::type::Heading);
        label->setColor(ui::pal::textSecondary);
    }

    for (auto* label : {&moreWaiting_, &moreGames_}) {
        label->setFontSize(ui::type::Caption);
        label->setColor(ui::pal::textMuted);
    }

    status_.setFontSize(ui::type::Body);
    status_.setColor(ui::pal::textSoft);

    backBtn_.setLabel(tr("Back"));
    backBtn_.setStyle(ui::buttonSecondary());
    backBtn_.setOnClick([this] { leave(); });

    // 19.4: the incoming-invite prompt row sits between the tables and the
    // status line.
    inviteLabel_.setFontSize(ui::type::Body);
    inviteLabel_.setColor(ui::pal::warnBanner);
    inviteAcceptBtn_.setLabel(tr("Accept"));
    inviteAcceptBtn_.setStyle(ui::buttonPrimary());
    inviteAcceptBtn_.setOnClick([this] { acceptInvite(); });
    inviteDeclineBtn_.setLabel(tr("Decline"));
    inviteDeclineBtn_.setStyle(ui::buttonSecondary());
    inviteDeclineBtn_.setOnClick([this] { declineInvite(); });

    // 19.5: chat band. The server echo is the only append point.
    chatHeader_.setText(tr("Lobby chat"));
    chatHeader_.setFontSize(ui::type::Heading);
    chatHeader_.setColor(ui::pal::textSecondary);
    chatLogBg_ = Panel(sf::FloatRect(sf::Vector2f(panelX_ + 20.f, ChatLogY),
                                     sf::Vector2f(ChatW, ChatLogH)),
                       ui::pal::bgDeep, ui::pal::bgElevated, 1.f);
    chatInput_.setMaxLength(chess::net::MaxLobbyChatLength);
    chatInput_.setInputMode(InputMode::Utf8);
    chatInput_.setPlaceholder(tr("Message the lobby..."));
    chatInput_.setOnCommit([this] {
        sendChat();
        // Keep focus so Enter can send several lines in a row.
    });

    layoutWidgets();
    request();
}

void LobbyScreen::relayout()
{
    panelX_ = canvas::centeredX(app_.canvasWidth(), PanelW);
    layoutWidgets();
    rebuildRows();
}

void LobbyScreen::layoutWidgets()
{
    const float leftX = panelX_ + 20.f;
    const float rightX = panelX_ + 460.f;
    bg_.setRect(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                              sf::Vector2f(PanelW, PanelH)));
    title_.setPosition({leftX, PanelY + 16.f});
    waitingHeader_.setPosition({leftX, HeaderY});
    gamesHeader_.setPosition({rightX, HeaderY});
    status_.setPosition({leftX, PanelY + PanelH - 40.f});
    inviteLabel_.setPosition({leftX, PanelY + PanelH - 80.f});
    inviteAcceptBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 300.f, PanelY + PanelH - 84.f),
        sf::Vector2f(90.f, 26.f)));
    inviteDeclineBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 200.f, PanelY + PanelH - 84.f),
        sf::Vector2f(90.f, 26.f)));
    backBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 110.f, PanelY + PanelH - 44.f),
        sf::Vector2f(90.f, 30.f)));
    chatHeader_.setPosition({leftX, ChatHeaderY});
    chatLogBg_.setRect(sf::FloatRect(sf::Vector2f(leftX, ChatLogY),
                                     sf::Vector2f(ChatW, ChatLogH)));
    chatInput_.setRect(sf::FloatRect(sf::Vector2f(leftX, ChatInputY),
                                     sf::Vector2f(ChatW, ChatInputH)));
}

void LobbyScreen::request()
{
    refreshSec_ = 0.f;
    if (app_.connection().state() != ConnectionState::Connected)
        return;
    if (!app_.connection().send(chess::net::LobbyRequestMsg{})) {
        status_.setText(tr("Connection lost - lobby not refreshed"));
        status_.setColor(ui::pal::warnBanner);
    }
}

void LobbyScreen::rebuildRows()
{
    const float leftX = panelX_ + 20.f;
    const float rightX = panelX_ + 460.f;
    waitingRows_.clear();
    gameRows_.clear();

    const std::size_t waitingVisible =
        std::min(MaxVisibleRows, waiting_.size());
    waitingRows_.reserve(waitingVisible);
    for (std::size_t i = 0; i < waitingVisible; ++i) {
        waitingRows_.emplace_back(
            sf::FloatRect(sf::Vector2f(leftX, RowsY + RowStep * i),
                          sf::Vector2f(ColumnW, RowH)),
            lobbyfmt::waitingLabel(waiting_[i]));
        waitingRows_.back().setStyle(ui::buttonRow());
        const std::size_t index = i;
        waitingRows_.back().setOnClick(
            [this, index] { pairWith(waiting_[index]); });
    }

    const std::size_t gamesVisible = std::min(MaxVisibleRows, games_.size());
    gameRows_.reserve(gamesVisible);
    for (std::size_t i = 0; i < gamesVisible; ++i) {
        gameRows_.emplace_back(
            sf::FloatRect(sf::Vector2f(rightX, RowsY + RowStep * i),
                          sf::Vector2f(ColumnW, RowH)),
            lobbyfmt::gameLabel(games_[i]));
        gameRows_.back().setStyle(ui::buttonRow());
        const std::size_t index = i;
        gameRows_.back().setOnClick(
            [this, index] { joinGame(games_[index]); });
    }

    moreWaiting_.setText(waiting_.size() > MaxVisibleRows
        ? format("+{0} more", {std::to_string(waiting_.size() - MaxVisibleRows)})
        : std::string());
    moreWaiting_.setPosition(
        {leftX, RowsY + RowStep * static_cast<float>(waitingVisible) + 3.f});
    moreGames_.setText(games_.size() > MaxVisibleRows
        ? format("+{0} more", {std::to_string(games_.size() - MaxVisibleRows)})
        : std::string());
    moreGames_.setPosition(
        {rightX, RowsY + RowStep * static_cast<float>(gamesVisible) + 3.f});
}

void LobbyScreen::pairWith(const chess::net::LobbyPlayerMsg& row)
{
    if (pairing_ || watching_)
        return;
    if (!app_.connection().send(chess::net::PairWithMsg{
            row.name, row.timeControl, row.variant, guestName_})) {
        status_.setText(tr("Connection lost - not paired"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    pairing_ = true;
    status_.setText(format("Pairing with {0}...", {row.name}));
    status_.setColor(ui::pal::textSoft);
}

void LobbyScreen::joinGame(const chess::net::LobbyGameMsg& row)
{
    if (pairing_ || watching_)
        return;
    // The White seat names the game; the server answers with the same
    // SpectateStateMsg the Watch flow uses.
    if (!app_.connection().send(chess::net::SpectateMsg{row.whiteName})) {
        status_.setText(tr("Connection lost - not watching"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    watching_ = true;
    status_.setText(format("Joining {0} vs {1}...", {row.whiteName, row.blackName}));
    status_.setColor(ui::pal::textSoft);
}

void LobbyScreen::enterGame(const chess::net::WelcomeMsg& welcome)
{
    std::optional<std::pair<double, double>> opponentRating;
    if (welcome.rated)
        opponentRating = std::make_pair(welcome.rating, welcome.deviation);
    app_.switchScreen(std::make_unique<GameScreen>(
        app_, welcome.color, welcome.opponent, opponentRating,
        welcome.rated, welcome.timeControl, welcome.resumeToken,
        welcome.startFen, welcome.arena, false, welcome.rounds,
        welcome.variant));
}

void LobbyScreen::addSystemChat(const std::string& text)
{
    chatLog_.push_back(ChatEntry{"", text, std::time(nullptr)});
    if (chatLog_.size() > MaxChatLog)
        chatLog_.erase(chatLog_.begin());
}

void LobbyScreen::sendChat()
{
    if (chatInput_.text().empty())
        return;
    const std::string text = chatInput_.text();
    chatInput_.setText("");
    // /mute stays client-local exactly like in-game chat (11.8).
    if (auto feedback = chatRunCommand(app_.config(), text)) {
        addSystemChat(*feedback);
        return;
    }
    if (!app_.connection().send(chess::net::LobbyChatMsg{text, guestName_})) {
        status_.setText(tr("Connection lost - chat not sent"));
        status_.setColor(ui::pal::warnBanner);
    }
}

void LobbyScreen::acceptInvite()
{
    if (!invite_.has_value())
        return;
    const std::string from = invite_->from;
    if (!app_.connection().send(chess::net::InviteAcceptMsg{
            from, guestName_})) {
        status_.setText(tr("Connection lost - invite not accepted"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    invite_.reset();
    status_.setText(format("Accepting invite from {0}...", {from}));
}

void LobbyScreen::declineInvite()
{
    if (!invite_.has_value())
        return;
    const std::string from = invite_->from;
    app_.connection().send(chess::net::InviteDeclineMsg{from, guestName_});
    invite_.reset();
    status_.setText(format("Invite from {0} declined", {from}));
    status_.setColor(ui::pal::textSoft);
}

void LobbyScreen::leave()
{
    // Browse-only link (audit 9.4): it dies with the screen.
    app_.connection().disconnect();
    app_.goHome();
}

void LobbyScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (chatInput_.isFocused()) {
            if (kp->code == sf::Keyboard::Key::Escape) {
                chatInput_.setFocused(false);
                return;
            }
            if (chatInput_.handleEvent(*kp, {0.f, 0.f})) return;
            return;
        }
        if (kp->code == sf::Keyboard::Key::Escape) {
            leave();
            return;
        }
    }

    if (const auto* te = event.getIf<sf::Event::TextEntered>()) {
        if (chatInput_.handleEvent(*te, {0.f, 0.f})) return;
    }

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);
    else if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left
            && chatInput_.handleEvent(event, local))
            return;
    }

    // 19.3: right-click a waiting player opens their profile (left-click
    // keeps its pairing meaning).
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Right) {
            for (std::size_t i = 0; i < waitingRows_.size()
                    && i < waiting_.size(); ++i) {
                if (waitingRows_[i].rect().contains(local)) {
                    app_.pushScreen(std::make_unique<ProfileScreen>(
                        app_, waiting_[i].name));
                    return;
                }
            }
        }
    }

    for (auto& row : waitingRows_)
        if (row.handleEvent(event, local)) return;
    for (auto& row : gameRows_)
        if (row.handleEvent(event, local)) return;
    if (invite_.has_value()) {
        if (inviteAcceptBtn_.handleEvent(event, local)) return;
        if (inviteDeclineBtn_.handleEvent(event, local)) return;
    }
    backBtn_.handleEvent(event, local);
}

void LobbyScreen::update(float dtSec)
{
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();

        if (auto* list = std::get_if<chess::net::LobbyListMsg>(&msg)) {
            waiting_ = std::move(list->waiting);
            games_ = std::move(list->games);
            pairing_ = false;
            watching_ = false;
            status_.setText("");
            rebuildRows();
            continue;
        }
        if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            enterGame(*welcome);
            return;
        }
        if (auto* snapshot =
                std::get_if<chess::net::SpectateStateMsg>(&msg)) {
            app_.switchScreen(std::make_unique<GameScreen>(app_, *snapshot));
            return;
        }
        if (auto* invite =
                std::get_if<chess::net::ServerInviteMsg>(&msg)) {
            invite_ = *invite;
            inviteAge_ = 0.f;
            pairing_ = false;
            watching_ = false;
            inviteLabel_.setText(format("{0} invites you ({1})",
                {invite->from,
                 lobbyfmt::terms(invite->timeControl, invite->variant)}));
            status_.setText("");
            status_.setColor(ui::pal::textSoft);
            continue;
        }
        if (auto* declined =
                std::get_if<chess::net::InviteDeclinedMsg>(&msg)) {
            // Either our invite was declined or the inviter withdrew the
            // prompt's own invite; both clear the matching prompt.
            if (invite_.has_value()
                && invite_->from == declined->from)
                invite_.reset();
            status_.setText(format("{0} declined", {declined->from}));
            status_.setColor(ui::pal::textSoft);
            continue;
        }
        if (auto* line =
                std::get_if<chess::net::LobbyChatBroadcastMsg>(&msg)) {
            // 19.5: a muted name simply never joins this client's log; the
            // server and every other client are unaffected.
            if (!chatIsMuted(chatMutedFromConfig(app_.config()), line->name)) {
                chatLog_.push_back(ChatEntry{
                    line->name, line->text, std::time(nullptr)});
                if (chatLog_.size() > MaxChatLog)
                    chatLog_.erase(chatLog_.begin());
            }
            continue;
        }
        if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            pairing_ = false;
            watching_ = false;
            invite_.reset();
            status_.setText(err->message);
            status_.setColor(ui::pal::warnBanner);
            continue;
        }
    }

    if (app_.connection().state() != ConnectionState::Connected
        && app_.connection().state() != ConnectionState::Connecting) {
        status_.setText(app_.connection().error().empty()
            ? tr("Connection lost")
            : format("Connection lost - {0}", {app_.connection().error()}));
        status_.setColor(ui::pal::warnBanner);
    }

    if (invite_.has_value()) {
        inviteAge_ += dtSec;
        if (inviteAge_ >= 60.f)
            invite_.reset();
    }

    refreshSec_ += dtSec;
    chatInput_.update(dtSec);
    if (refreshSec_ >= RefreshSec && !pairing_ && !watching_)
        request();
}

void LobbyScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    bg_.draw(window);
    title_.draw(window, font);
    waitingHeader_.draw(window, font);
    gamesHeader_.draw(window, font);

    for (auto& row : waitingRows_) row.draw(window, font);
    for (auto& row : gameRows_) row.draw(window, font);

    moreWaiting_.draw(window, font);
    moreGames_.draw(window, font);

    // 19.5 chat band: dim time tag, colored sender, gray text (the 11.8
    // three-part shape, reused via the pure chat helpers).
    chatHeader_.draw(window, font);
    chatLogBg_.draw(window);
    const float logTop = ChatLogY;
    const float logBottom = ChatLogY + ChatLogH;
    const int maxLines = static_cast<int>((logBottom - logTop) / ChatLineH);
    int start = static_cast<int>(chatLog_.size()) - maxLines;
    if (start < 0) start = 0;
    float y = logTop + 2.f;
    for (int i = start; i < static_cast<int>(chatLog_.size()); ++i) {
        if (y + ChatLineH > logBottom) break;
        const ChatEntry& entry = chatLog_[i];
        const float left = panelX_ + 24.f;
        const float right = panelX_ + 20.f + ChatW - 4.f;
        const auto fits = [&](float x, const std::string& text) {
            return safeTruncate(text, chatMaxChars(right - x));
        };

        ui::ScaledText timeTag(font, "[" + chatTimestamp(entry.epochSec) + "] ", 13);
        timeTag.setFillColor(ui::pal::textGhost);
        timeTag.setPosition({left, y});
        timeTag.draw(window);

        float x = left + timeTag.getLocalBounds().size.x;
        if (entry.name.empty()) {
            ui::ScaledText line(font, fits(x, entry.text), 13);
            line.setFillColor(ui::pal::textSoft);
            line.setPosition({x, y});
            line.draw(window);
        } else {
            ui::ScaledText namePart(font, entry.name + ": ", 13);
            namePart.setFillColor(entry.name == guestName_
                ? ui::pal::goldChatSelf : chatNameColor(entry.name));
            namePart.setPosition({x, y});
            namePart.draw(window);

            ui::ScaledText line(font, fits(x + namePart.getLocalBounds().size.x,
                                     entry.text), 13);
            line.setFillColor(ui::pal::textSecondary);
            line.setPosition({x + namePart.getLocalBounds().size.x, y});
            line.draw(window);
        }
        y += ChatLineH;
    }
    chatInput_.draw(window, font);

    status_.draw(window, font);
    if (invite_.has_value()) {
        inviteLabel_.draw(window, font);
        inviteAcceptBtn_.draw(window, font);
        inviteDeclineBtn_.draw(window, font);
    }
    backBtn_.draw(window, font);
}

} // namespace chess::client
