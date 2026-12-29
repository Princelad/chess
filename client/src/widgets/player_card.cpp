#include "widgets/player_card.h"

#include "avatars.h"
#include "motion.h"
#include "spectators.h"
#include "ui/icons.h"
#include "ui/rounded_rect.h"
#include "ui/spinner.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "app.h"

#include <algorithm>
#include <cmath>

namespace chess::client {

using ui::strings::tr;

// Clock display: "m:ss" normally, tenths under a minute ("42.3"), the
// usual online-chess shape.
std::string formatClockText(double ms)
{
    const double s = std::max(0.0, ms) / 1000.0;
    if (s < 60.0) {
        const int tenths = static_cast<int>(s * 10.0 + 0.5);
        if (tenths >= 600) // rounding pushed us back to the minute
            return "1:00";
        return std::to_string(tenths / 10) + "."
               + std::to_string(tenths % 10);
    }
    const int total = static_cast<int>(s + 0.5);
    return std::to_string(total / 60) + ":"
           + (total % 60 < 10 ? "0" : "") + std::to_string(total % 60);
}

// Low time heats up: red inside the last 10 s, amber until 30 s.
sf::Color clockHeatColor(double ms)
{
    if (ms < 10000.0) return ui::pal::dangerRed;
    if (ms < 30000.0) return ui::pal::dangerAmber;
    return ui::pal::textCell;
}

// "1650 ± 132" suffix for a player card name line; omitted when unknown.
std::string cardRatingSuffix(
    const std::optional<std::pair<double, double>>& rating)
{
    if (!rating.has_value()) return "";
    const auto value = static_cast<long long>(rating->first + 0.5);
    const auto deviation = static_cast<long long>(rating->second + 0.5);
    return "  (" + std::to_string(value) + " \u00b1 " + std::to_string(deviation) + ")";
}

namespace {
constexpr unsigned NameTextSize = 16;
constexpr unsigned BadgeTextSize = 12;
constexpr float AvatarSize = 18.f;
constexpr float CardInset = 7.f;   // content inset from the band rect
constexpr float NameGap = 6.f;     // avatar -> name
constexpr float BandRadius = 8.f;
} // namespace

sf::FloatRect pocketSlot(const sf::FloatRect& band, int index)
{
    // Right-aligned on the card's captured row (y + 27, 16 px tall), so the
    // strip reads as material rather than floating over the name line.
    constexpr float slot = 16.f;
    constexpr float gap = 2.f;
    const float total = kPocketKinds * slot + (kPocketKinds - 1) * gap;
    const float startX = std::max(band.position.x + 4.f,
                                  band.position.x + band.size.x - 6.f - total);
    return sf::FloatRect(
        { startX + index * (slot + gap),
          band.position.y + band.size.y - slot - 1.f },
        { slot, slot });
}

void PlayerCard::setRect(sf::FloatRect band)
{
    band_ = band;
}

sf::FloatRect PlayerCard::nameSlot() const
{
    return sf::FloatRect(
        sf::Vector2f(band_.position.x, band_.position.y + 6.f),
        sf::Vector2f(band_.size.x, 15.f));
}

sf::FloatRect PlayerCard::capturedSlot() const
{
    return sf::FloatRect(
        sf::Vector2f(band_.position.x + CardInset, band_.position.y + 28.f),
        sf::Vector2f(band_.size.x - 2.f * CardInset, 15.f));
}

void PlayerCard::update(float dtSec)
{
    pulseSec_ += dtSec;
}

void PlayerCard::draw(sf::RenderWindow& window, const sf::Font& font,
                      const App& app, const PlayerCardState& state)
{
    // Card backdrop (15.2): the band got a real panel behind it.
    ui::RoundedRectShape bg(band_.size, BandRadius);
    bg.setPosition(band_.position);
    bg.setFillColor(ui::pal::bgCard);
    bg.setOutlineColor(ui::pal::strokeFaint);
    bg.setOutlineThickness(1.f);
    window.draw(bg);

    const float contentLeft = band_.position.x + CardInset;
    const float contentRight = band_.position.x + band_.size.x - CardInset;

    // Name row: avatar slot, then the name line (with the card's own
    // rating suffix appended here so the measurement stays exact).
    const std::string nameText = state.nameLine + cardRatingSuffix(state.rating);
    ui::ScaledText name(font, nameText, NameTextSize);
    name.setFillColor(state.nameColor);
    const float nameY = nameSlot().position.y;
    const auto nb = name.getLocalBounds();
    const float nameCy = nameY + nb.position.y + nb.size.y * 0.5f;

    float nameX = contentLeft;
    if (state.avatarSeed != 0 && !state.avatarName.empty()) {
        const float avatarY = nameY + (nb.size.y - AvatarSize) * 0.5f
            + nb.position.y;
        avatars::drawAvatar(window, app.avatarPack(), state.avatarSeed,
                            {contentLeft, avatarY}, AvatarSize, &font,
                            state.avatarName);
        nameX = contentLeft + AvatarSize + NameGap;
    }
    name.setPosition({nameX, nameY});
    name.draw(window);

    // Right-side row, built from the outer edge inward like the HUD's
    // original composition: clock pill, watcher count, material diff.
    float right = contentRight;

    if (state.remainingMs.has_value() && *state.remainingMs > 0.0) {
        const std::string text = formatClockText(*state.remainingMs);
        const sf::Color heat = clockHeatColor(*state.remainingMs);

        ui::ScaledText figure(font, text, 14);
        figure.setFillColor(heat);
        const float figW = figure.getLocalBounds().size.x;

        const float iconS = ui::icons::iconBox(14);
        // Pill wraps [icon .. figure] with breathing room.
        constexpr float PillPadX = 6.f;
        constexpr float PillIconGap = 4.f;
        const float pillW = PillPadX + iconS + PillIconGap + figW + PillPadX;
        constexpr float PillH = 22.f;
        sf::FloatRect pill({right - pillW, nameCy - PillH * 0.5f},
                           {pillW, PillH});
        ui::RoundedRectShape pillBg(pill.size, PillH * 0.5f);
        pillBg.setPosition(pill.position);
        pillBg.setFillColor(ui::pal::bgDeep);
        pillBg.setOutlineColor(ui::pal::strokeFaint);
        pillBg.setOutlineThickness(1.f);
        window.draw(pillBg);

        const float figY = nameY + nb.position.y + (nb.size.y - 17.f) * 0.5f;
        figure.setPosition({pill.position.x + pill.size.x - PillPadX - figW, figY});
        figure.draw(window);

        ui::icons::drawIcon(window, ui::icons::IconKind::Clock,
                            {pill.position.x + PillPadX,
                             nameCy - iconS * 0.5f},
                            iconS, heat);
        right = pill.position.x - 10.f;
    }

    if (state.watcherCount > 0) {
        // Spectator stands (12.4): eye + count on the white card's name
        // row, between the name text and the clock figure.
        ui::ScaledText count(font, std::to_string(state.watcherCount), 14);
        count.setFillColor(ui::pal::textFaded);
        const float countW = count.getLocalBounds().size.x;
        count.setPosition({right - countW, nameY});
        count.draw(window);

        const float iconS = ui::icons::iconBox(14);
        const auto cb = count.getLocalBounds();
        const float countCy = nameY + cb.position.y + cb.size.y * 0.5f;
        ui::icons::drawIcon(window, ui::icons::IconKind::Eye,
                            {right - countW - iconS - 4.f, countCy - iconS * 0.5f},
                            iconS, ui::pal::textFaded);
        right -= countW + iconS + 14.f;
    }

    if (state.materialDiff > 0) {
        ui::ScaledText diff(font, "+" + std::to_string(state.materialDiff), 14);
        diff.setFillColor(ui::pal::okDim);
        diff.setPosition({right - diff.getLocalBounds().size.x, nameY});
        diff.draw(window);
        right -= diff.getLocalBounds().size.x + 8.f;
    }

    // State dots / link icon ride the name row between the name text and
    // the right-side stack.
    float dotX = nameX + nb.size.x + 8.f;
    const bool reducedMotion = motion::reduced(app.config());

    if (state.thinking) {
        // 15.5: the waiting state spins — 8 ticks sweep the wheel while
        // the engine/search or the server's reply is in flight.
        const float radius = 6.f;
        ui::drawSpinner(window, { dotX + radius, nameCy },
                        radius, motion::spinnerPhase(reducedMotion, pulseSec_),
                        ui::pal::okTurn);
        dotX += 2.f * radius + 5.f;
    } else if (state.myTurn) {
        const float r = 3.5f;
        sf::Color dotColor = ui::pal::okTurn;
        dotColor.a = static_cast<std::uint8_t>(
            255.f * motion::thinkingDotAlpha(reducedMotion, pulseSec_));
        sf::CircleShape dot(r);
        dot.setPosition({dotX, nameCy - r});
        dot.setFillColor(dotColor);
        window.draw(dot);
        dotX += 2.f * r + 5.f;
    }

    if (state.connection != 0) {
        const float iconS = ui::icons::iconBox(BadgeTextSize);
        ui::icons::drawIcon(window, ui::icons::IconKind::Link,
                            {dotX, nameCy - iconS * 0.5f}, iconS,
                            state.connection == 1 ? ui::pal::okDim
                                                  : ui::pal::warnSoft);
        dotX += iconS + 5.f;
    }

    // Captured row: sprite glyphs pawns-first, then a ghosted premove
    // badge when a move is queued (11.4).
    float capX = capturedSlot().position.x;
    const float capY = capturedSlot().position.y;
    if (state.captured != nullptr) {
        constexpr float CapturedPieceSize = 15.f;
        constexpr float CapturedStep = 17.f;
        for (const Piece& piece : *state.captured) {
            if (app.piecesLoaded()) {
                const auto& tex = app.pieceTexture(piece.color, piece.type);
                sf::Sprite sprite(tex);
                float scale = CapturedPieceSize / static_cast<float>(tex.getSize().x);
                sprite.setScale({scale, scale});
                sprite.setPosition({capX, capY});
                window.draw(sprite);
            } else {
                const char letters[] = { 'P', 'N', 'B', 'R', 'Q', 'K' };
                ui::ScaledText letter(font, std::string(1, letters[static_cast<int>(piece.type)]), 13);
                letter.setFillColor(piece.color == Color::White
                    ? ui::pal::textBody : ui::pal::textFaded);
                letter.setPosition({capX, capY});
                letter.draw(window);
            }
            capX += CapturedStep;
        }
    }

    if (state.premovePending) {
        ui::ScaledText badge(font, tr("premove"), BadgeTextSize);
        badge.setFillColor(ui::pal::warnSoft);
        badge.setPosition({capX + (state.captured ? 4.f : 0.f), capY - 1.f});
        badge.draw(window);
    }

    if (state.watcherNames != nullptr && !state.watcherNames->empty()) {
        // Watcher roster (12.4): right-aligned on the captured row, clear
        // of the captured-piece glyphs on the left.
        const std::string line =
            spectators::spectatorLine(*state.watcherNames);
        ui::ScaledText names(font, line, BadgeTextSize);
        names.setFillColor(ui::pal::textFaded);
        const float namesW = names.getLocalBounds().size.x;
        names.setPosition(
            {capturedSlot().position.x + capturedSlot().size.x - namesW,
             capY - 1.f});
        names.draw(window);
    }
}

} // namespace chess::client
