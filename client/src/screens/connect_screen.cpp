#include "connect_screen.h"

#include "canvas_layout.h"
#include "ui/strings.h"
#include "ui/theme.h"
#include "ui_helpers.h"
#include "challenge_screen.h"
#include "daily_screen.h"
#include "game_screen.h"
#include "friends_screen.h"
#include "history_screen.h"
#include "leaderboard_screen.h"
#include "lobby_screen.h"
#include "tournament_lobby_screen.h"

#include <chess/net/messages.h>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {
constexpr float StartX = 500.f;
constexpr float StartY = 140.f;
constexpr float FieldX = StartX + 80.f;
constexpr float FieldW = 280.f;
constexpr float FieldH = 36.f;
constexpr float RowGap = 56.f;
constexpr float BtnY = 148.f + 6.f * RowGap + 10.f;

// Tier 4: the status column starts at StartX with ~448 px of window left;
// a long status/error ran off the window edge. Clip to the column.
constexpr float StatusMaxWidth = 960.f - StartX - 12.f;

void drawClippedLabel(Label& label, sf::RenderWindow& window,
                      const sf::Font& font, float x, float y)
{
    label.setPosition({x, y});
    if (label.size(font).x > StatusMaxWidth) {
        // ~9 px per glyph at the status font size; safeTruncate keeps
        // UTF-8 sequences whole and appends the ellipsis.
        const auto cap = static_cast<std::size_t>(StatusMaxWidth / 9.f);
        label.setText(safeTruncate(label.text(), cap));
    }
    label.draw(window, font);
}
}

ConnectScreen::ConnectScreen(App& app)
    : app_(app)
{
    const std::string FieldLabels[FieldCount] = {
        tr("Host:"), tr("Port:"), tr("Name:"), tr("Password:") };
    fields_[0].setText(app.lastHost());
    fields_[1].setText(app.lastPort());
    fields_[2].setText(app.lastName());
    for (int i = 0; i < static_cast<int>(FieldCount); ++i) {
        labels_[i].setText(FieldLabels[i]);
        labels_[i].setFontSize(ui::type::Heading);
        labels_[i].setColor(ui::pal::textSecondary);
        fields_[i].setMaxLength(32);
    }
    // Time control presets (11.1): cycled by the picker button, first entry
    // stays the classic unlimited game. The choice persists in the config.
    static constexpr const char* TimeControlPresets[TimeControlCount] = {
        "", "1+0", "3+2", "5+3", "10+0", "15+10", "30+0",
    };
    for (int i = 0; i < TimeControlCount; ++i)
        timeControls_[i] = TimeControlPresets[i];
    const std::string savedTc = app_.config().get("general.time_control", "");
    for (int i = TimeControlCount; i-- > 0;) {
        if (savedTc == timeControls_[i]) {
            tcIndex_ = static_cast<std::size_t>(i);
            break;
        }
    }
    tcLabel_.setText(tr("Time control:"));
    tcLabel_.setFontSize(ui::type::Heading);
    tcLabel_.setColor(ui::pal::textSecondary);
    tcBtn_.setStyle(ui::buttonSubtle());
    tcBtn_.setOnClick([this] { selectTimeControl(); });
    updateTimeControlLabel();
    // Game variant presets (12.1 + 20): cycled by the picker beside the
    // time control; the exact tag is persisted and sent — the server
    // degrades anything else.
    static constexpr chess::Variant VariantPresets[VariantCount] = {
        chess::Variant::Standard, chess::Variant::Chess960,
        chess::Variant::KingOfTheHill, chess::Variant::ThreeCheck,
        chess::Variant::Antichess, chess::Variant::Crazyhouse,
    };
    for (int i = 0; i < VariantCount; ++i)
        variants_[i] = std::string(chess::variantTag(VariantPresets[i]));
    const std::string savedVariant = app_.config().get("general.variant", "");
    for (int i = VariantCount; i-- > 0;) {
        if (savedVariant == variants_[i]) {
            variantIndex_ = static_cast<std::size_t>(i);
            break;
        }
    }
    if (savedVariant != variants_[variantIndex_]) {
        // Hand-edited/unknown tags re-normalize to the standard game (the
        // same exact-match rule the server applies to the join payload).
        app_.config().set("general.variant", variants_[0]);
        app_.config().save();
    }
    variantLabel_.setText(tr("Variant:"));
    variantLabel_.setFontSize(ui::type::Heading);
    variantLabel_.setColor(ui::pal::textSecondary);
    variantBtn_.setStyle(ui::buttonSubtle());
    variantBtn_.setOnClick([this] { selectVariant(); });
    updateVariantLabel();
    // Password: masked input, longer allowed than names, guest by default.
    fields_[3].setMasked(true);
    fields_[3].setMaxLength(64);
    fields_[3].setPlaceholder(tr("empty = guest"));
    for (auto& field : fields_) field.setOnCommit([this] { tryConnectOrRetry(); });
    if (app.lastName().empty())
        activeField_ = 0;
    else
        activeField_ = 3;
    fields_[activeField_].setFocused(true);

    connectBtn_.setLabel(tr("Connect"));
    connectBtn_.setRect(sf::FloatRect(sf::Vector2f(FieldX, BtnY),
                                      sf::Vector2f(200.f, 40.f)));
    connectBtn_.setStyle(ui::buttonPrimary());
    connectBtn_.setOnClick([this] { tryConnectOrRetry(); });

    archiveBtn_.setLabel(tr("Match archive"));
    archiveBtn_.setStyle(ui::buttonSecondary());
    archiveBtn_.setOnClick([this] { startBrowse(BrowseTarget::Archive); });

    leaderboardBtn_.setLabel(tr("Leaderboard"));
    leaderboardBtn_.setStyle(ui::buttonSecondary());
    leaderboardBtn_.setOnClick([this] { startBrowse(BrowseTarget::Leaderboard); });

    // Arena (12.3): a third browse-style entry — connect, optionally log
    // in, then switch into the tournament lobby for this tc/variant.
    arenaBtn_.setLabel(tr("Arena"));
    arenaBtn_.setStyle(ui::buttonSecondary());
    arenaBtn_.setOnClick([this] { startBrowse(BrowseTarget::Arena); });

    // Watch TV (18.4): connect then spectate the highest-rated live game —
    // the empty sentinel. No name/login needed (watching is anonymous);
    // by-name watching stays on the Lobby's live-game rows.
    watchBtn_.setLabel(tr("Watch TV"));
    watchBtn_.setStyle(ui::buttonSecondary());
    watchBtn_.setOnClick([this] { startBrowse(BrowseTarget::Watch); });

    // Play a friend (18.1): a browse-style entry like the arena — the name
    // field is the guest display name, TC/variant come from the cyclers.
    challengeBtn_.setLabel(tr("Play a friend"));
    challengeBtn_.setStyle(ui::buttonSecondary());
    challengeBtn_.setOnClick([this] { startBrowse(BrowseTarget::Challenge); });

    // Daily games (22.4): standalone entry beside the other browse targets;
    // the play hub has its own Daily card and hides this copy in the drawer.
    dailyBtn_.setLabel(tr("Daily games"));
    dailyBtn_.setStyle(ui::buttonSecondary());
    dailyBtn_.setOnClick([this] { startBrowse(BrowseTarget::Daily); });

    title_.setText(tr("Chess"));
    title_.setFontSize(ui::type::Display);
    title_.setColor(ui::pal::white);

    hint_.setText(tr("Tab to switch fields, Enter to connect, Esc to go back"));
    hint_.setFontSize(ui::type::Body);
    hint_.setColor(ui::pal::textFaded);

    status_.setText(tr("Enter your name (password optional) and press Enter to connect."));
    status_.setFontSize(18);
    status_.setColor(ui::pal::textFaded);

    layoutWidgets();
}

void ConnectScreen::relayout()
{
    layoutWidgets();
}

void ConnectScreen::layoutWidgets()
{
    offsetX_ = canvas::baseOffsetX(app_.canvasWidth());
    const float titleX = offsetX_ + 50.f;
    const float startX = offsetX_ + StartX;
    const float fieldX = offsetX_ + FieldX;
    title_.setPosition({titleX, 50.f});
    hint_.setPosition(embedded_ ? sf::Vector2f{startX, 55.f}
                                : sf::Vector2f{titleX, 590.f});
    // Below both button rows (Connect + archive on row one, leaderboard
    // on row two) so statuses never render underneath a button.
    status_.setPosition({startX, BtnY + 104.f});
    error_.setPosition({startX, BtnY + 104.f});

    float y = StartY;
    for (int i = 0; i < static_cast<int>(FieldCount); ++i) {
        labels_[i].setPosition({startX, y + 6.f});
        fields_[i].setRect(sf::FloatRect(sf::Vector2f(fieldX, y),
                                         sf::Vector2f(FieldW, FieldH)));
        y += RowGap;
    }
    connectBtn_.setRect(sf::FloatRect(sf::Vector2f(fieldX, BtnY),
                                      sf::Vector2f(200.f, 40.f)));
    // Side button: browse the server's game archive without queueing.
    archiveBtn_.setRect(sf::FloatRect(sf::Vector2f(fieldX + 210.f, BtnY),
                                      sf::Vector2f(170.f, 40.f)));
    // Row two: leaderboard browsing, same connect-without-queueing flow.
    leaderboardBtn_.setRect(sf::FloatRect(sf::Vector2f(fieldX, BtnY + 50.f),
                                          sf::Vector2f(200.f, 40.f)));
    // Row two, beside it: the arena lobby (12.3).
    arenaBtn_.setRect(sf::FloatRect(sf::Vector2f(fieldX + 210.f, BtnY + 50.f),
                                    sf::Vector2f(170.f, 40.f)));
    // Row three: watch a live game without queueing (12.4). Empty name
    // field = any running game; a typed name follows that player.
    watchBtn_.setRect(sf::FloatRect(sf::Vector2f(fieldX + 210.f, BtnY + 100.f),
                                    sf::Vector2f(170.f, 40.f)));
    // Row three, beside it: private challenges (18.1).
    challengeBtn_.setRect(sf::FloatRect(sf::Vector2f(fieldX, BtnY + 100.f),
                                        sf::Vector2f(200.f, 40.f)));
    // Daily games live in the otherwise empty left column under the title.
    dailyBtn_.setRect(sf::FloatRect(sf::Vector2f(titleX, 140.f),
                                    sf::Vector2f(200.f, 40.f)));
    // TC picker picks up the row after the last field, buttons shifted one
    // row down: the preset is chosen before pairing, so it needs a slot of
    // its own among the fields. The variant picker (12.1) rides the row
    // below it.
    tcLabel_.setPosition({startX, StartY + 4.f * RowGap + 6.f});
    tcBtn_.setRect(sf::FloatRect(sf::Vector2f(fieldX, StartY + 4.f * RowGap),
                                 sf::Vector2f(FieldW, FieldH)));
    variantLabel_.setPosition({startX, StartY + 5.f * RowGap + 6.f});
    variantBtn_.setRect(sf::FloatRect(
        sf::Vector2f(fieldX, StartY + 5.f * RowGap),
        sf::Vector2f(FieldW, FieldH)));
}

// ── 17.4 play-hub drawer API ────────────────────────────────────────────────

void ConnectScreen::embedAsDrawer()
{
    embedded_ = true;
    title_.setText("");
    // The hint moves into the drawer's own zone so it stays readable
    // above the fields.
    layoutWidgets();
}

void ConnectScreen::cancelAttempt()
{
    if (phase_ == ConnectPhase::Idle)
        return;
    app_.connection().disconnect();
    phase_ = ConnectPhase::Idle;
    // Audit 2.1: the browse target must go with the attempt — a stale
    // target dispatched openBrowseTarget() on the NEXT login's profile
    // arrival, dumping the user into a flow they had cancelled.
    browseTarget_ = BrowseTarget::None;
    status_.setText("");
    error_.setText("");
    for (auto& field : fields_) field.setEnabled(true);
}

bool ConnectScreen::quickQueueTc(const std::string& tc)
{
    if (phase_ != ConnectPhase::Idle || name().empty())
        return false;
    for (std::size_t i = 0; i < timeControls_.size(); ++i) {
        if (timeControls_[i] == tc) {
            tcIndex_ = i;
            updateTimeControlLabel();
            app_.config().set("general.time_control", tc);
            app_.config().save();
            break;
        }
    }
    tryConnectOrRetry();
    return true;
}

// Cycles the preset forward and stamps the choice into the config, so the
// next visit starts where the player left off.
void ConnectScreen::selectTimeControl()
{
    tcIndex_ = (tcIndex_ + 1) % timeControls_.size();
    updateTimeControlLabel();
    app_.config().set("general.time_control", timeControls_[tcIndex_]);
    app_.config().save();
}

void ConnectScreen::updateTimeControlLabel()
{
    tcBtn_.setLabel(timeControls_[tcIndex_].empty()
        ? tr("Time control: unlimited")
        : format("Time control: {0}", {timeControls_[tcIndex_]}));
}

// Cycles Standard <-> Chess960 and stamps the choice into the config, like
// the time control picker.
void ConnectScreen::selectVariant()
{
    variantIndex_ = (variantIndex_ + 1) % variants_.size();
    updateVariantLabel();
    app_.config().set("general.variant", variants_[variantIndex_]);
    app_.config().save();
}

void ConnectScreen::updateVariantLabel()
{
    variantBtn_.setLabel(format("Variant: {0}", {tr(std::string(chess::variantDisplayName(
        chess::variantFromTag(variants_[variantIndex_])
            .value_or(chess::Variant::Standard))))}));
}

void ConnectScreen::cycleField(bool backward){
    int next = static_cast<int>(activeField_);
    if (backward)
        next = (next - 1 + static_cast<int>(FieldCount)) % static_cast<int>(FieldCount);
    else
        next = (next + 1) % static_cast<int>(FieldCount);

    fields_[activeField_].setFocused(false);
    activeField_ = static_cast<std::size_t>(next);
    fields_[activeField_].setFocused(true);
}

void ConnectScreen::tryConnectOrRetry()
{
    if (phase_ == ConnectPhase::Idle) {
        if (name().empty()) return;

        const auto portNum = parsePort(fields_[1].text());
        if (!portNum) {
            error_.setText(tr("Port must be 1-65535"));
            return;
        }

        app_.setLastConnection(fields_[0].text(), fields_[1].text(), fields_[2].text());
        app_.clearProfile();
        error_.setText("");
        phase_ = ConnectPhase::Connecting;
        status_.setText(tr("Connecting..."));
        for (auto& field : fields_) field.setEnabled(false);
        app_.connection().connect(fields_[0].text(), *portNum);
        return;
    }

    // Login retry after a failed attempt: the socket is still connected, so
    // just take the (possibly edited) credentials again.
    if (phase_ == ConnectPhase::AwaitingProfile) {
        error_.setText("");
        if (!password().empty()) {
            status_.setText(tr("Logging in..."));
            app_.connection().send(chess::net::LoginMsg{name(), password()});
        } else if (browseTarget_ != BrowseTarget::None) {
            // Switched to guest-mode browsing after an error.
            openBrowseTarget();
        } else {
            // Switched to guest play after an account error.
            phase_ = ConnectPhase::WaitingForOpponent;
            status_.setText(tr("Waiting for opponent..."));
            for (auto& field : fields_) field.setEnabled(false);
            app_.clearProfile();
            app_.connection().join(name(), timeControl(), variant());
        }
    }
}

const std::string& ConnectScreen::name() const
{
    return fields_[2].text();
}

const std::string& ConnectScreen::password() const
{
    return fields_[3].text();
}

void ConnectScreen::openBrowseTarget()
{
    const bool mine = app_.profile().has_value()
        && !app_.profile()->isGuest;
    // Hand over to the browse target; this screen gets destroyed by the
    // switch (Idle-state entry point only). Everything after a
    // switchScreen must return immediately (12.3 rule).
    if (browseTarget_ == BrowseTarget::Leaderboard)
        app_.switchScreen(std::make_unique<LeaderboardScreen>(app_));
    else if (browseTarget_ == BrowseTarget::Arena) {
        // Guests send the field name; the server ignores it on
        // authenticated connections (it keeps the account name).
        std::string joinName = mine && app_.profile().has_value()
            ? app_.profile()->name : name();
        app_.switchScreen(std::make_unique<TournamentLobbyScreen>(
            app_, timeControl(), variant(), std::move(joinName)));
    } else if (browseTarget_ == BrowseTarget::Watch) {
        // 18.4 TV: the empty sentinel picks the highest-rated live game
        // server-side. The name field is deliberately unused — by-name
        // watching goes through the Lobby's live-game rows instead.
        app_.connection().spectate("");
        app_.switchScreen(std::make_unique<GameScreen>(
            app_, Color::White, std::string{}, std::nullopt, false,
            std::string{}, std::string{}, std::string{}, false, true));
        return;
    } else if (browseTarget_ == BrowseTarget::Challenge) {
        // Play a friend (18.1): the screen owns the live link and
        // disconnects on exit; the drawer's TC/variant picks seed its
        // cyclers.
        std::string joinName = mine && app_.profile().has_value()
            ? app_.profile()->name : name();
        app_.switchScreen(std::make_unique<ChallengeScreen>(
            app_, timeControl(), variant(), std::move(joinName)));
        return;
    } else if (browseTarget_ == BrowseTarget::Lobby) {
        // Open-game lobby (18.2): same browse-only link discipline.
        std::string joinName = mine && app_.profile().has_value()
            ? app_.profile()->name : name();
        app_.switchScreen(std::make_unique<LobbyScreen>(
            app_, std::move(joinName)));
        return;
    } else if (browseTarget_ == BrowseTarget::Friends) {
        // Friends (19.2): accounts only, but the refusal comes from the
        // server so the screen can show it.
        std::string joinName = mine && app_.profile().has_value()
            ? app_.profile()->name : name();
        app_.switchScreen(std::make_unique<FriendsScreen>(
            app_, std::move(joinName)));
        return;
    } else if (browseTarget_ == BrowseTarget::Daily) {
        // Daily games (22.4): accounts only; the server's refusal shows
        // in the screen's status line. Same browse-only link discipline.
        app_.switchScreen(std::make_unique<DailyScreen>(app_));
        return;
    } else
        app_.switchScreen(std::make_unique<HistoryScreen>(app_, mine, true));
}

// Browsing: connect WITHOUT joining a queue; the archive list filters
// itself when this connection is (or will be) a logged-in account, the
// leaderboard is the global top-N either way.
void ConnectScreen::startBrowse(BrowseTarget target)
{
    if (phase_ != ConnectPhase::Idle) return;
    // TV needs no identity (18.4); every other browse target is a
    // named connection (archive's "my games" filter, arena/challenge
    // guest names).
    const bool needsName = target != BrowseTarget::Watch;
    if (needsName && name().empty()) return;

    const auto portNum = parsePort(fields_[1].text());
    if (!portNum) {
        error_.setText(tr("Port must be 1-65535"));
        return;
    }

    // An unnamed TV dial keeps the previously saved name (a cleared field
    // must not erase the player's remembered identity).
    app_.setLastConnection(fields_[0].text(), fields_[1].text(),
                           name().empty() ? app_.lastName() : name());
    app_.clearProfile();
    error_.setText("");
    browseTarget_ = target;
    phase_ = ConnectPhase::ConnectingBrowse;
    status_.setText(tr("Connecting..."));
    for (auto& field : fields_) field.setEnabled(false);
    app_.connection().connect(fields_[0].text(), *portNum);
}

void ConnectScreen::handleEvent(const sf::Event& event)
{
    // Audit 2.2: Escape must work while queued too — the old
    // WaitingForOpponent early-return dropped every event, turning the
    // queue screen into a dead end (the only exits were an opponent
    // arriving or killing the process).
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (phase_ != ConnectPhase::Idle) app_.connection().disconnect();
            app_.goBack();
            return;
        }
    }
    if (phase_ == ConnectPhase::WaitingForOpponent) return;

    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Tab) {
            cycleField(kp->shift);
            return;
        }
        if (kp->code == sf::Keyboard::Key::Enter) {
            if (!name().empty()
                && (phase_ == ConnectPhase::Idle
                    || phase_ == ConnectPhase::AwaitingProfile))
                tryConnectOrRetry();
            return;
        }
    }

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);

    for (int i = 0; i < static_cast<int>(FieldCount); ++i) {
        if (fields_[i].handleEvent(event, local)) {
            if (event.is<sf::Event::MouseButtonPressed>())
                activeField_ = static_cast<std::size_t>(i);
            return;
        }
    }

    if ((phase_ == ConnectPhase::Idle && !name().empty())
        || phase_ == ConnectPhase::AwaitingProfile)
        connectBtn_.handleEvent(event, local);
    if (phase_ == ConnectPhase::Idle && !name().empty()) {
        archiveBtn_.handleEvent(event, local);
        leaderboardBtn_.handleEvent(event, local);
        arenaBtn_.handleEvent(event, local);
        watchBtn_.handleEvent(event, local);
        challengeBtn_.handleEvent(event, local);
        if (!embedded_)
            dailyBtn_.handleEvent(event, local);
        tcBtn_.handleEvent(event, local);
        variantBtn_.handleEvent(event, local);
    }
}

void ConnectScreen::update(float dtSec)
{
    for (auto& field : fields_) field.update(dtSec);

    if (phase_ == ConnectPhase::Idle) return;

    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();
        if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            // Opponent rating is only meaningful for rated games; guests
            // would otherwise see the default 1500 ± 350 as noise.
            std::optional<std::pair<double, double>> opponentRating;
            if (welcome->rated)
                opponentRating = std::make_pair(welcome->rating, welcome->deviation);
            app_.switchScreen(std::make_unique<GameScreen>(
                app_, welcome->color, welcome->opponent, opponentRating,
                welcome->rated, welcome->timeControl, welcome->resumeToken,
                welcome->startFen, welcome->arena, false, welcome->rounds,
                welcome->variant));
            return;
        }
        if (auto* profileMsg = std::get_if<chess::net::ProfileMsg>(&msg)) {
            app_.setProfile(*profileMsg);
            if (phase_ == ConnectPhase::AwaitingProfile) {
                if (browseTarget_ != BrowseTarget::None) {
                    // switchScreen destroys this screen in place (12.3
                    // rule): nothing of `this` may be touched after.
                    openBrowseTarget();
                    return;
                } else {
                    phase_ = ConnectPhase::WaitingForOpponent;
                    status_.setText(tr("Waiting for opponent..."));
                    app_.connection().join(name(), timeControl(), variant());
                }
            }
            continue;
        }
        if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            if (phase_ == ConnectPhase::AwaitingProfile) {
                // Bad password / unknown name with empty password: keep the
                // connection so the user can fix the fields and retry.
                error_.setText(err->message);
                status_.setText(tr("Fix the fields and press Enter to retry."));
                status_.setColor(ui::pal::textFaded);
                for (auto& field : fields_) field.setEnabled(true);
                notifyFailure(); // a collapsed drawer must show this
                return;
            }
            error_.setText(err->message);
            phase_ = ConnectPhase::Idle;
            status_.setText("");
            for (auto& field : fields_) field.setEnabled(true);
            app_.connection().disconnect();
            notifyFailure();
            return;
        }
        if (std::holds_alternative<chess::net::OpponentLeftMsg>(msg)) {
            phase_ = ConnectPhase::Idle;
            status_.setText(tr("Opponent left. Try again."));
            for (auto& field : fields_) field.setEnabled(true);
            app_.connection().disconnect();
            notifyFailure();
            return;
        }
    }

    if (phase_ == ConnectPhase::Connecting &&
        app_.connection().state() == ConnectionState::Connected)
    {
        if (!password().empty()) {
            phase_ = ConnectPhase::AwaitingProfile;
            status_.setText(tr("Logging in..."));
            app_.connection().send(
                chess::net::LoginMsg{name(), password()});
        } else {
            phase_ = ConnectPhase::WaitingForOpponent;
            status_.setText(tr("Waiting for opponent..."));
            app_.connection().join(name(), timeControl(), variant());
        }
    }
    else if (phase_ == ConnectPhase::ConnectingBrowse &&
        app_.connection().state() == ConnectionState::Connected)
    {
        // Archives need the profile only for the "my games" filter, the
        // leaderboard not at all; the login still refreshes last_seen/RD.
        // TV never logs in (18.4): watching is anonymous.
        if (browseTarget_ != BrowseTarget::Watch && !password().empty()) {
            phase_ = ConnectPhase::AwaitingProfile;
            status_.setText(tr("Logging in..."));
            app_.connection().send(
                chess::net::LoginMsg{name(), password()});
        } else {
            // switchScreen destroys this screen in place (12.3 rule):
            // nothing of `this` may be touched after.
            openBrowseTarget();
            return;
        }
    }

    if (app_.connection().state() == ConnectionState::Disconnected) {
        if (phase_ == ConnectPhase::Connecting
            || phase_ == ConnectPhase::ConnectingBrowse
            || phase_ == ConnectPhase::AwaitingProfile
            || phase_ == ConnectPhase::WaitingForOpponent) {
            error_.setText(app_.connection().error().empty()
                ? tr("Connection failed") : app_.connection().error());
            phase_ = ConnectPhase::Idle;
            status_.setText("");
            for (auto& field : fields_) field.setEnabled(true);
            notifyFailure();
        }
    }
}

// 17.4: fires the hub's expand-the-drawer hook on a dead attempt. The
// standalone screen leaves the hook unset — a plain no-op.
void ConnectScreen::notifyFailure()
{
    if (onFailure_)
        onFailure_();
}

void ConnectScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    for (int i = 0; i < static_cast<int>(FieldCount); ++i) {
        labels_[i].draw(window, font);
        fields_[i].draw(window, font);
    }

    if (phase_ != ConnectPhase::WaitingForOpponent && !name().empty())
        connectBtn_.draw(window, font);
    if (phase_ == ConnectPhase::Idle && !name().empty()) {
        archiveBtn_.draw(window, font);
        leaderboardBtn_.draw(window, font);
        arenaBtn_.draw(window, font);
        watchBtn_.draw(window, font);
        challengeBtn_.draw(window, font);
        if (!embedded_)
            dailyBtn_.draw(window, font);
    }
    tcLabel_.draw(window, font);
    if (phase_ == ConnectPhase::Idle)
        tcBtn_.draw(window, font);
    variantLabel_.draw(window, font);
    if (phase_ == ConnectPhase::Idle)
        variantBtn_.draw(window, font);

    float statusY = BtnY + 104.f; // layoutWidgets' status row (below all
                                  // three button rows)
    if (!error_.text().empty()) {
        drawClippedLabel(error_, window, font, offsetX_ + StartX, statusY);
        statusY += 30.f;
    }
    if (!status_.text().empty()) {
        drawClippedLabel(status_, window, font, offsetX_ + StartX, statusY);
    }

    title_.draw(window, font);
    hint_.draw(window, font);
}

} // namespace chess::client