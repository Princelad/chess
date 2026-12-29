#include "challenge_screen.h"

#include "canvas_layout.h"
#include "game_screen.h"
#include "ui/strings.h"
#include "ui/theme.h"

#include <SFML/Window/Clipboard.hpp>

#include <chess/variant.h>

#include <array>
#include <optional>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {

// Same presets the connect screen offers (11.1, 12.1); the challenge
// screen receives the drawer's current pick and cycles locally.
constexpr std::array<const char*, 7> TimeControlPresets = {
    "", "1+0", "3+2", "5+3", "10+0", "15+10", "30+0"};
constexpr std::array<chess::Variant, 6> VariantPresets = {
    chess::Variant::Standard, chess::Variant::Chess960,
    chess::Variant::KingOfTheHill, chess::Variant::ThreeCheck,
    chess::Variant::Antichess, chess::Variant::Crazyhouse};

std::string colorLabel(int index)
{
    switch (index) {
        case 0:  return tr("White");
        case 1:  return tr("Black");
        default: return tr("Random");
    }
}

} // namespace

ChallengeScreen::ChallengeScreen(App& app, std::string timeControl,
                                 std::string variant, std::string guestName)
    : app_(app)
    , timeControl_(std::move(timeControl))
    , variant_(std::move(variant))
    , guestName_(std::move(guestName))
{
    for (std::size_t i = 0; i < TimeControlPresets.size(); ++i)
        if (timeControl_ == TimeControlPresets[i]) tcIndex_ = i;
    for (std::size_t i = 0; i < VariantPresets.size(); ++i)
        if (variant_ == chess::variantTag(VariantPresets[i])) variantIndex_ = i;
    variant_ = std::string(chess::variantTag(VariantPresets[variantIndex_]));

    title_.setText(tr("Play a friend"));
    title_.setFontSize(ui::type::Display);
    title_.setColor(ui::pal::white);

    hint_.setText(tr("Create a code and share it, or join a friend's code. "
                     "Esc to go back."));
    hint_.setFontSize(ui::type::Body);
    hint_.setColor(ui::pal::textFaded);

    status_.setFontSize(ui::type::Body);
    status_.setColor(ui::pal::textSoft);

    codeLabel_.setFontSize(ui::type::Result);
    codeLabel_.setColor(ui::pal::ok);

    tcLabel_.setText(tr("Time control:"));
    variantLabel_.setText(tr("Variant:"));
    colorLabel_.setText(tr("Seat:"));
    joinLabel_.setText(tr("Code:"));
    for (auto* label : {&tcLabel_, &variantLabel_, &colorLabel_, &joinLabel_}) {
        label->setFontSize(ui::type::Heading);
        label->setColor(ui::pal::textSecondary);
    }

    tcBtn_.setStyle(ui::buttonSubtle());
    tcBtn_.setOnClick([this] { cycleTimeControl(); });
    variantBtn_.setStyle(ui::buttonSubtle());
    variantBtn_.setOnClick([this] { cycleVariant(); });
    colorBtn_.setStyle(ui::buttonSubtle());
    colorBtn_.setOnClick([this] { cycleColor(); });

    createBtn_.setLabel(tr("Create code"));
    createBtn_.setStyle(ui::buttonPrimary());
    createBtn_.setOnClick([this] { createChallenge(); });

    joinBtn_.setLabel(tr("Join"));
    joinBtn_.setStyle(ui::buttonSecondary());
    joinBtn_.setOnClick([this] { joinChallenge(); });

    copyBtn_.setLabel(tr("Copy"));
    copyBtn_.setStyle(ui::buttonSecondary());
    copyBtn_.setOnClick([this] {
        sf::Clipboard::setString(code_);
        status_.setText(tr("Code copied."));
        status_.setColor(ui::pal::ok);
    });

    cancelBtn_.setLabel(tr("Cancel"));
    cancelBtn_.setStyle(ui::buttonDanger());
    cancelBtn_.setOnClick([this] { cancelChallenge(); });

    joinField_.setMaxLength(16);
    joinField_.setPlaceholder(tr("ABC123"));
    joinField_.setOnCommit([this] { joinChallenge(); });

    updateLabels();
    layoutWidgets();
}

void ChallengeScreen::relayout()
{
    layoutWidgets();
}

void ChallengeScreen::layoutWidgets()
{
    offsetX_ = canvas::baseOffsetX(app_.canvasWidth());
    const float x60 = offsetX_ + 60.f;
    const float x200 = offsetX_ + 200.f;
    const float x230 = offsetX_ + 230.f;
    const float x560 = offsetX_ + 560.f;
    const float x650 = offsetX_ + 650.f;
    title_.setPosition({x60, 50.f});
    hint_.setPosition({x60, 100.f});

    tcLabel_.setPosition({x60, 186.f});
    tcBtn_.setRect(sf::FloatRect({x200, 180.f}, {260.f, 36.f}));
    variantLabel_.setPosition({x60, 238.f});
    variantBtn_.setRect(sf::FloatRect({x200, 232.f}, {260.f, 36.f}));
    colorLabel_.setPosition({x60, 290.f});
    colorBtn_.setRect(sf::FloatRect({x200, 284.f}, {260.f, 36.f}));
    createBtn_.setRect(sf::FloatRect({x200, 344.f}, {260.f, 44.f}));

    codeLabel_.setPosition({x60, 340.f});
    copyBtn_.setRect(sf::FloatRect({x60, 396.f}, {150.f, 40.f}));
    cancelBtn_.setRect(sf::FloatRect({x230, 396.f}, {150.f, 40.f}));

    joinLabel_.setPosition({x560, 186.f});
    joinField_.setRect(sf::FloatRect({x650, 180.f}, {220.f, 36.f}));
    joinBtn_.setRect(sf::FloatRect({x650, 232.f}, {220.f, 40.f}));

    status_.setPosition({x60, 500.f});
}

void ChallengeScreen::updateLabels()
{
    tcBtn_.setLabel(TimeControlPresets[tcIndex_][0] == '\0'
        ? tr("Time control: unlimited")
        : format("Time control: {0}", {std::string(TimeControlPresets[tcIndex_])}));
    variantBtn_.setLabel(format("Variant: {0}",
        {tr(std::string(chess::variantDisplayName(
            VariantPresets[variantIndex_])))}));
    colorBtn_.setLabel(format("Seat: {0}", {colorLabel(colorIndex_)}));
}

void ChallengeScreen::cycleTimeControl()
{
    tcIndex_ = (tcIndex_ + 1) % TimeControlPresets.size();
    timeControl_ = TimeControlPresets[tcIndex_];
    updateLabels();
}

void ChallengeScreen::cycleVariant()
{
    variantIndex_ = (variantIndex_ + 1) % VariantPresets.size();
    variant_ = std::string(chess::variantTag(VariantPresets[variantIndex_]));
    updateLabels();
}

void ChallengeScreen::cycleColor()
{
    colorIndex_ = (colorIndex_ + 1) % 3;
    updateLabels();
}

void ChallengeScreen::createChallenge()
{
    if (!code_.empty())
        return;
    if (!app_.connection().send(chess::net::ChallengeCreateMsg{
            timeControl_, variant_, colorIndex_, guestName_})) {
        status_.setText(tr("Connection lost - challenge not created"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    status_.setText(tr("Creating..."));
    status_.setColor(ui::pal::textSoft);
}

void ChallengeScreen::joinChallenge()
{
    if (!code_.empty() || joinField_.text().empty())
        return;
    if (!app_.connection().send(chess::net::ChallengeAcceptMsg{
            joinField_.text(), guestName_})) {
        status_.setText(tr("Connection lost - challenge not joined"));
        status_.setColor(ui::pal::warnBanner);
        return;
    }
    status_.setText(tr("Joining..."));
    status_.setColor(ui::pal::textSoft);
}

void ChallengeScreen::cancelChallenge()
{
    if (code_.empty())
        return;
    app_.connection().send(chess::net::ChallengeCancelMsg{code_});
    code_.clear();
    codeLabel_.setText("");
    status_.setText(tr("Challenge cancelled."));
    status_.setColor(ui::pal::textSoft);
}

void ChallengeScreen::leave()
{
    // Browse-only link (audit 9.4): it dies with the screen. The server
    // drops the challenge on disconnect by itself.
    app_.connection().disconnect();
    app_.goHome();
}

void ChallengeScreen::enterGame(const chess::net::WelcomeMsg& welcome)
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

void ChallengeScreen::handleEvent(const sf::Event& event)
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

    if (!code_.empty()) {
        // Waiting for an acceptor: only the code actions are live.
        if (copyBtn_.handleEvent(event, local)) return;
        cancelBtn_.handleEvent(event, local);
        return;
    }

    if (joinField_.handleEvent(event, local)) return;
    if (tcBtn_.handleEvent(event, local)) return;
    if (variantBtn_.handleEvent(event, local)) return;
    if (colorBtn_.handleEvent(event, local)) return;
    if (createBtn_.handleEvent(event, local)) return;
    joinBtn_.handleEvent(event, local);
}

void ChallengeScreen::update(float dtSec)
{
    joinField_.update(dtSec);
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();

        if (auto* created =
                std::get_if<chess::net::ChallengeCreatedMsg>(&msg)) {
            code_ = created->code;
            codeLabel_.setText(code_);
            status_.setText(tr(
                "Waiting for your friend - share this code. 10 minutes left."));
            status_.setColor(ui::pal::textSoft);
            continue;
        }
        if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            enterGame(*welcome);
            return;
        }
        if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            status_.setText(err->message);
            status_.setColor(ui::pal::warnBanner);
            continue;
        }
    }

    if (app_.connection().state() == ConnectionState::Disconnected) {
        status_.setText(app_.connection().error().empty()
            ? tr("Connection lost")
            : format("Connection lost - {0}", {app_.connection().error()}));
        status_.setColor(ui::pal::warnBanner);
    }
}

void ChallengeScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    title_.draw(window, font);
    hint_.draw(window, font);

    if (code_.empty()) {
        tcLabel_.draw(window, font);
        tcBtn_.draw(window, font);
        variantLabel_.draw(window, font);
        variantBtn_.draw(window, font);
        colorLabel_.draw(window, font);
        colorBtn_.draw(window, font);
        createBtn_.draw(window, font);

        joinLabel_.draw(window, font);
        joinField_.draw(window, font);
        joinBtn_.draw(window, font);
    } else {
        codeLabel_.draw(window, font);
        copyBtn_.draw(window, font);
        cancelBtn_.draw(window, font);
    }

    status_.draw(window, font);
}

} // namespace chess::client
