#include "profile_screen.h"

#include "canvas_layout.h"
#include "game_screen.h"
#include "history_screen.h"
#include "report_reasons.h"
#include "sparkline.h"
#include "ui/strings.h"
#include "ui/theme.h"

#include <chess/net/messages.h>
#include <chess/time_compat.h>

#include <cctype>
#include <cmath>
#include <ctime>
#include <sstream>
#include <vector>

namespace chess::client {

using ui::strings::tr;
using ui::strings::format;

namespace {

constexpr float PanelY = 40.f;
constexpr float PanelW = 620.f;
constexpr float PanelH = 560.f;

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
        return tr("unknown");
    const std::time_t t = static_cast<std::time_t>(epochSec);
    std::tm tm{};
    if (!chess::time_compat::localTime(t, tm))
        return tr("unknown");
    char buf[16] = {};
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return buf;
}

std::string classLine(const chess::net::ProfileClassRowMsg& row)
{
    return format("{0}    {1} (+/-{2})    {3}W {4}L {5}D",
        {capitalClass(row.ratingClass),
         std::to_string(std::lround(row.rating)),
         std::to_string(std::lround(row.deviation)),
         std::to_string(row.wins), std::to_string(row.losses),
         std::to_string(row.draws)});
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
        outcome = tr("aborted");
    } else if (result == static_cast<int>(chess::net::GameResult::Draw)) {
        outcome = tr("draw");
    } else if (isWhite || isBlack) {
        const bool whiteWon =
            result == static_cast<int>(chess::net::GameResult::WhiteWins);
        outcome = (whiteWon == isWhite) ? tr("win") : tr("loss");
    } else {
        outcome = tr("game");
    }

    const std::string opponent = isWhite ? game.blackName : game.whiteName;
    return format("vs {0}    {1}    {2}",
        {opponent.empty() ? tr("unknown") : opponent, outcome,
         dateText(game.playedAt)});
}

bool nameEquals(const std::string& a, const std::string& b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i]))
            != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

std::string friendLine(int status)
{
    switch (status) {
        case 1: return tr("  - friends");
        case 2: return tr("  - wants to be friends");
        case 3: return tr("  - friend request sent");
        default: return {};
    }
}

} // namespace

ProfileScreen::ProfileScreen(App& app, std::string playerName)
    : app_(app)
    , playerName_(std::move(playerName))
    , panelX_(canvas::centeredX(app.canvasWidth(), PanelW))
    , bg_(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                        sf::Vector2f(PanelW, PanelH)),
          ui::pal::bgPanel, ui::overlay::panelStroke, 1.f)
{
    title_.setText(playerName_);
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::textPrimary);

    subtitle_.setFontSize(ui::type::Body);
    subtitle_.setColor(ui::pal::textSoft);

    status_.setFontSize(ui::type::Body);
    status_.setColor(ui::pal::textSoft);

    classesHeader_.setText(tr("Rating classes"));
    classesHeader_.setFontSize(ui::type::Caption);
    classesHeader_.setColor(ui::pal::textMuted);

    classesLabel_.setFontSize(ui::type::Body);
    classesLabel_.setColor(ui::pal::textPrimary);

    gamesHeader_.setText(tr("Recent games"));
    gamesHeader_.setFontSize(ui::type::Caption);
    gamesHeader_.setColor(ui::pal::textMuted);

    gamesLabel_.setFontSize(ui::type::Body);
    gamesLabel_.setColor(ui::pal::textSoft);

    okBtn_.setLabel(tr("OK"));
    okBtn_.setStyle(ui::buttonSecondary());
    okBtn_.setOnClick([this] { leave(); });

    inviteBtn_.setLabel(tr("Invite"));
    inviteBtn_.setStyle(ui::buttonPrimary());
    inviteBtn_.setEnabled(false);
    inviteBtn_.setOnClick([this] { invite(); });

    ui::ButtonStyle reasonStyle = ui::buttonSubtle();
    reasonStyle.textSize = 14;
    reportReasonBtn_.setStyle(reasonStyle);
    reportReasonBtn_.setOnClick([this] { cycleReportReason(); });
    updateReportReasonLabel();

    reportBtn_.setLabel(tr("Report player"));
    reportBtn_.setStyle(ui::buttonDanger());
    reportBtn_.setEnabled(false);
    reportBtn_.setOnClick([this] { report(); });

    layoutWidgets();
    request();
}

void ProfileScreen::relayout()
{
    panelX_ = canvas::centeredX(app_.canvasWidth(), PanelW);
    layoutWidgets();
}

void ProfileScreen::layoutWidgets()
{
    const float leftX = panelX_ + 20.f;
    bg_.setRect(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                              sf::Vector2f(PanelW, PanelH)));
    title_.setPosition({leftX, PanelY + 16.f});
    subtitle_.setPosition({leftX, PanelY + 50.f});
    status_.setPosition({leftX, PanelY + 84.f});
    classesHeader_.setPosition({leftX, PanelY + 118.f});
    classesLabel_.setPosition({leftX, PanelY + 142.f});
    gamesHeader_.setPosition({leftX, PanelY + 306.f});
    gamesLabel_.setPosition({leftX, PanelY + 330.f});
    okBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 90.f, PanelY + PanelH - 42.f),
        sf::Vector2f(70.f, 30.f)));
    inviteBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 190.f, PanelY + PanelH - 42.f),
        sf::Vector2f(90.f, 30.f)));
    reportReasonBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 590.f, PanelY + PanelH - 42.f),
        sf::Vector2f(190.f, 30.f)));
    reportBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 390.f, PanelY + PanelH - 42.f),
        sf::Vector2f(190.f, 30.f)));
}

void ProfileScreen::request()
{
    phase_ = Phase::Busy;
    status_.setText(tr("Loading profile..."));
    classesLabel_.setText("");
    classes_.clear();
    gamesLabel_.setText("");
    recentGames_.clear();
    gameHits_.clear();
    inviteSent_ = false;
    inviteable_ = false;
    inviteBtn_.setEnabled(false);
    reportSent_ = false;
    reportable_ = false;
    reportBtn_.setEnabled(false);
    if (app_.connection().state() != ConnectionState::Connected) {
        phase_ = Phase::Failed;
        status_.setText(tr("Connection lost"));
        return;
    }
    if (!app_.connection().send(chess::net::PlayerProfileRequestMsg{playerName_})) {
        phase_ = Phase::Failed;
        status_.setText(tr("Connection lost - profile not loaded"));
    }
}

void ProfileScreen::apply(const chess::net::PlayerProfileMsg& profile)
{
    phase_ = Phase::Loaded;
    title_.setText(profile.name);
    if (profile.isGuest) {
        subtitle_.setText(tr("Guest player  -  no account record"));
    } else {
        subtitle_.setText(format("{0}  -  joined {1}{2}",
            {profile.online ? tr("Online") : tr("Offline"),
             dateText(profile.joinedAt),
             friendLine(profile.friendStatus)}));
    }
    if (profile.isGuest) {
        status_.setText(tr("Guest games are not rated."));
    } else {
        status_.setText(format("Rating {0} (+/-{1})    {2}W {3}L {4}D",
            {std::to_string(std::lround(profile.rating)),
             std::to_string(std::lround(profile.deviation)),
             std::to_string(profile.wins), std::to_string(profile.losses),
             std::to_string(profile.draws)}));
    }

    std::ostringstream classes;
    for (std::size_t i = 0; i < profile.classes.size(); ++i) {
        if (i > 0)
            classes << '\n';
        classes << classLine(profile.classes[i]);
    }
    classesLabel_.setText(profile.classes.empty()
        ? tr("No rating classes (guest).") : classes.str());
    classes_ = profile.classes;

    std::ostringstream games;
    for (std::size_t i = 0; i < profile.recentGames.size(); ++i) {
        if (i > 0)
            games << '\n';
        games << gameLine(profile, profile.recentGames[i]);
    }
    gamesLabel_.setText(games.str().empty() ? tr("No games yet.") : games.str());
    recentGames_ = profile.recentGames;
    gameHits_.clear();

    // 19.4: invite only a live account that is not us. Guests have no
    // account row, so they can never be the invite target.
    const auto& own = app_.profile();
    inviteable_ = !profile.isGuest && profile.online
        && app_.connection().state() == ConnectionState::Connected
        && !(own.has_value() && !own->isGuest
             && nameEquals(own->name, profile.name));
    inviteBtn_.setEnabled(inviteable_ && !inviteSent_);

    // 23.5: reportable over a live link unless this is the viewer's own
    // account or guest name (the server refuses self-reports).
    const bool ownAccount = own.has_value() && !own->isGuest
        && nameEquals(own->name, profile.name);
    const bool ownName = nameEquals(app_.lastName(), profile.name);
    reportSent_ = false;
    reportable_ = app_.connection().state() == ConnectionState::Connected
        && !profile.name.empty() && !ownAccount && !ownName;
    reportBtn_.setEnabled(reportable_);
}

void ProfileScreen::update(float)
{
    // Pushed over whichever live link opened it (leaderboard, friends,
    // lobby, game over, an in-game chat name): the opener owns the socket,
    // so keep the heartbeat alive. Everything this screen does not own is
    // staged and put back in order (audit 9.2/10.2) - a queued move or a
    // rematch offer must survive the visit.
    app_.connection().poll();

    std::vector<chess::net::ServerMessage> foreign;
    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();
        if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            // A pairing while the profile is open (arena/lobby): the fresh
            // game is the handover, exactly like pumpPairing.
            std::optional<std::pair<double, double>> opponentRating;
            if (welcome->rated)
                opponentRating = std::make_pair(welcome->rating,
                                                welcome->deviation);
            app_.switchScreen(std::make_unique<GameScreen>(
                app_, welcome->color, welcome->opponent, opponentRating,
                welcome->rated, welcome->timeControl, welcome->resumeToken,
                welcome->startFen, welcome->arena, false, welcome->rounds,
                welcome->variant));
            return;
        }
        if (auto* profile = std::get_if<chess::net::PlayerProfileMsg>(&msg)) {
            apply(*profile);
        }
        else if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            if (phase_ != Phase::Loaded)
                phase_ = Phase::Failed;
            status_.setText(err->message);
            // A refused invite/report re-enables the buttons.
            inviteSent_ = false;
            inviteBtn_.setEnabled(inviteable_);
            reportSent_ = false;
            reportBtn_.setEnabled(reportable_);
        }
        else if (auto* own = std::get_if<chess::net::ProfileMsg>(&msg)) {
            app_.setProfile(*own);
        }
        else {
            foreign.push_back(std::move(msg));
        }
    }
    for (auto it = foreign.rbegin(); it != foreign.rend(); ++it)
        app_.connection().unreadMessage(std::move(*it));

    if (phase_ == Phase::Busy
        && app_.connection().state() != ConnectionState::Connected) {
        phase_ = Phase::Failed;
        status_.setText(tr("Connection lost"));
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

    // 19.3: a recent-game row opens that record in the archive viewer over
    // the same live link (the profile itself never owns a socket).
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left) {
            for (const auto& hit : gameHits_) {
                if (hit.first.contains(local)) {
                    app_.pushScreen(std::make_unique<HistoryScreen>(
                        app_, false, false, hit.second));
                    return;
                }
            }
        }
    }

    reportReasonBtn_.handleEvent(event, local);
    reportBtn_.handleEvent(event, local);
    inviteBtn_.handleEvent(event, local);
    okBtn_.handleEvent(event, local);
}

void ProfileScreen::invite()
{
    if (!inviteable_ || inviteSent_)
        return;
    if (app_.connection().state() != ConnectionState::Connected) {
        status_.setText(tr("Connection lost - invite not sent"));
        return;
    }
    // The terms follow the persisted pickers (the same keys the connect
    // screen writes); the server resolves color 2 to a random seat.
    chess::net::InviteMsg msg;
    msg.target = playerName_;
    msg.timeControl = app_.config().get("general.time_control", "");
    msg.variant = app_.config().get("general.variant", "");
    msg.color = 2;
    msg.name = app_.lastName();
    if (!app_.connection().send(msg)) {
        status_.setText(tr("Connection lost - invite not sent"));
        return;
    }
    inviteSent_ = true;
    inviteBtn_.setEnabled(false);
    status_.setText(format("Invite sent to {0}", {playerName_}));
}

void ProfileScreen::cycleReportReason()
{
    reportReason_ = report::nextReason(reportReason_);
    updateReportReasonLabel();
}

void ProfileScreen::updateReportReasonLabel()
{
    reportReasonBtn_.setLabel(tr(report::reasonAt(reportReason_)));
}

void ProfileScreen::report()
{
    if (!reportable_ || reportSent_)
        return;
    if (app_.connection().state() != ConnectionState::Connected) {
        status_.setText(tr("Connection lost - report not sent"));
        return;
    }
    if (!app_.connection().send(chess::net::ReportPlayerMsg{
            playerName_, report::reasonAt(reportReason_)})) {
        status_.setText(tr("Connection lost - report not sent"));
        return;
    }
    reportSent_ = true;
    reportBtn_.setEnabled(false);
    status_.setText(tr("Report sent"));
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
        const float stripX = panelX_ + PanelW - 20.f - StripW;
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

    // 19.3: rebuild the clickable recent-game rows (one line each).
    gameHits_.clear();
    if (!recentGames_.empty()) {
        const float lineH = font.getLineSpacing(ui::type::Body);
        const float top = gamesLabel_.position().y;
        for (std::size_t i = 0; i < recentGames_.size(); ++i) {
            gameHits_.push_back({
                sf::FloatRect(
                    {panelX_ + 20.f, top + lineH * static_cast<float>(i)},
                    {PanelW - 40.f, lineH}),
                recentGames_[i].id});
        }
    }

    reportReasonBtn_.draw(window, font);
    reportBtn_.draw(window, font);
    inviteBtn_.draw(window, font);
    okBtn_.draw(window, font);
}

} // namespace chess::client
