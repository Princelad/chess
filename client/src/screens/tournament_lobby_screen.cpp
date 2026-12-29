#include "tournament_lobby_screen.h"

#include "avatars.h"
#include "canvas_layout.h"
#include "ui/icons.h"
#include "ui/strings.h"
#include "ui/theme.h"
#include "game_screen.h"

#include <algorithm>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {
constexpr float TitleY = 60.f;
constexpr float SubY = 110.f;
constexpr float TableY = 170.f;
constexpr float RowH = 26.f;
constexpr float HeaderY = TableY - RowH; // 15.6: header ABOVE the first row
constexpr float NameX = 380.f;
constexpr float PointsX = 640.f;
constexpr float RecordX = 720.f;
constexpr float LeaveY = 556.f;
// Audit 8.2 (deferred rounds 5+6): the standings table used to lay EVERY
// row — a full arena (MaxArenaEntrants = 100) ran ~2658 px off-window.
// The window holds 11 rows between the panel top (144) and the status
// line (520); a truncated table renders one extra in-panel row as the
// "+N more" note instead.
constexpr std::size_t MaxVisibleRows = 11;
}
TournamentLobbyScreen::TournamentLobbyScreen(App& app,
                                             std::string timeControl,
                                             std::string variant,
                                             std::string joinName,
                                             int rounds)
    : app_(app)
    , timeControl_(std::move(timeControl))
    , variant_(std::move(variant))
    , joinName_(std::move(joinName))
    , rounds_(rounds > 0 ? rounds : 0)
{
    title_.setText(rounds_ > 0 ? tr("Swiss tournament") : tr("Arena"));
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::white);

    std::string sub = timeControl_.empty()
        ? tr("unlimited") : format("tc {0}", {timeControl_});
    sub += "   -   " + tr(std::string(chess::variantDisplayName(
        chess::variantFromTag(variant_).value_or(chess::Variant::Standard))));
    sub += "   -   ";
    if (rounds_ > 0)
        sub += format("Swiss, {0} rounds", {std::to_string(rounds_)});
    else
        sub += tr("arena");
    subtitle_.setText(sub);
    subtitle_.setFontSize(ui::type::Body);
    subtitle_.setColor(ui::pal::textDimmed);

    headerName_.setText(tr("Name"));
    headerPoints_.setText(tr("Pts"));
    headerRecord_.setText(tr("W   L   D"));
    for (auto* h : {&headerName_, &headerPoints_, &headerRecord_}) {
        h->setFontSize(ui::type::Body);
        h->setColor(ui::pal::textMuted);
    }

    statusLabel_.setFontSize(ui::type::Status);
    statusLabel_.setColor(ui::pal::warnBanner);
    statusLabel_.setText(tr("Joining..."));

    resultLabel_.setFontSize(ui::type::Result);
    resultLabel_.setColor(ui::pal::ok);

    leaveBtn_.setLabel(tr("Leave tournament"));
    leaveBtn_.setStyle(ui::buttonDanger());
    leaveBtn_.setOnClick([this] { leave(); });

    // 18.3: format cyclers (argument order: [mode][rounds]). Changing the
    // mode re-joins the other event — the server's move-over path drops the
    // old membership when the new key differs.
    modeBtn_.setStyle(ui::buttonSubtle());
    modeBtn_.setOnClick([this] { setMode(rounds_ > 0 ? 0 : 3); });
    roundsBtn_.setStyle(ui::buttonSubtle());
    roundsBtn_.setOnClick([this] {
        setMode(rounds_ >= 7 ? 3 : (rounds_ >= 5 ? 7 : 5));
    });
    refreshCyclers();
    layoutWidgets();

    // Join on entry (idempotent for a member returning here); if the
    // connection is not up yet, update() re-arms the join.
    sendJoin();
}

void TournamentLobbyScreen::relayout()
{
    layoutWidgets();
}

void TournamentLobbyScreen::layoutWidgets()
{
    offsetX_ = canvas::baseOffsetX(app_.canvasWidth());
    const float nameX = offsetX_ + NameX;
    title_.setPosition({nameX, TitleY});
    subtitle_.setPosition({nameX, SubY});
    headerName_.setPosition({nameX, HeaderY});
    headerPoints_.setPosition({offsetX_ + PointsX, HeaderY});
    headerRecord_.setPosition({offsetX_ + RecordX, HeaderY});
    statusLabel_.setPosition({nameX, 520.f});
    leaveBtn_.setRect(sf::FloatRect(sf::Vector2f(nameX, LeaveY),
                                    sf::Vector2f(200.f, 40.f)));
    modeBtn_.setRect(sf::FloatRect(sf::Vector2f(offsetX_ + 680.f, 48.f),
                                   sf::Vector2f(130.f, 34.f)));
    roundsBtn_.setRect(sf::FloatRect(sf::Vector2f(offsetX_ + 820.f, 48.f),
                                     sf::Vector2f(112.f, 34.f)));
    layoutRows();
}

void TournamentLobbyScreen::sendJoin()
{
    if (joinSent_) return;
    if (app_.connection().state() != ConnectionState::Connected)
        return;
    if (app_.connection().send(chess::net::TournamentJoinMsg{
            joinName_, timeControl_, variant_, rounds_}))
        joinSent_ = true;
}

void TournamentLobbyScreen::setMode(int rounds)
{
    if (rounds == rounds_) return;
    rounds_ = rounds;
    // Moving to the other event: the old membership drops server-side when
    // the new key differs; locally just wait for the fresh snapshot.
    joinSent_ = false;
    rows_.clear();
    round_ = 0;
    phase_ = 0;
    title_.setText(rounds_ > 0 ? tr("Swiss tournament") : tr("Arena"));
    std::string sub = timeControl_.empty()
        ? tr("unlimited") : format("tc {0}", {timeControl_});
    sub += "   -   " + tr(std::string(chess::variantDisplayName(
        chess::variantFromTag(variant_).value_or(chess::Variant::Standard))));
    sub += "   -   ";
    sub += rounds_ > 0
        ? format("Swiss, {0} rounds", {std::to_string(rounds_)})
        : tr("arena");
    subtitle_.setText(sub);
    rebuildRows();
    refreshCyclers();
    sendJoin();
}

void TournamentLobbyScreen::refreshCyclers()
{
    // Adjustable only while the join window is open.
    const bool adjustable = phase_ == 0 && round_ == 0;
    modeBtn_.setLabel(rounds_ > 0 ? tr("Mode: Swiss") : tr("Mode: Arena"));
    modeBtn_.setEnabled(adjustable);
    roundsBtn_.setLabel(format("Rounds: {0}", {std::to_string(rounds_)}));
    roundsBtn_.setEnabled(adjustable && rounds_ > 0);
}

void TournamentLobbyScreen::leave()
{
    // Fire-and-forget: the row drop matters to the server's next pass, not
    // to us — the player chose to go back home.
    if (app_.connection().state() == ConnectionState::Connected)
        app_.connection().send(chess::net::TournamentLeaveMsg{});
    app_.connection().disconnect();
    // Audit 9.3: home (hub by default), not the legacy menu.
    app_.goHome();
}

void TournamentLobbyScreen::enterGame(const chess::net::WelcomeMsg& welcome)
{
    // The arena pairing arrived — exactly the construction the connect
    // and rematch flows use, with the arena flag riding along so the
    // game-over screen lands back here.
    std::optional<std::pair<double, double>> opponentRating;
    if (welcome.rated)
        opponentRating = std::make_pair(welcome.rating, welcome.deviation);
    app_.switchScreen(std::make_unique<GameScreen>(
        app_, welcome.color, welcome.opponent, opponentRating,
        welcome.rated, welcome.timeControl, welcome.resumeToken,
        welcome.startFen, welcome.arena, false, welcome.rounds,
        welcome.variant));
}

void TournamentLobbyScreen::rebuildRows()
{
    rowWidgets_.clear();
    const std::size_t visible =
        std::min<std::size_t>(rows_.size(), MaxVisibleRows);
    rowWidgets_.reserve(visible);
    for (std::size_t i = 0; i < visible; ++i) {
        const auto& row = rows_[i];
        RowWidgets widgets;
        widgets.name.setText(row.name);
        widgets.name.setFontSize(ui::type::Body);
        widgets.name.setColor(row.self ? ui::pal::goldSelf
                                       : ui::pal::textHeader);

        // 18.3: Swiss rows carry half-points on the wire (W=2/D=1/bye=2);
        // halve them for display. Arena rows are already W=2/D=1.
        if (mode_ == 1)
            widgets.points.setText(std::to_string(row.points / 2)
                + (row.points % 2 ? ".5" : ""));
        else
            widgets.points.setText(std::to_string(row.points));
        widgets.points.setFontSize(ui::type::Body);
        widgets.points.setColor(ui::pal::textCell);

        std::string rec = std::to_string(row.wins) + "   "
            + std::to_string(row.losses) + "   " + std::to_string(row.draws);
        if (row.playing)
            rec += "  " + tr("(playing)");
        widgets.record.setText(rec);
        widgets.record.setFontSize(ui::type::Body);
        widgets.record.setColor(ui::pal::textSoft);

        rowWidgets_.push_back(std::move(widgets));
    }

    // Audit 8.2: truncated tables say so on a line inside the panel's
    // bottom slot; the slice shown is the standings head (highest score
    // first, server-ordered).
    if (rows_.size() > MaxVisibleRows) {
        moreLabel_.setText(format("+ {0} more entrants",
            {std::to_string(rows_.size() - MaxVisibleRows)}));
        moreLabel_.setFontSize(ui::type::Body);
        moreLabel_.setColor(ui::pal::textMuted);
    } else {
        moreLabel_.setText("");
    }
    layoutRows();
}

void TournamentLobbyScreen::layoutRows()
{
    const float nameX = offsetX_ + NameX;
    float y = TableY;
    for (auto& widgets : rowWidgets_) {
        widgets.name.setPosition({nameX, y});
        widgets.points.setPosition({offsetX_ + PointsX, y});
        widgets.record.setPosition({offsetX_ + RecordX, y});
        y += RowH;
    }

    // 15.6: the table panel wraps header + rows with breathing room (the
    // list screens' bgPanel recipe). Sized on the VISIBLE count (audit
    // 8.2: a full arena used to size the panel ~2658 px off-window), with
    // one extra row slot for the "+N more" note when the table truncates.
    const float rows = static_cast<float>(
        std::max<std::size_t>(rowWidgets_.size(), 1));
    const bool truncated = rows_.size() > MaxVisibleRows;
    const float height = 18.f + RowH + rows * RowH + 14.f
        + (truncated ? RowH : 0.f);
    tablePanel_.setRect(sf::FloatRect(
        sf::Vector2f(nameX - 50.f, HeaderY - 18.f),
        sf::Vector2f(600.f, height)));
    tablePanel_.setFill(ui::pal::bgPanel);
    tablePanel_.setOutline(ui::overlay::panelStroke);

    // Audit 8.2: the "+N more" note occupies the slot under the last
    // visible row (inside the panel), never overlapping the status line
    // at y = 520.
    if (truncated)
        moreLabel_.setPosition({nameX, TableY + rows * RowH + 3.f});

    // Status line: round progress of our own row, or the result echo.
    if (mode_ == 1) {
        if (phase_ == 1) {
            statusLabel_.setText(tr("Tournament finished - final standings above"));
        } else if (round_ == 0) {
            statusLabel_.setText(tr("Join window open - round 1 pairs soon"));
        } else {
            int playing = 0;
            for (const auto& row : rows_)
                if (row.playing) ++playing;
            const int games = (playing + 1) / 2;
            if (games > 0) {
                statusLabel_.setText(format(
                    games == 1
                        ? "Round {0}/{1} - {2} game in progress"
                        : "Round {0}/{1} - {2} games in progress",
                    {std::to_string(round_), std::to_string(roundsTarget_),
                     std::to_string(games)}));
            } else {
                statusLabel_.setText(format(
                    "Round {0}/{1} - waiting for the next pairing",
                    {std::to_string(round_), std::to_string(roundsTarget_)}));
            }
        }
    } else {
        const chess::net::TournamentRowMsg* selfRow = nullptr;
        for (const auto& row : rows_)
            if (row.self) selfRow = &row;

        if (selfRow != nullptr && roundsTarget_ > 0
            && selfRow->wins + selfRow->losses + selfRow->draws >= roundsTarget_)
            statusLabel_.setText(format(
                "You played all {0} rounds - waiting for the standings",
                {std::to_string(roundsTarget_)}));
        else if (selfRow != nullptr && roundsTarget_ > 0)
            statusLabel_.setText(format(
                selfRow->playing
                    ? "Round {0} of {1} - your game is running"
                    : "Round {0} of {1} - waiting for a pairing",
                {std::to_string(selfRow->wins + selfRow->losses
                                + selfRow->draws + 1),
                 std::to_string(roundsTarget_)}));
        else
            statusLabel_.setText(tr("Waiting for the first standings..."));
    }

    resultLabel_.setText(phase_ == 1
        ? tr("Tournament finished - final standings above")
        : std::string());
    if (!resultLabel_.text().empty()) {
        auto rb = resultLabel_.bounds(app_.font());
        resultLabel_.setPosition({
            canvas::centeredX(app_.canvasWidth(), rb.size.x) - rb.position.x,
            500.f});
    }
    refreshCyclers();
}

void TournamentLobbyScreen::handleEvent(const sf::Event& event)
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

    leaveBtn_.handleEvent(event, local);
    if (modeBtn_.handleEvent(event, local)) return;
    if (rounds_ > 0)
        roundsBtn_.handleEvent(event, local);
}

void TournamentLobbyScreen::update(float /*dtSec*/)
{
    if (!joinSent_)
        sendJoin();

    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();

        if (auto* state = std::get_if<chess::net::TournamentStateMsg>(&msg)) {
            phase_ = state->phase;
            roundsTarget_ = state->roundsTarget;
            mode_ = state->mode;
            round_ = state->round;
            rows_ = state->rows;
            rebuildRows();
            continue;
        }
        if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            enterGame(*welcome);
            return;
        }
        if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            statusLabel_.setText(err->message);
            continue;
        }
    }

    // Audit: a dropped link was invisible here — the join-on-entry flow
    // never re-arms (sendJoin is guarded by joinSent_) and the table
    // froze on the last snapshot with no explanation. Surface the state
    // in the status line like the ConnectScreen does.
    if (app_.connection().state() == ConnectionState::Disconnected) {
        statusLabel_.setText(
            app_.connection().error().empty()
                ? tr("Connection lost")
                : format("Connection lost - {0}", {app_.connection().error()}));
    }
}

void TournamentLobbyScreen::draw(sf::RenderWindow& window)
{
    const auto& font = app_.font();

    title_.draw(window, font);
    subtitle_.draw(window, font);

    // 15.6: table chrome behind the standings — panel first, then zebra
    // stripes on the odd rows (index parity, header line never shades).
    tablePanel_.draw(window);
    const auto panel = tablePanel_.rect();
    for (std::size_t i = 1; i < rowWidgets_.size() && i < rows_.size(); i += 2) {
        sf::RectangleShape stripe({panel.size.x - 8.f, RowH});
        stripe.setPosition({panel.position.x + 4.f,
                            TableY + static_cast<float>(i) * RowH});
        stripe.setFillColor(ui::pal::rowStripe);
        window.draw(stripe);
    }

    headerName_.draw(window, font);
    headerPoints_.draw(window, font);
    headerRecord_.draw(window, font);

    for (std::size_t i = 0; i < rowWidgets_.size() && i < rows_.size(); ++i) {
        auto& widgets = rowWidgets_[i];
        widgets.name.draw(window, font);
        widgets.points.draw(window, font);
        widgets.record.draw(window, font);
        // 14.3: seat emblem in the row's left margin, vertically centered
        // on the line.
        avatars::drawAvatar(window, app_.avatarPack(),
            avatars::seedFromName(rows_[i].name),
            {offsetX_ + NameX - 28.f,
             TableY + static_cast<float>(i) * RowH + 3.f},
            18.f, &font, rows_[i].name);
    }

    // Audit 8.2: truncation note under the visible slice.
    if (!moreLabel_.text().empty())
        moreLabel_.draw(window, font);

    if (!statusLabel_.text().empty())
        statusLabel_.draw(window, font);
    if (!resultLabel_.text().empty()) {
        // 14.2: medal glyph left of the final-standings banner.
        const float iconS = ui::icons::iconBox(resultLabel_.fontSize());
        const auto lb = resultLabel_.bounds(app_.font());
        ui::icons::drawIcon(window, ui::icons::IconKind::Medal,
                            {lb.position.x - iconS - 8.f,
                             lb.position.y + (lb.size.y - iconS) * 0.5f},
                            iconS, ui::pal::goldSelf);
        resultLabel_.draw(window, font);
    }
    leaveBtn_.draw(window, font);
    modeBtn_.draw(window, font);
    if (rounds_ > 0)
        roundsBtn_.draw(window, font);
}

} // namespace chess::client
