#include "play_hub_screen.h"

#include "avatars.h"
#include "canvas_layout.h"
#include "lesson_screen.h"
#include "local_game_screen.h"
#include "menu_screen.h"
#include "persona_select_screen.h"
#include "puzzle_screen.h"
#include "rush_screen.h"
#include "settings_screen.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "version.h"
#include "widgets/panel.h"
#include "widgets/player_card.h"

#include <chess/net/messages.h>

#include <cstdlib>
#include <string>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {

// Left zone (quick pair + connect drawer toggle); its X comes from
// canvas::hubZones so extra window width moves the right zone outward.
constexpr float QuickCardW = 190.f;
constexpr float QuickCardH = 64.f;
constexpr float QuickGap = 12.f;
constexpr float QuickTopY = 145.f;
constexpr float VariantY = 300.f;
constexpr float DrawerRowY = 356.f;

// Right zone (persona rows + tool cards), visible while the drawer is
// closed; the drawer covers it when open.
constexpr float PersonaRowW = 300.f;
constexpr float PersonaRowH = 44.f;
constexpr float PersonaStep = 50.f;
constexpr float PersonaTopY = 188.f;
constexpr float ToolW = 136.f;
constexpr float ToolH = 44.f;
constexpr float ToolGap = 10.f;
constexpr float ToolCols = 3.f;
constexpr float ToolTopY = 452.f;

// Quick-pair cards: label + the exact 11.1 preset each queues with.
struct QuickCardSpec {
    const char* label;
    const char* preset;
    ui::ButtonStyle (*style)();
};

constexpr QuickCardSpec QuickSpecs[4] = {
    {"Bullet - 1+0", "1+0", &ui::buttonRow},
    {"Blitz - 3+2", "3+2", &ui::buttonRow},
    {"Rapid - 10+0", "10+0", &ui::buttonRow},
    {"Classical - 30+0", "30+0", &ui::buttonRow},
};

} // namespace

PlayHubScreen::PlayHubScreen(App& app)
    : app_(app)
    , drawer_(std::make_unique<ConnectScreen>(app))
{
    drawer_->embedAsDrawer();
    // Round-4 audit: a collapsed drawer's failed attempt used to fail
    // invisibly (the hub shows no status of its own) — every dead attempt
    // expands the drawer so the error line is readable.
    drawer_->setOnFailure([this] { drawerOpen_ = true; });

    for (int i = 0; i < QuickCount; ++i) {
        quickBtns_[i].setLabel(tr(QuickSpecs[i].label));
        quickBtns_[i].setStyle(QuickSpecs[i].style());
        quickBtns_[i].setOnClick([this, i] {
            quickQueue(QuickSpecs[i].preset);
        });
    }

    const bool chess960 = !app_.config().get("general.variant", "").empty();
    variantBtn_.setLabel(chess960 ? tr("Variant: Chess960")
                                  : tr("Variant: Standard"));
    variantBtn_.setStyle(ui::buttonSubtle());
    variantBtn_.setOnClick([this] {
        drawer_->cycleVariant();
        const bool now960 = !app_.config().get("general.variant", "").empty();
        variantBtn_.setLabel(now960 ? tr("Variant: Chess960")
                                    : tr("Variant: Standard"));
    });

    arenaBtn_.setLabel(tr("Arena lobby"));
    arenaBtn_.setStyle(ui::buttonSecondary());
    arenaBtn_.setOnClick([this] { quickBrowse(BrowseTarget::Arena); });

    friendBtn_.setLabel(tr("Play a friend"));
    friendBtn_.setStyle(ui::buttonSecondary());
    friendBtn_.setOnClick([this] { quickBrowse(BrowseTarget::Challenge); });

    friendsBtn_.setLabel(tr("Friends"));
    friendsBtn_.setStyle(ui::buttonSecondary());
    friendsBtn_.setOnClick([this] { quickBrowse(BrowseTarget::Friends); });

    lessonsBtn_.setLabel(tr("Lessons"));
    lessonsBtn_.setStyle(ui::buttonSecondary());
    lessonsBtn_.setOnClick([this] {
        leaveQueueIfAny();
        app_.switchScreen(std::make_unique<LessonScreen>(app_));
    });

    drawerBtn_.setLabel(tr("Connect..."));
    drawerBtn_.setStyle(ui::buttonPrimary());
    drawerBtn_.setOnClick([this] { toggleDrawer(); });

    sideBtn_.setLabel(tr("Play as White"));
    sideBtn_.setStyle(ui::buttonSubtle());
    sideBtn_.setOnClick([this] {
        playBlack_ = !playBlack_;
        sideBtn_.setLabel(playBlack_ ? tr("Play as Black") : tr("Play as White"));
    });

    // Tool cards (three columns × three rows): Daily games / Daily puzzle
    // / Puzzle Rush, Puzzles / Archive / Leaderboard, Settings / Watch TV
    // / Lobby.
    const char* toolLabels[ToolCount] = {
        "Daily games", "Daily puzzle", "Puzzle Rush",
        "Puzzles", "Archive", "Leaderboard",
        "Settings", "Watch TV", "Lobby"};
    const ui::ButtonStyle toolStyles[ToolCount] = {
        ui::buttonRow(), ui::buttonRow(), ui::buttonRow(),
        ui::buttonRow(), ui::buttonRow(), ui::buttonRow(),
        ui::buttonRow(), ui::buttonRow(), ui::buttonRow()};
    for (int i = 0; i < ToolCount; ++i) {
        toolBtns_[i].setLabel(tr(toolLabels[i]));
        toolBtns_[i].setStyle(toolStyles[i]);
    }
    // 22.4: Daily games browser + create/join.
    toolBtns_[0].setOnClick([this] { quickBrowse(BrowseTarget::Daily); });
    toolBtns_[1].setOnClick([this] {
        leaveQueueIfAny();
        app_.switchScreen(std::make_unique<PuzzleScreen>(app_, true));
    });
    toolBtns_[2].setOnClick([this] {
        leaveQueueIfAny();
        app_.switchScreen(std::make_unique<RushScreen>(app_));
    });
    toolBtns_[3].setOnClick([this] {
        leaveQueueIfAny();
        app_.switchScreen(std::make_unique<PuzzleScreen>(app_));
    });
    toolBtns_[4].setOnClick([this] { quickBrowse(BrowseTarget::Archive); });
    toolBtns_[5].setOnClick(
        [this] { quickBrowse(BrowseTarget::Leaderboard); });
    toolBtns_[6].setOnClick([this] {
        leaveQueueIfAny();
        app_.switchScreen(std::make_unique<SettingsScreen>(app_));
    });
    // 18.4: Watch TV — the drawer connects and spectates the highest-rated
    // live game (the empty sentinel); no name is needed.
    toolBtns_[7].setOnClick([this] { quickBrowse(BrowseTarget::Watch); });
    // Lobby (18.2): the open-game browser.
    toolBtns_[8].setOnClick([this] { quickBrowse(BrowseTarget::Lobby); });
    layoutWidgets();
}

void PlayHubScreen::relayout()
{
    layoutWidgets();
    drawer_->relayout();
}

void PlayHubScreen::layoutWidgets()
{
    const auto zones = canvas::hubZones(app_.canvasWidth());
    const float leftX = zones.leftX;
    const float rightX = zones.rightX;
    for (int i = 0; i < QuickCount; ++i) {
        const float col = static_cast<float>(i % 2);
        const float row = static_cast<float>(i / 2);
        quickBtns_[i].setRect(sf::FloatRect(
            {leftX + col * (QuickCardW + QuickGap),
             QuickTopY + row * (QuickCardH + QuickGap)},
            {QuickCardW, QuickCardH}));
    }
    variantBtn_.setRect(sf::FloatRect({leftX, VariantY}, {QuickCardW, 40.f}));
    arenaBtn_.setRect(sf::FloatRect(
        {leftX + QuickCardW + QuickGap, VariantY}, {QuickCardW, 40.f}));
    friendBtn_.setRect(sf::FloatRect({leftX, 410.f}, {QuickCardW, 40.f}));
    friendsBtn_.setRect(sf::FloatRect(
        {leftX + QuickCardW + QuickGap, 410.f}, {QuickCardW, 40.f}));
    lessonsBtn_.setRect(sf::FloatRect(
        {leftX, 464.f}, {QuickCardW * 2.f + QuickGap, 40.f}));
    drawerBtn_.setRect(sf::FloatRect({leftX, DrawerRowY}, {QuickCardW, 40.f}));
    sideBtn_.setRect(sf::FloatRect({rightX, 145.f}, {180.f, 34.f}));
    layoutPersonaRows();
    for (int i = 0; i < ToolCount; ++i) {
        const float col = static_cast<float>(i % static_cast<int>(ToolCols));
        const float row = static_cast<float>(i / static_cast<int>(ToolCols));
        toolBtns_[i].setRect(sf::FloatRect(
            {rightX + col * (ToolW + ToolGap),
             ToolTopY + row * (ToolH + ToolGap)},
            {ToolW, ToolH}));
    }
}

void PlayHubScreen::layoutPersonaRows()
{
    const auto zones = canvas::hubZones(app_.canvasWidth());
    const auto& cast = personas::all();
    personaRows_.clear();
    for (std::size_t i = 0; i < cast.size(); ++i) {
        personaRows_.emplace_back();
        personaRows_.back().setRect(sf::FloatRect(
            {zones.rightX,
             PersonaTopY + static_cast<float>(i) * PersonaStep},
            {PersonaRowW, PersonaRowH}));
    }
}

void PlayHubScreen::toggleDrawer()
{
    drawerOpen_ = !drawerOpen_;
}

void PlayHubScreen::quickQueue(const std::string& tc)
{
    // The drawer picks the preset and joins with the persisted host/port/
    // name; without a name it just opens for manual entry (audit 2.10:
    // the drawer only expands when the quick attempt could not start —
    // a successful queue hands the screen over on pairing anyway).
    if (!drawer_->quickQueueTc(tc))
        drawerOpen_ = true;
}

void PlayHubScreen::quickBrowse(BrowseTarget target)
{
    drawer_->quickBrowse(target);
    drawerOpen_ = true;
}

void PlayHubScreen::leaveQueueIfAny()
{
    // Audit 9.1: a queued connection must not outlive its poller — the
    // drawer polls while the hub lives, but a card click hands the screen
    // to one that never does (Daily/Rush/Puzzles/Settings/persona local
    // play). Leaving the hub therefore leaves the queue, same contract as
    // the Esc collapse: cancelAttempt disconnects and resets the phase,
    // and is a no-op when Idle.
    drawer_->cancelAttempt();
}

void PlayHubScreen::startPersona(std::size_t index)
{
    leaveQueueIfAny();
    const char* env = std::getenv("CHESS_ENGINE_PATH");
    std::string enginePath = env ? env : "stockfish";
    const Color myColor = playBlack_ ? Color::Black : Color::White;
    app_.switchScreen(std::make_unique<LocalGameScreen>(
        app_, myColor, std::move(enginePath), personas::all()[index]));
}

void PlayHubScreen::handleEvent(const sf::Event& event)
{
    // Esc collapses the drawer (cancelling an in-flight attempt); the
    // drawer never sees Esc, so it cannot leave the hub by accident.
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape && drawerOpen_) {
            drawer_->cancelAttempt();
            drawerOpen_ = false;
            return;
        }
    }

    if (drawerOpen_) {
        // The drawer owns the event; it may switch screens (the queue
        // pairing), and nothing of `this` may be touched after (12.3).
        drawer_->handleEvent(event);
        return;
    }

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);

    if (event.getIf<sf::Event::MouseMoved>()) {
        pickedPersona_ = -1;
        for (std::size_t i = 0; i < personaRows_.size(); ++i) {
            if (personaRows_[i].rect().contains(local)) {
                pickedPersona_ = static_cast<int>(i);
                break;
            }
        }
    }
    if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>()) {
        if (rb->button == sf::Mouse::Button::Left) {
            for (std::size_t i = 0; i < personaRows_.size(); ++i) {
                if (personaRows_[i].rect().contains(local)) {
                    startPersona(i);
                    return;
                }
            }
        }
    }

    for (auto& b : quickBtns_)
        if (b.handleEvent(event, local)) return;
    if (variantBtn_.handleEvent(event, local)) return;
    if (arenaBtn_.handleEvent(event, local)) return;
    if (drawerBtn_.handleEvent(event, local)) return;
    if (friendBtn_.handleEvent(event, local)) return;
    if (friendsBtn_.handleEvent(event, local)) return;
    if (lessonsBtn_.handleEvent(event, local)) return;
    if (sideBtn_.handleEvent(event, local)) return;
    for (auto& b : toolBtns_)
        if (b.handleEvent(event, local)) return;
}

void PlayHubScreen::update(float dtSec)
{
    // The drawer runs even while collapsed so an in-flight queue keeps
    // progressing; it may switch screens (opponent found) and this screen
    // is destroyed in place — nothing of `this` after the call (12.3).
    drawer_->update(dtSec);
}

void PlayHubScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();
    const auto zones = canvas::hubZones(app_.canvasWidth());
    const float LeftX = zones.leftX;
    const float RightX = zones.rightX;

    // Tier 4: dim the left-zone affordances while the drawer is open —
    // the drawer owns every event then (handleEvent routes wholesale), so
    // the cards must not look interactive beneath it.
    for (auto& b : quickBtns_) b.setEnabled(!drawerOpen_);
    variantBtn_.setEnabled(!drawerOpen_);
    arenaBtn_.setEnabled(!drawerOpen_);
    friendBtn_.setEnabled(!drawerOpen_);
    friendsBtn_.setEnabled(!drawerOpen_);
    lessonsBtn_.setEnabled(!drawerOpen_);
    drawerBtn_.setEnabled(!drawerOpen_);

    // ── Left zone: always visible ───────────────────────────────────────
    // 24.2: card surfaces group the left play controls and the two right
    // zones. Left card starts below the page title, above "Play hub".
    Panel leftCard(sf::FloatRect(
        {LeftX - 16.f, 84.f},
        {QuickCardW * 2.f + QuickGap + 32.f, 436.f}));
    leftCard.draw(window);

    ui::ScaledText title(font, tr("Chess"), ui::type::Display);
    title.setFillColor(ui::pal::white);
    title.setPosition({LeftX, 30.f});
    title.draw(window);

    ui::ScaledText sub(font, tr("Play hub"), ui::type::Heading);
    sub.setFillColor(ui::pal::textGhost);
    sub.setPosition({LeftX, 92.f});
    sub.draw(window);

    ui::ScaledText quickHeader(font, tr("Quick pair"), ui::type::Body);
    quickHeader.setFillColor(ui::pal::textSecondary);
    quickHeader.setPosition({LeftX, 122.f});
    quickHeader.draw(window);

    for (auto& b : quickBtns_) b.draw(window, font);
    variantBtn_.draw(window, font);
    arenaBtn_.draw(window, font);
    friendBtn_.draw(window, font);
    friendsBtn_.draw(window, font);
    lessonsBtn_.draw(window, font);

    drawerBtn_.draw(window, font);
    std::string summary = app_.lastHost().empty()
        ? tr("Not connected - no server yet")
        : (app_.lastName().empty()
            ? format("{0}:{1}", {app_.lastHost(), app_.lastPort()})
            : format("{0}:{1}  -  {2}",
                {app_.lastHost(), app_.lastPort(), app_.lastName()}));
    ui::ScaledText summaryText(font, summary, ui::type::Body);
    summaryText.setFillColor(ui::pal::textGhost);
    summaryText.setPosition(
        {LeftX + QuickCardW + QuickGap, DrawerRowY + 11.f});
    summaryText.draw(window);

    ui::ScaledText version(font, format("chess v{0}", {kAppVersion}), 12);
    version.setFillColor(ui::pal::textGhost);
    version.setPosition({LeftX, 614.f});
    version.draw(window);

    if (drawerOpen_) {
        // The drawer covers the right zone entirely: draw it last so its
        // fields/statuses sit on top.
        drawer_->draw(window);
        return;
    }

    // ── Right zone: persona rows + tool cards ───────────────────────────
    const float rightCardX = RightX - 16.f;
    const float rightCardW = app_.canvasWidth() - 24.f - rightCardX;
    Panel personaCard(sf::FloatRect(
        {rightCardX, 112.f}, {rightCardW, 328.f}));
    personaCard.draw(window);
    Panel toolsCard(sf::FloatRect(
        {rightCardX, 444.f}, {rightCardW, 168.f}));
    toolsCard.draw(window);

    ui::ScaledText botHeader(font, tr("Play vs Computer"), ui::type::Body);
    botHeader.setFillColor(ui::pal::textSecondary);
    botHeader.setPosition({RightX, 122.f});
    botHeader.draw(window);
    sideBtn_.draw(window, font);

    const auto& cast = personas::all();
    for (std::size_t i = 0; i < cast.size(); ++i) {
        const auto& p = cast[i];
        const sf::FloatRect band(
            {RightX,
             PersonaTopY + static_cast<float>(i) * PersonaStep},
            {PersonaRowW, PersonaRowH});

        if (pickedPersona_ == static_cast<int>(i)) {
            sf::RectangleShape hover({band.size.x, band.size.y});
            hover.setPosition({band.position.x, band.position.y});
            hover.setFillColor(ui::pal::bgCardHover);
            window.draw(hover);
        }

        PlayerCard card;
        card.setRect(band);
        PlayerCardState state;
        state.nameLine = p.name;
        state.nameColor = ui::pal::textCell;
        state.avatarSeed = avatars::seedFromName(p.name);
        state.avatarName = p.name;
        card.draw(window, font, app_, state);

        std::string blurb =
            "~" + std::to_string(p.approxElo);
        ui::ScaledText blurbText(font, blurb, 14);
        blurbText.setFillColor(ui::pal::textGhost);
        const auto lb = blurbText.getLocalBounds();
        blurbText.setPosition({
            band.position.x + band.size.x + 12.f,
            band.position.y + (band.size.y - lb.size.y) / 2.f - lb.position.y});
        blurbText.draw(window);
    }

    for (auto& b : toolBtns_) b.draw(window, font);

    // 22.4: "your move in N daily games" notification badge on the Daily
    // card, filled from the ProfileMsg the drawer login receives.
    if (app_.profile().has_value() && app_.profile()->dailyYourMove > 0) {
        const sf::FloatRect r = toolBtns_[0].rect();
        const float radius = 10.f;
        sf::CircleShape badge(radius);
        badge.setOrigin({radius, radius});
        badge.setPosition({r.position.x + r.size.x - 4.f,
                           r.position.y + 4.f});
        badge.setFillColor(ui::pal::goldSelf);
        window.draw(badge);
        const std::string count =
            app_.profile()->dailyYourMove > 99
                ? std::string("99+")
                : std::to_string(app_.profile()->dailyYourMove);
        const unsigned int badgeFont =
            count.size() > 2 ? 9u : (count.size() > 1 ? 10u : 12u);
        ui::ScaledText badgeText(font, count, badgeFont);
        badgeText.setFillColor(ui::pal::bgDeep);
        const auto tb = badgeText.getLocalBounds();
        badgeText.setPosition({
            r.position.x + r.size.x - 4.f - tb.size.x / 2.f - tb.position.x,
            r.position.y + 4.f - tb.size.y / 2.f - tb.position.y});
        badgeText.draw(window);
    }
}

} // namespace chess::client
