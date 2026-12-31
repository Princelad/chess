#include "menu_screen.h"
#include "canvas_layout.h"
#include "connect_screen.h"
#include "lesson_screen.h"
#include "local_game_screen.h"
#include "persona_select_screen.h"
#include "play_hub_screen.h"
#include "puzzle_screen.h"
#include "rush_screen.h"
#include "settings_screen.h"
#include "ui/strings.h"
#include "ui/theme.h"
#include "version.h"
#include "widgets/layout.h"
#include "widgets/panel.h"

#include <cstdlib>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {
constexpr float TitleY = 80.f;
constexpr float MenuStartY = 200.f;
}

MenuScreen::MenuScreen(App& app)
    : app_(app)
{
    offsetX_ = canvas::baseOffsetX(app_.canvasWidth());
    static const char* Labels[EntryCount] = {
        "Play hub",
        "Play Online",
        "Play vs Computer",
        "Puzzles",
        "Puzzle Rush",
        "Lessons",
        "Settings"
    };
    for (int i = 0; i < EntryCount; ++i) {
        entries_[i].setLabel(tr(Labels[i]));
        entries_[i].setEnabled(true);
        entries_[i].setOnClick([this, i] {
            if (i == 0) {
                // 17.4: the hub is reachable from the opt-out menu too.
                app_.switchScreen(std::make_unique<PlayHubScreen>(app_));
            } else if (i == 1) {
                app_.pushScreen(std::make_unique<ConnectScreen>(app_));
            } else if (i == 2) {
                app_.pushScreen(std::make_unique<PersonaSelectScreen>(app_));
            } else if (i == 3) {
                app_.pushScreen(std::make_unique<PuzzleScreen>(app_));
            } else if (i == 4) {
                app_.pushScreen(std::make_unique<RushScreen>(app_));
            } else if (i == 5) {
                app_.pushScreen(std::make_unique<LessonScreen>(app_));
            } else if (i == 6) {
                app_.pushScreen(std::make_unique<SettingsScreen>(app_));
            }
        });
    }
    entries_[0].setFocused(true);

    title_.setText(tr("Chess"));
    title_.setFontSize(ui::type::Display);
    title_.setColor(ui::pal::textPrimary);

    hint_.setText(tr("Mouse or arrow keys + Enter"));
    hint_.setFontSize(ui::type::Body);
    hint_.setColor(ui::pal::textGhost);

    // 14.5 runtime chrome: version badge, bottom right corner.
    version_.setText(format("v{0}", {kAppVersion}));
    version_.setFontSize(ui::type::Caption);
    version_.setColor(ui::pal::textGhost);

    layoutButtons();
}

void MenuScreen::layoutButtons()
{
    const float areaTop = MenuStartY - EntryH / 2.f;
    const float areaH = EntryH * EntryCount + EntryGap * (EntryCount - 1);
    const sf::FloatRect area(
        sf::Vector2f(offsetX_, areaTop),
        sf::Vector2f(App::WindowWidth, areaH));
    const auto rects = layout::vstack(
        area, EntryGap,
        std::vector<sf::Vector2f>(EntryCount, {EntryW, EntryH}));
    for (int i = 0; i < EntryCount; ++i)
        entries_[i].setRect(rects[i]);
}

void MenuScreen::relayout()
{
    offsetX_ = canvas::baseOffsetX(app_.canvasWidth());
    layoutButtons();
}

void MenuScreen::focusNext(bool down)
{
    int next = focused_;
    for (int i = 0; i < EntryCount; ++i) {
        next = down ? (next + 1) : (next - 1);
        if (next < 0) next = EntryCount - 1;
        if (next >= EntryCount) next = 0;
        if (entries_[next].isEnabled()) {
            entries_[focused_].setFocused(false);
            focused_ = next;
            entries_[focused_].setFocused(true);
            return;
        }
    }
}

void MenuScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) return;
        if (kp->code == sf::Keyboard::Key::Up) { focusNext(false); return; }
        if (kp->code == sf::Keyboard::Key::Down) { focusNext(true); return; }
    }

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);

    for (int i = 0; i < EntryCount; ++i) {
        if (entries_[i].isEnabled() && entries_[i].handleEvent(event, local))
            return;
    }
}

void MenuScreen::update(float /*dtSec*/) {}

void MenuScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    // 24.2: centered card behind the title, entries and hint.
    constexpr float CardW = 420.f;
    Panel card(sf::FloatRect(
        {offsetX_ + (App::WindowWidth - CardW) / 2.f, 48.f},
        {CardW, 580.f}));
    card.draw(window);

    auto titleBounds = title_.bounds(font);
    title_.setPosition({
        offsetX_ + (App::WindowWidth - titleBounds.size.x) / 2.f
            - titleBounds.position.x,
        TitleY
    });
    title_.draw(window, font);

    for (int i = 0; i < EntryCount; ++i)
        entries_[i].draw(window, font);

    const float hintY = MenuStartY + EntryH * EntryCount
                        + EntryGap * (EntryCount - 1) + 40.f;
    auto hintBounds = hint_.bounds(font);
    hint_.setPosition({
        offsetX_ + (App::WindowWidth - hintBounds.size.x) / 2.f
            - hintBounds.position.x,
        hintY
    });
    hint_.draw(window, font);

    // 14.5: version badge rides the bottom-right corner.
    auto versionBounds = version_.bounds(font);
    version_.setPosition({
        offsetX_ + App::WindowWidth - versionBounds.size.x - 16.f,
        App::WindowHeight - versionBounds.size.y - 10.f
            - versionBounds.position.y
    });
    version_.draw(window, font);
}

} // namespace chess::client