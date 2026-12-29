#include "leaderboard_screen.h"

#include "avatars.h"
#include "canvas_layout.h"
#include "profile_screen.h"
#include "ui/strings.h"
#include "ui/theme.h"

#include "game_screen.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {

constexpr float PanelY = 40.f;
constexpr float PanelW = 620.f;
constexpr float PanelH = 560.f;
constexpr float RowH = 30.f;

std::string toLower(const std::string& text)
{
    std::string out = text;
    std::transform(out.begin(), out.end(), out.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// One leaderboard row: rank, name, rating with deviation, rated-game record.
std::string rowLabel(std::size_t rank, const chess::net::LeaderboardEntryMsg& entry)
{
    return format("{0}.  {1}    {2} ±{3}    {4}W {5}L {6}D",
        {std::to_string(rank + 1), entry.name,
         std::to_string(std::lround(entry.rating)),
         std::to_string(std::lround(entry.deviation)),
         std::to_string(entry.wins), std::to_string(entry.losses),
         std::to_string(entry.draws)});
}

} // namespace

LeaderboardScreen::LeaderboardScreen(App& app)
    : app_(app)
    , panelX_(canvas::centeredX(app.canvasWidth(), PanelW))
    , bg_(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                        sf::Vector2f(PanelW, PanelH)),
          ui::pal::bgPanel, ui::overlay::panelStroke, 1.f)
{
    if (const auto& profile = app_.profile(); profile.has_value() && !profile->isGuest)
        ownName_ = toLower(profile->name);

    title_.setText(tr("Leaderboard"));
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::textPrimary);

    status_.setFontSize(15);
    status_.setColor(ui::pal::textSoft);

    backBtn_.setLabel(tr("OK"));
    backBtn_.setOnClick([this] { leaveScreen(); });

    layoutRows();
    request();
}

void LeaderboardScreen::request()
{
    phase_ = Phase::Busy;
    entries_.clear();
    topRow_ = 0;
    layoutRows();
    status_.setText(tr("Loading the leaderboard..."));
    app_.connection().send(chess::net::LeaderboardRequestMsg{50 + PageRows});
}

void LeaderboardScreen::leaveScreen()
{
    // Audit 9.4: this screen always runs on the connect screen's
    // browse-only link (the opener is destroyed by the switch), so back
    // must close it — otherwise the socket outlives its poller.
    app_.connection().disconnect();
    app_.goBack();
}

void LeaderboardScreen::relayout()
{
    panelX_ = canvas::centeredX(app_.canvasWidth(), PanelW);
    layoutRows();
}

void LeaderboardScreen::layoutRows()
{
    bg_.setRect(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                              sf::Vector2f(PanelW, PanelH)));
    title_.setPosition({panelX_ + 20.f, PanelY + 16.f});
    status_.setPosition({panelX_ + 20.f, PanelY + 64.f});
    backBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 90.f, PanelY + PanelH - 42.f),
        sf::Vector2f(70.f, 30.f)));

    rowButtons_.clear();
    if (phase_ != Phase::List)
        return;

    const std::size_t visible = std::min<std::size_t>(
        PageRows, entries_.size() - topRow_);
    rowButtons_.reserve(visible);
    float y = PanelY + 64.f;
    for (std::size_t i = topRow_; i < topRow_ + visible && i < entries_.size(); ++i) {
        // Rank is the position in the list: highest rating first.
        std::string label = rowLabel(i, entries_[i]);
        const bool own = !ownName_.empty()
            && toLower(entries_[i].name) == ownName_;
        if (own)
            label += tr("  (you)");
        rowButtons_.emplace_back(
            sf::FloatRect(sf::Vector2f(panelX_ + 20.f, y),
                          sf::Vector2f(PanelW - 40.f, RowH)),
            label);
        Button& row = rowButtons_.back();
        // 19.3: a row opens that account's profile over this same browse
        // link; the opener keeps ownership of the socket.
        const std::string name = entries_[i].name;
        row.setOnClick([this, name] {
            app_.pushScreen(std::make_unique<ProfileScreen>(app_, name));
        });
        // Muted colors like the archive list, with a distinct tint for the
        // viewer's own account.
        if (own)
            row.setStyle(ui::buttonRowSelected());
        else
            row.setStyle(ui::buttonRow());
        y += RowH + 2.f;
    }

    if (entries_.empty())
        status_.setText(tr("No rated games on this server yet."));
}

void LeaderboardScreen::handleEvent(const sf::Event& event)
{
    // Scrolling and leaving apply here; row clicks are routed below.
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            leaveScreen();
            return;
        }
        if (kp->code == sf::Keyboard::Key::Up && topRow_ > 0) {
            --topRow_;
            layoutRows();
            return;
        }
        if (kp->code == sf::Keyboard::Key::Down
            && entries_.size() > PageRows
            && topRow_ + PageRows < entries_.size()) {
            ++topRow_;
            layoutRows();
            return;
        }
    }

    if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {
        const float delta = wheel->delta;
        int steps = static_cast<int>(delta > 0.f ? delta : -delta);
        bool moved = false;
        while (steps-- > 0) {
            if (delta > 0.f && topRow_ > 0) {
                --topRow_;
                moved = true;
            } else if (delta < 0.f && entries_.size() > PageRows
                       && topRow_ + PageRows < entries_.size()) {
                ++topRow_;
                moved = true;
            }
        }
        if (moved) {
            layoutRows();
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

    for (auto& row : rowButtons_)
        row.handleEvent(event, local);
    backBtn_.handleEvent(event, local);
}

void LeaderboardScreen::update(float)
{
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();
        if (auto* list = std::get_if<chess::net::LeaderboardListMsg>(&msg)) {
            entries_ = std::move(list->players);
            topRow_ = 0;
            phase_ = Phase::List;
            status_.setText("");
            layoutRows();
        }
        else if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            status_.setText(err->message);
            if (phase_ == Phase::Busy)
                phase_ = Phase::List; // stay with an explanatory note
            layoutRows();
        }
        else if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            // A match found us while browsing: fall back into play.
            std::optional<std::pair<double, double>> opponentRating;
            if (welcome->rated)
                opponentRating =
                    std::make_pair(welcome->rating, welcome->deviation);
            app_.switchScreen(std::make_unique<GameScreen>(
                app_, welcome->color, welcome->opponent, opponentRating,
                welcome->rated, welcome->timeControl, welcome->resumeToken,
                welcome->startFen, welcome->arena, false, welcome->rounds,
                welcome->variant));
            return;
        }
    }

    // The server dropped us while browsing.
    if (app_.connection().state() != ConnectionState::Connected
        && app_.connection().state() != ConnectionState::Connecting) {
        status_.setText(tr("Not connected. Leave and connect again."));
        if (phase_ == Phase::Busy)
            phase_ = Phase::List;
        layoutRows();
    }
}

void LeaderboardScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    bg_.draw(window);
    title_.draw(window, font);
    status_.draw(window, font);

    for (std::size_t i = 0; i < rowButtons_.size(); ++i) {
        rowButtons_[i].draw(window, font);
        // 14.3: player emblem at the row's leading edge, over the row
        // tint; the centered gutter label keeps clear of it in practice
        // (the rows' leader-label never reaches the left padding).
        const std::size_t entryIdx = topRow_ + i;
        if (entryIdx >= entries_.size()) continue;
        const auto r = rowButtons_[i].rect();
        avatars::drawAvatar(window, app_.avatarPack(),
            avatars::seedFromName(entries_[entryIdx].name),
            {panelX_ + 26.f, r.position.y + (r.size.y - 20.f) * 0.5f},
            20.f, &font, entries_[entryIdx].name);
    }
    backBtn_.draw(window, font);
}

} // namespace chess::client
