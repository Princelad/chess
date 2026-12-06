#include "profile_screen.h"

#include "sparkline.h"
#include "ui/theme.h"

#include <chess/net/messages.h>

#include <cctype>
#include <cmath>
#include <ctime>
#include <sstream>
#include <vector>

namespace chess::client {

namespace {

constexpr float PanelX = 170.f;
constexpr float PanelY = 40.f;
constexpr float PanelW = 620.f;
constexpr float PanelH = 560.f;
constexpr float LeftX = PanelX + 20.f;

std::string capitalClass(const std::string& cls)
{
    if (cls.empty())
        return cls;
    std::string out = cls;
    out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

std::string dateText(std::int64_t epochSec)
{
    if (epochSec <= 0)
        return "unknown";
    const std::time_t t = static_cast<std::time_t>(epochSec);
    std::tm tm{};
    if (localtime_r(&t, &tm) == nullptr)
        return "unknown";
    char buf[16] = {};
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return buf;
}

std::string classLine(const chess::net::ProfileClassRowMsg& row)
{
    std::ostringstream out;
    out << capitalClass(row.ratingClass)
        << "    " << std::lround(row.rating)
        << " (+/-" << std::lround(row.deviation) << ")"
        << "    " << row.wins << "W " << row.losses << "L " << row.draws << "D";
    return out.str();
}

// One recent game from the profile owner's perspective.
std::string gameLine(const chess::net::PlayerProfileMsg& profile,
                     const chess::net::ArchiveEntryMsg& game)
{
    const bool isWhite = game.whiteName == profile.name;
    const bool isBlack = game.blackName == profile.name;
    const int result = game.result;
    std::string outcome;
    if (result == static_cast<int>(chess::net::GameResult::Abort)) {
        outcome = "aborted";
    } else if (result == static_cast<int>(chess::net::GameResult::Draw)) {
        outcome = "draw";
    } else if (isWhite || isBlack) {
        const bool whiteWon =
            result == static_cast<int>(chess::net::GameResult::WhiteWins);
        outcome = (whiteWon == isWhite) ? "win" : "loss";
    } else {
        outcome = "game";
    }

    const std::string opponent = isWhite ? game.blackName : game.whiteName;
    std::ostringstream out;
    out << "vs " << (opponent.empty() ? std::string("unknown") : opponent)
        << "    " << outcome
        << "    " << dateText(game.playedAt);
    return out.str();
}

std::string friendLine(int status)
{
    switch (status) {
        case 1: return "  - friends";
        case 2: return "  - wants to be friends";
        case 3: return "  - friend request sent";
        default: return {};
    }
}

} // namespace

ProfileScreen::ProfileScreen(App& app, std::string playerName)
    : app_(app)
    , playerName_(std::move(playerName))
    , bg_(sf::FloatRect(sf::Vector2f(PanelX, PanelY),
                        sf::Vector2f(PanelW, PanelH)),
          ui::pal::bgPanel, ui::overlay::panelStroke, 1.f)
{
    title_.setText(playerName_);
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::textPrimary);
    title_.setPosition({LeftX, PanelY + 16.f});

    subtitle_.setFontSize(ui::type::Body);
    subtitle_.setColor(ui::pal::textSoft);
    subtitle_.setPosition({LeftX, PanelY + 50.f});

    status_.setFontSize(ui::type::Body);
    status_.setColor(ui::pal::textSoft);
    status_.setPosition({LeftX, PanelY + 84.f});

    classesHeader_.setText("Rating classes");
    classesHeader_.setFontSize(ui::type::Caption);
    classesHeader_.setColor(ui::pal::textMuted);
    classesHeader_.setPosition({LeftX, PanelY + 118.f});

    classesLabel_.setFontSize(ui::type::Body);
    classesLabel_.setColor(ui::pal::textPrimary);
    classesLabel_.setPosition({LeftX, PanelY + 142.f});

    gamesHeader_.setText("Recent games");
    gamesHeader_.setFontSize(ui::type::Caption);
    gamesHeader_.setColor(ui::pal::textMuted);
    gamesHeader_.setPosition({LeftX, PanelY + 306.f});

    gamesLabel_.setFontSize(ui::type::Body);
    gamesLabel_.setColor(ui::pal::textSoft);
    gamesLabel_.setPosition({LeftX, PanelY + 330.f});

    okBtn_.setLabel("OK");
    okBtn_.setStyle(ui::buttonPlain());
    okBtn_.setRect(sf::FloatRect(
        sf::Vector2f(PanelX + PanelW - 90.f, PanelY + PanelH - 42.f),
        sf::Vector2f(70.f, 30.f)));
    okBtn_.setOnClick([this] { leave(); });

    request();
}

void ProfileScreen::request()
{
    phase_ = Phase::Busy;
    status_.setText("Loading profile...");
    classesLabel_.setText("");
    classes_.clear();
    gamesLabel_.setText("");
    if (app_.connection().state() != ConnectionState::Connected) {
        phase_ = Phase::Failed;
        status_.setText("Connection lost");
        return;
    }
    if (!app_.connection().send(chess::net::PlayerProfileRequestMsg{playerName_})) {
        phase_ = Phase::Failed;
        status_.setText("Connection lost - profile not loaded");
    }
}

void ProfileScreen::apply(const chess::net::PlayerProfileMsg& profile)
{
    phase_ = Phase::Loaded;
    title_.setText(profile.name);
    if (profile.isGuest) {
        subtitle_.setText("Guest player  -  no account record");
    } else {
        subtitle_.setText(std::string(profile.online ? "Online" : "Offline")
            + "  -  joined " + dateText(profile.joinedAt)
            + friendLine(profile.friendStatus));
    }
    if (profile.isGuest) {
        status_.setText("Guest games are not rated.");
    } else {
        std::ostringstream rating;
        rating << "Rating " << std::lround(profile.rating)
               << " (+/-" << std::lround(profile.deviation) << ")"
               << "    " << profile.wins << "W " << profile.losses << "L "
               << profile.draws << "D";
        status_.setText(rating.str());
    }

    std::ostringstream classes;
    for (std::size_t i = 0; i < profile.classes.size(); ++i) {
        if (i > 0)
            classes << '\n';
        classes << classLine(profile.classes[i]);
    }
    classesLabel_.setText(profile.classes.empty()
        ? "No rating classes (guest)." : classes.str());
    classes_ = profile.classes;

    std::ostringstream games;
    for (std::size_t i = 0; i < profile.recentGames.size(); ++i) {
        if (i > 0)
            games << '\n';
        games << gameLine(profile, profile.recentGames[i]);
    }
    gamesLabel_.setText(games.str().empty() ? "No games yet." : games.str());
}

void ProfileScreen::update(float)
{
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();
        if (auto* profile = std::get_if<chess::net::PlayerProfileMsg>(&msg)) {
            apply(*profile);
        }
        else if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            phase_ = Phase::Failed;
            status_.setText(err->message);
        }
    }

    if (phase_ == Phase::Busy
        && app_.connection().state() != ConnectionState::Connected) {
        phase_ = Phase::Failed;
        status_.setText("Connection lost");
    }
}

void ProfileScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            leave();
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

    okBtn_.handleEvent(event, local);
}

void ProfileScreen::leave()
{
    app_.goBack();
}

void ProfileScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    bg_.draw(window);
    title_.draw(window, font);
    subtitle_.draw(window, font);
    status_.draw(window, font);
    classesHeader_.draw(window, font);
    classesLabel_.draw(window, font);

    // 19.3 sparkline: one 120x12 rating strip per class row, right-aligned,
    // vertically centred on that row's text line.
    if (!classes_.empty()) {
        const float lineH = font.getLineSpacing(ui::type::Body);
        constexpr float StripW = 120.f;
        constexpr float StripH = 12.f;
        const float stripX = PanelX + PanelW - 20.f - StripW;
        const float top = classesLabel_.position().y;
        for (std::size_t i = 0; i < classes_.size(); ++i) {
            const auto line = sparkline::points(classes_[i].history, stripX,
                top + lineH * static_cast<float>(i) + (lineH - StripH) / 2.f,
                StripW, StripH);
            if (line.size() > 1) {
                sf::VertexArray strip(sf::PrimitiveType::LineStrip);
                for (const auto& point : line)
                    strip.append(sf::Vertex{point, ui::pal::okTurn});
                window.draw(strip);
            } else if (line.size() == 1) {
                sf::CircleShape dot(1.5f);
                dot.setPosition({line[0].x - 1.5f, line[0].y - 1.5f});
                dot.setFillColor(ui::pal::okTurn);
                window.draw(dot);
            }
        }
    }

    gamesHeader_.draw(window, font);
    gamesLabel_.draw(window, font);
    okBtn_.draw(window, font);
}

} // namespace chess::client
