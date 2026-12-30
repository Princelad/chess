#include "friends_screen.h"

#include "avatars.h"
#include "canvas_layout.h"
#include "challenge_screen.h"
#include "game_screen.h"
#include "profile_screen.h"
#include "ui/strings.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {

constexpr float PanelY = 40.f;
constexpr float PanelW = 680.f;
constexpr float PanelH = 560.f;
constexpr float RowH = 28.f;
constexpr float RowStep = 30.f;
constexpr float RowsY = PanelY + 124.f;
constexpr float ActionsY = PanelY + 500.f;

std::string rowLabel(const chess::net::FriendEntryMsg& friend_)
{
    std::string out = friend_.online ? tr("[online]") : tr("[offline]");
    out += "  " + friend_.name;
    out += "    " + std::to_string(std::lround(friend_.rating));
    if (friend_.status == 1)
        out += "    " + tr("wants to be friends");
    else if (friend_.status == 2)
        out += "    " + tr("request sent");
    return out;
}

} // namespace

FriendsScreen::FriendsScreen(App& app, std::string guestName)
    : app_(app)
    , guestName_(std::move(guestName))
    , panelX_(canvas::centeredX(app.canvasWidth(), PanelW))
    , bg_(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                        sf::Vector2f(PanelW, PanelH)),
          ui::pal::bgPanel, ui::overlay::panelStroke, 1.f)
{
    title_.setText(tr("Friends"));
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::textPrimary);

    status_.setFontSize(ui::type::Body);
    status_.setColor(ui::pal::textSoft);

    moreLabel_.setFontSize(ui::type::Caption);
    moreLabel_.setColor(ui::pal::textMuted);

    addField_.setPlaceholder(tr("Account name"));
    addField_.setOnCommit([this] { addFriend(); });

    addBtn_.setLabel(tr("Add"));
    addBtn_.setStyle(ui::buttonPrimary());
    addBtn_.setOnClick([this] { addFriend(); });

    acceptBtn_.setLabel(tr("Accept"));
    acceptBtn_.setStyle(ui::buttonPrimary());
    acceptBtn_.setOnClick([this] {
        if (const auto* f = selectedFriend())
            sendVerb(chess::net::FriendAcceptMsg{f->name});
    });

    declineBtn_.setLabel(tr("Decline"));
    declineBtn_.setStyle(ui::buttonSecondary());
    declineBtn_.setOnClick([this] {
        if (const auto* f = selectedFriend())
            sendVerb(chess::net::FriendDeclineMsg{f->name});
    });

    removeBtn_.setLabel(tr("Remove"));
    removeBtn_.setStyle(ui::buttonDanger());
    removeBtn_.setOnClick([this] {
        if (const auto* f = selectedFriend())
            sendVerb(chess::net::FriendRemoveMsg{f->name});
    });

    watchBtn_.setLabel(tr("Watch"));
    watchBtn_.setStyle(ui::buttonSecondary());
    watchBtn_.setOnClick([this] { watchSelected(); });

    challengeBtn_.setLabel(tr("Challenge"));
    challengeBtn_.setStyle(ui::buttonSecondary());
    challengeBtn_.setOnClick([this] { challengeSelected(); });

    profileBtn_.setLabel(tr("Profile"));
    profileBtn_.setStyle(ui::buttonSecondary());
    profileBtn_.setOnClick([this] {
        if (const auto* f = selectedFriend())
            app_.pushScreen(std::make_unique<ProfileScreen>(app_, f->name));
    });

    backBtn_.setLabel(tr("Back"));
    backBtn_.setStyle(ui::buttonSecondary());
    backBtn_.setOnClick([this] { leaveScreen(); });

    layoutWidgets();
    rebuildRows();
    request();
}

void FriendsScreen::relayout()
{
    panelX_ = canvas::centeredX(app_.canvasWidth(), PanelW);
    layoutWidgets();
    rebuildRows();
}

void FriendsScreen::layoutWidgets()
{
    const float leftX = panelX_ + 20.f;
    bg_.setRect(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                              sf::Vector2f(PanelW, PanelH)));
    title_.setPosition({leftX, PanelY + 16.f});
    status_.setPosition({leftX, PanelY + 92.f});
    addField_.setRect(sf::FloatRect(
        sf::Vector2f(leftX, PanelY + 52.f), sf::Vector2f(320.f, 34.f)));
    addBtn_.setRect(sf::FloatRect(
        sf::Vector2f(leftX + 330.f, PanelY + 52.f),
        sf::Vector2f(90.f, 34.f)));
    const float actions[7] = {0.f, 100.f, 200.f, 300.f, 400.f, 500.f, 580.f};
    Button* row[] = {&acceptBtn_, &declineBtn_, &removeBtn_, &watchBtn_,
                     &challengeBtn_, &profileBtn_, &backBtn_};
    for (int i = 0; i < 7; ++i) {
        if (row[i] == nullptr)
            continue;
        row[i]->setRect(sf::FloatRect(
            sf::Vector2f(leftX + actions[i], ActionsY),
            sf::Vector2f(i == 6 ? 80.f : (i == 5 ? 70.f : 90.f), 32.f)));
    }
}

void FriendsScreen::request()
{
    if (app_.connection().state() != ConnectionState::Connected)
        return;
    if (!app_.connection().send(chess::net::FriendListRequestMsg{}))
        status_.setText(tr("Connection lost - friends not refreshed"));
}

void FriendsScreen::rebuildRows()
{
    const float leftX = panelX_ + 20.f;
    rowButtons_.clear();
    if (friends_.empty()) {
        status_.setText(tr("No friends yet. Add an account by name above."));
        moreLabel_.setText("");
        refreshActions();
        return;
    }
    if (selected_ >= static_cast<long>(friends_.size()))
        selected_ = static_cast<long>(friends_.size()) - 1;
    if (topRow_ >= friends_.size())
        topRow_ = friends_.size() > MaxVisibleRows
            ? friends_.size() - MaxVisibleRows : 0;

    const std::size_t visible = std::min<std::size_t>(
        MaxVisibleRows, friends_.size() - topRow_);
    rowButtons_.reserve(visible);
    for (std::size_t i = topRow_; i < topRow_ + visible; ++i) {
        rowButtons_.emplace_back(
            sf::FloatRect(sf::Vector2f(leftX, RowsY
                    + RowStep * static_cast<float>(i - topRow_)),
                sf::Vector2f(PanelW - 40.f, RowH)),
            rowLabel(friends_[i]));
        Button& row = rowButtons_.back();
        row.setStyle(static_cast<long>(i) == selected_
            ? ui::buttonRowSelected() : ui::buttonRow());
        const std::size_t index = i;
        // Restyle in place: rebuildRows() from a row's own click would
        // destroy the Button mid-handler.
        row.setOnClick([this, index] {
            selected_ = static_cast<long>(index);
            for (std::size_t r = 0; r < rowButtons_.size(); ++r)
                rowButtons_[r].setStyle(topRow_ + r == index
                    ? ui::buttonRowSelected() : ui::buttonRow());
            refreshActions();
        });
    }

    moreLabel_.setText(friends_.size() > MaxVisibleRows
        ? format("+{0} more (scroll with the arrow keys)",
            {std::to_string(friends_.size() - MaxVisibleRows)})
        : std::string());
    moreLabel_.setPosition(
        {leftX, RowsY + RowStep * static_cast<float>(visible) + 3.f});
    refreshActions();
}

void FriendsScreen::refreshActions()
{
    const auto* f = selectedFriend();
    acceptBtn_.setEnabled(f != nullptr && f->status == 1);
    declineBtn_.setEnabled(f != nullptr && f->status == 1);
    removeBtn_.setEnabled(f != nullptr && f->status != 1);
    watchBtn_.setEnabled(f != nullptr && f->status == 0 && f->online);
    challengeBtn_.setEnabled(f != nullptr && f->status == 0);
    profileBtn_.setEnabled(f != nullptr);
}

const chess::net::FriendEntryMsg* FriendsScreen::selectedFriend() const
{
    if (selected_ < 0 || selected_ >= static_cast<long>(friends_.size()))
        return nullptr;
    return &friends_[static_cast<std::size_t>(selected_)];
}

void FriendsScreen::sendVerb(const chess::net::ClientMessage& msg)
{
    if (!app_.connection().send(msg)) {
        status_.setText(tr("Connection lost - action not sent"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    status_.setColor(ui::pal::textSoft);
}

void FriendsScreen::addFriend()
{
    const std::string name = addField_.text();
    if (name.empty()) {
        status_.setText(tr("Type an account name first"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    addField_.setText("");
    sendVerb(chess::net::FriendRequestMsg{name});
}

void FriendsScreen::watchSelected()
{
    const auto* f = selectedFriend();
    if (f == nullptr || watching_)
        return;
    if (!app_.connection().send(chess::net::SpectateMsg{f->name})) {
        status_.setText(tr("Connection lost - not watching"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    watching_ = true;
    status_.setText(format("Joining {0}'s game...", {f->name}));
    status_.setColor(ui::pal::textSoft);
}

void FriendsScreen::challengeSelected()
{
    const auto* f = selectedFriend();
    if (f == nullptr || f->status != 0)
        return;
    // Reuse the existing private-challenge path; the browse link stays
    // live and ChallengeScreen owns it from here (no disconnect on our
    // exit — the screen is destroyed by the switch).
    app_.switchScreen(std::make_unique<ChallengeScreen>(
        app_, "10+0", "", guestName_));
}

void FriendsScreen::enterGame(const chess::net::WelcomeMsg& welcome)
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

void FriendsScreen::leaveScreen()
{
    // Browse-only link (audit 9.4): it dies with the screen.
    app_.connection().disconnect();
    app_.goBack();
}

void FriendsScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            leaveScreen();
            return;
        }
        if (kp->code == sf::Keyboard::Key::Up && topRow_ > 0) {
            --topRow_;
            rebuildRows();
            return;
        }
        if (kp->code == sf::Keyboard::Key::Down
            && friends_.size() > MaxVisibleRows
            && topRow_ + MaxVisibleRows < friends_.size()) {
            ++topRow_;
            rebuildRows();
            return;
        }
    }

    if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {
        if (wheel->delta > 0.f && topRow_ > 0) {
            --topRow_;
            rebuildRows();
            return;
        }
        if (wheel->delta < 0.f && friends_.size() > MaxVisibleRows
            && topRow_ + MaxVisibleRows < friends_.size()) {
            ++topRow_;
            rebuildRows();
            return;
        }
    }

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);
    else if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);

    if (addField_.handleEvent(event, local)) return;
    for (auto& row : rowButtons_)
        if (row.handleEvent(event, local)) return;
    for (Button* b : {&addBtn_, &acceptBtn_, &declineBtn_, &removeBtn_,
                      &watchBtn_, &challengeBtn_, &profileBtn_, &backBtn_})
        if (b->handleEvent(event, local)) return;
}

void FriendsScreen::update(float dtSec)
{
    (void)dtSec;
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();

        if (auto* list = std::get_if<chess::net::FriendListMsg>(&msg)) {
            // Keep the selection by NAME: the refreshed list reorders, and
            // an index would silently point at someone else.
            std::string selectedName;
            if (const auto* f = selectedFriend())
                selectedName = f->name;
            friends_ = std::move(list->friends);
            selected_ = -1;
            for (std::size_t i = 0; i < friends_.size(); ++i)
                if (friends_[i].name == selectedName) {
                    selected_ = static_cast<long>(i);
                    break;
                }
            status_.setText("");
            status_.setColor(ui::pal::textSoft);
            rebuildRows();
            continue;
        }
        // Any change notice re-reads the list (single source of truth).
        if (std::get_if<chess::net::FriendNoticeMsg>(&msg)) {
            request();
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
        if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            watching_ = false;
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
}

void FriendsScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    bg_.draw(window);
    title_.draw(window, font);
    status_.draw(window, font);
    moreLabel_.draw(window, font);
    addField_.draw(window, font);
    addBtn_.draw(window, font);

    for (std::size_t i = 0; i < rowButtons_.size(); ++i) {
        rowButtons_[i].draw(window, font);
        // 14.3/19.2: emblem at the row's leading edge, like the
        // leaderboard rows.
        const std::size_t friendIdx = topRow_ + i;
        if (friendIdx >= friends_.size()) continue;
        const auto r = rowButtons_[i].rect();
        avatars::drawAvatar(window, app_.avatarPack(),
            avatars::seedFromName(friends_[friendIdx].name),
            {panelX_ + 26.f, r.position.y + (r.size.y - 20.f) * 0.5f},
            20.f, &font, friends_[friendIdx].name);
    }

    acceptBtn_.draw(window, font);
    declineBtn_.draw(window, font);
    removeBtn_.draw(window, font);
    watchBtn_.draw(window, font);
    challengeBtn_.draw(window, font);
    profileBtn_.draw(window, font);
    backBtn_.draw(window, font);
}

} // namespace chess::client
