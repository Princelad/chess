#include "game_over_screen.h"

#include "report_reasons.h"
#include "ui/strings.h"
#include "ui/theme.h"
#include "analysis_screen.h"
#include "game_screen.h"
#include "history_screen.h"
#include "profile_screen.h"
#include "report_screen.h"
#include "tournament_lobby_screen.h"
#include "widgets/layout.h"

namespace chess::client {

using ui::strings::tr;
using ui::strings::format;

namespace {
constexpr float BtnW = 200.f;
constexpr float BtnH = 40.f;
constexpr float OfferBtnW = 180.f;
constexpr float ResultY = 165.f;
constexpr float ReasonY = 210.f;
constexpr float StatusY = 250.f;
constexpr float OfferY = 285.f;
constexpr float RematchY = 335.f;
constexpr float ArchiveBtnY = 385.f;
constexpr float AnalyzeBtnY = 435.f;
constexpr float MenuBtnY = 485.f;
// 15.6 card backdrop: spans the result header down past the hint line.
constexpr float CardW = 560.f;
constexpr float CardTop = ResultY - 35.f;
constexpr float CardBottom = MenuBtnY + BtnH + 42.f;
}

GameOverScreen::GameOverScreen(App& app,
                               net::GameResult result,
                               net::GameOverReason reason,
                               Board initialBoard,
                               std::vector<chess::Move> moves,
                               std::vector<std::string> sanMoves,
                               bool arena,
                               const std::string& arenaTimeControl,
                               const std::string& arenaVariant,
                               int arenaRounds,
                               const std::string& opponentName)
    : app_(app)
    , initialBoard_(std::move(initialBoard))
    , moves_(std::move(moves))
    , sanMoves_(std::move(sanMoves))
    , arena_(arena)
    , arenaTimeControl_(arenaTimeControl)
    , arenaVariant_(arenaVariant)
    , arenaRounds_(arenaRounds)
    , opponentName_(opponentName)
{
    std::string reasonStr;
    switch (reason) {
        case net::GameOverReason::Checkmate:          reasonStr = tr("Checkmate"); break;
        case net::GameOverReason::Stalemate:          reasonStr = tr("Stalemate"); break;
        case net::GameOverReason::FiftyMove:          reasonStr = tr("Fifty-move rule"); break;
        case net::GameOverReason::Repetition:         reasonStr = tr("Threefold repetition"); break;
        case net::GameOverReason::InsufficientMaterial: reasonStr = tr("Insufficient material"); break;
        case net::GameOverReason::Resignation:        reasonStr = tr("Resignation"); break;
        case net::GameOverReason::Disconnection:      reasonStr = tr("Disconnection"); break;
        case net::GameOverReason::Abort:              reasonStr = tr("Aborted"); break;
        case net::GameOverReason::AgreedDraw:         reasonStr = tr("Draw by agreement"); break;
        case net::GameOverReason::Timeout:            reasonStr = tr("Won on time"); break;
        case net::GameOverReason::KingToCenter:       reasonStr = tr("King reached the centre"); break;
        case net::GameOverReason::ThreeChecks:        reasonStr = tr("Three checks"); break;
        case net::GameOverReason::AntichessWin:       reasonStr = tr("No material left"); break;
        case net::GameOverReason::VariantDraw:        reasonStr = tr("Variant draw"); break;
        default:                                      reasonStr = tr("Unknown"); break;
    }

    std::string resultStr;
    switch (result) {
        case net::GameResult::WhiteWins:   resultStr = tr("White wins"); break;
        case net::GameResult::BlackWins:   resultStr = tr("Black wins"); break;
        case net::GameResult::Draw:        resultStr = tr("Draw"); break;
        case net::GameResult::Resignation: resultStr = tr("Resignation"); break;
        case net::GameResult::Abort:       resultStr = tr("Game aborted"); break;
        default:                           resultStr = tr("Unknown"); break;
    }

    switch (result) {
        case net::GameResult::Draw:
            resultText_ = resultStr;
            reasonText_ = reasonStr;
            break;
        case net::GameResult::Abort:
            resultText_ = resultStr;
            break;
        default:
            resultText_ = format("{0} - {1}", {reasonStr, resultStr});
            break;
    }

    resultLabel_.setText(resultText_);
    resultLabel_.setFontSize(ui::type::Result);
    resultLabel_.setColor(ui::pal::white);

    reasonLabel_.setText(format("({0})", {reasonText_}));
    reasonLabel_.setFontSize(ui::type::Heading);
    reasonLabel_.setColor(ui::pal::textMuted);

    statusLabel_.setFontSize(ui::type::Body);
    statusLabel_.setColor(ui::pal::warnSoft);

    hint_.setText(tr("Tab to switch, Enter to select"));
    hint_.setFontSize(ui::type::Body);
    hint_.setColor(ui::pal::textGhost);

    rematchBtn_.setLabel(tr("Rematch"));
    rematchBtn_.setStyle(ui::buttonSuccess());
    rematchBtn_.setOnClick([this] { activateRematch(); });

    // Arena game (12.3): the rematch row is the lobby return instead —
    // the server refuses rematch offers on tournament games; the next
    // arena pairing is the "again" channel and arrives in the lobby (or
    // right here, pulling this seat back into GameScreen automatically).
    if (arena_) {
        rematchBtn_.setLabel(arenaRounds_ > 0 ? tr("Return to Swiss")
                                              : tr("Return to arena"));
        rematchBtn_.setOnClick([this] { activateArenaLobby(); });
    }

    offerAcceptBtn_.setLabel(tr("Accept"));
    offerAcceptBtn_.setStyle(ui::buttonSuccess());
    offerAcceptBtn_.setOnClick([this] { acceptRematch(); });

    offerDeclineBtn_.setLabel(tr("Decline"));
    offerDeclineBtn_.setStyle(ui::buttonDangerMuted());
    offerDeclineBtn_.setOnClick([this] { declineRematch(); });

    analyzeBtn_.setLabel(tr("Analyze"));
    analyzeBtn_.setStyle(ui::buttonInfo());
    analyzeBtn_.setOnClick([this] { activateAnalyze(); });

    // 16.3 + 20: the report needs an engine (spawned on demand, post-game —
    // user-visible demand, the 16.1 contract) and a move chain to analyze.
    // A finished game with no moves has nothing to report, and an engine
    // cannot judge the rule-changing variants.
    const bool enginePlayable = chess::variantEnginePlayable(
        chess::variantFromTag(arenaVariant_).value_or(chess::Variant::Standard));
    analyzeBtn_.setEnabled(!moves_.empty() && enginePlayable);
    reportBtn_.setLabel(tr("Report"));
    reportBtn_.setStyle(ui::buttonInfo());
    reportBtn_.setOnClick([this] { activateReport(); });
    reportBtn_.setEnabled(!sanMoves_.empty() && enginePlayable
        && app_.evalHarness().ensureEngine()
        && app_.evalHarness().hasEngine());

    archiveBtn_.setLabel(tr("Match archive"));
    archiveBtn_.setStyle(ui::buttonBlue());
    archiveBtn_.setOnClick([this] { activateArchive(); });
    // Browsing needs the live socket of the just-finished game.
    archiveBtn_.setEnabled(
        app_.connection().state() == ConnectionState::Connected);

    profileBtn_.setLabel(tr("Profile"));
    profileBtn_.setStyle(ui::buttonBlue());
    profileBtn_.setOnClick([this] { activateProfile(); });
    profileBtn_.setEnabled(!opponentName_.empty()
        && app_.connection().state() == ConnectionState::Connected);

    ui::ButtonStyle reasonStyle = ui::buttonCycle();
    reasonStyle.textSize = 14;
    reportReasonBtn_.setStyle(reasonStyle);
    reportReasonBtn_.setOnClick([this] { cycleReportReason(); });
    updateReportReasonLabel();
    reportReasonBtn_.setEnabled(!opponentName_.empty()
        && app_.connection().state() == ConnectionState::Connected);

    reportPlayerBtn_.setLabel(tr("Report player"));
    reportPlayerBtn_.setStyle(ui::buttonDangerMuted());
    reportPlayerBtn_.setOnClick([this] { activateReportPlayer(); });
    reportPlayerBtn_.setEnabled(!opponentName_.empty()
        && app_.connection().state() == ConnectionState::Connected);

    menuBtn_.setLabel(tr("Menu"));
    menuBtn_.setIcon(ui::icons::IconKind::ArrowBack);
    menuBtn_.setStyle(ui::buttonPlain());
    menuBtn_.setOnClick([this] { activateMenu(); });

    layoutWidgets();

    backdrop_.setRect(sf::FloatRect(
        sf::Vector2f((App::WindowWidth - CardW) / 2.f, CardTop),
        sf::Vector2f(CardW, CardBottom - CardTop)));

    rematchBtn_.setFocused(true);
}

void GameOverScreen::layoutWidgets()
{
    const sf::FloatRect area(
        sf::Vector2f(0.f, 0.f),
        sf::Vector2f(App::WindowWidth, App::WindowHeight));
    (void)area;
    const sf::Vector2f btnSize(BtnW, BtnH);

    auto rb = resultLabel_.bounds(app_.font());
    resultLabel_.setPosition({
        (App::WindowWidth - rb.size.x) / 2.f - rb.position.x, ResultY
    });

    auto rr = reasonLabel_.bounds(app_.font());
    reasonLabel_.setPosition({
        (App::WindowWidth - rr.size.x) / 2.f - rr.position.x, ReasonY
    });

    auto sb = statusLabel_.bounds(app_.font());
    statusLabel_.setPosition({
        (App::WindowWidth - sb.size.x) / 2.f - sb.position.x, StatusY
    });

    // The two answer buttons sit side by side on the offer row.
    const float offerGap = 20.f;
    const float offerTotal = OfferBtnW * 2.f + offerGap;
    offerAcceptBtn_.setRect(sf::FloatRect(
        sf::Vector2f((App::WindowWidth - offerTotal) / 2.f, OfferY),
        sf::Vector2f(OfferBtnW, BtnH)));
    offerDeclineBtn_.setRect(sf::FloatRect(
        sf::Vector2f((App::WindowWidth - offerTotal) / 2.f + OfferBtnW
                     + offerGap, OfferY),
        sf::Vector2f(OfferBtnW, BtnH)));

    rematchBtn_.setRect(layout::centerIn(
        sf::FloatRect(sf::Vector2f(0.f, RematchY),
                      sf::Vector2f(App::WindowWidth, BtnH)), btnSize));

    // 19.3: Profile | Match archive share the archive row (two half-width
    // buttons like the Analyze | Report pair).
    {
        const float pairGap = 20.f;
        const float pairTotal = OfferBtnW * 2.f + pairGap;
        const float pairLeft = (App::WindowWidth - pairTotal) / 2.f;
        profileBtn_.setRect(sf::FloatRect(
            sf::Vector2f(pairLeft, ArchiveBtnY),
            sf::Vector2f(OfferBtnW, BtnH)));
        archiveBtn_.setRect(sf::FloatRect(
            sf::Vector2f(pairLeft + OfferBtnW + pairGap, ArchiveBtnY),
            sf::Vector2f(OfferBtnW, BtnH)));
    }

    if (!moves_.empty()) {
        // Analyze | Report sit side by side on the analyze row (the offer
        // row's width pair: two 180 px buttons, 20 px apart, centered).
        const float pairTotal = OfferBtnW * 2.f + offerGap;
        const float pairLeft = (App::WindowWidth - pairTotal) / 2.f;
        analyzeBtn_.setRect(sf::FloatRect(
            sf::Vector2f(pairLeft, AnalyzeBtnY),
            sf::Vector2f(OfferBtnW, BtnH)));
        reportBtn_.setRect(sf::FloatRect(
            sf::Vector2f(pairLeft + OfferBtnW + offerGap, AnalyzeBtnY),
            sf::Vector2f(OfferBtnW, BtnH)));
    } else {
        analyzeBtn_.setEnabled(false);
        reportBtn_.setEnabled(false);
    }

    // Reason | Report player | Menu share the bottom row (23.5): a compact
    // reason cycler sits beside the submit button inside the card.
    {
        const float gap = 10.f;
        constexpr float reasonW = 180.f;
        constexpr float reportW = 170.f;
        constexpr float menuW = 130.f;
        const float total = reasonW + reportW + menuW + 2.f * gap;
        const float left = (App::WindowWidth - total) / 2.f;
        reportReasonBtn_.setRect(sf::FloatRect(
            sf::Vector2f(left, MenuBtnY), sf::Vector2f(reasonW, BtnH)));
        reportPlayerBtn_.setRect(sf::FloatRect(
            sf::Vector2f(left + reasonW + gap, MenuBtnY),
            sf::Vector2f(reportW, BtnH)));
        menuBtn_.setRect(sf::FloatRect(
            sf::Vector2f(left + reasonW + gap + reportW + gap, MenuBtnY),
            sf::Vector2f(menuW, BtnH)));
    }

    const float hintY = MenuBtnY + BtnH + 14.f;
    auto hb = hint_.bounds(app_.font());
    hint_.setPosition({
        (App::WindowWidth - hb.size.x) / 2.f - hb.position.x, hintY
    });
}

void GameOverScreen::setStatusText(const std::string& text)
{
    statusLabel_.setText(text);
    if (!text.empty()) {
        auto sb = statusLabel_.bounds(app_.font());
        statusLabel_.setPosition({
            (App::WindowWidth - sb.size.x) / 2.f - sb.position.x, StatusY
        });
    }
}

void GameOverScreen::enterIdleRematch(const std::string& note)
{
    rematchPhase_ = RematchPhase::Idle;
    rematchBtn_.setEnabled(true);
    offerAcceptBtn_.setEnabled(false);
    offerDeclineBtn_.setEnabled(false);
    setStatusText(note);
}

void GameOverScreen::activateRematch()
{
    if (rematchPhase_ != RematchPhase::Idle) return;
    if (app_.connection().state() != ConnectionState::Connected) {
        setStatusText(tr("Not connected - no rematch"));
        return;
    }
    if (app_.connection().send(chess::net::RematchRequestMsg{})) {
        rematchPhase_ = RematchPhase::Sent;
        rematchBtn_.setEnabled(false);
        setStatusText(tr("Rematch offered - waiting for the opponent..."));
    }
}

void GameOverScreen::activateArenaLobby()
{
    if (!arena_) return;
    // Analyze/Report disconnect the match link, and the arena lobby never
    // reconnects on its own (its join waits for a live connection forever):
    // refuse with a note instead of opening a dead lobby.
    if (app_.connection().state() != ConnectionState::Connected) {
        setStatusText(arenaRounds_ > 0
            ? tr("Not connected - return to the Swiss event from the menu")
            : tr("Not connected - return to the arena from the menu"));
        return;
    }
    // The join name rides along for guests (the server ignores it on
    // authenticated connections); members re-affirm idempotently.
    std::string joinName;
    if (app_.profile().has_value() && !app_.profile()->isGuest)
        joinName = app_.profile()->name;
    else
        joinName = app_.lastName();
    app_.switchScreen(std::make_unique<TournamentLobbyScreen>(
        app_, arenaTimeControl_, arenaVariant_, std::move(joinName),
        arenaRounds_));
}

void GameOverScreen::activateMenu()
{
    app_.connection().disconnect();
    // Audit 9.3: home (hub by default) — the legacy menu only for
    // `general.entry` opt-outs. The old hard-wired MenuScreen dumped hub
    // players into a screen they never came from.
    app_.goHome();
}

void GameOverScreen::acceptRematch()
{
    if (rematchPhase_ != RematchPhase::Offered) return;
    // The fresh WelcomeMsg of the server's rematched game does the switch;
    // both answer paths are disabled immediately to keep a double click
    // from sending two accepts.
    if (app_.connection().send(chess::net::RematchAcceptMsg{})) {
        rematchPhase_ = RematchPhase::Sent;
        offerAcceptBtn_.setEnabled(false);
        offerDeclineBtn_.setEnabled(false);
        setStatusText(tr("Starting the rematch..."));
    }
}

void GameOverScreen::declineRematch()
{
    if (rematchPhase_ != RematchPhase::Offered) return;
    if (app_.connection().send(chess::net::RematchDeclineMsg{})) {
        // No echo comes back for a plain decline (it is not the request).
        enterIdleRematch(tr("Rematch declined"));
    }
}

void GameOverScreen::activateAnalyze()
{
    if (moves_.empty()) return;
    // 21.1: the analysis screen's opening explorer reads the archive over
    // this link, and it pumps the connection itself (audit 9.2), so the
    // match link stays up; a pairing still hands over from there.
    app_.pushScreen(std::make_unique<AnalysisScreen>(
        app_, initialBoard_, moves_, sanMoves_, resultText_));
}

void GameOverScreen::activateReport()
{
    if (sanMoves_.empty()) return;
    app_.connection().disconnect();
    app_.pushScreen(std::make_unique<ReportScreen>(
        app_, initialBoard_, moves_, sanMoves_, resultText_));
}

void GameOverScreen::activateArchive()
{
    if (app_.connection().state() != ConnectionState::Connected) return;
    const bool mine = app_.profile().has_value()
        && !app_.profile()->isGuest;
    // Pushed so Esc from the archive drops back to this game-over screen.
    app_.pushScreen(std::make_unique<HistoryScreen>(app_, mine));
}

void GameOverScreen::activateProfile()
{
    if (opponentName_.empty()) return;
    if (app_.connection().state() != ConnectionState::Connected) return;
    // Pushed: the result screen keeps the link (and the rematch
    // conversation); the profile keeps the heartbeat and hands everything
    // else back.
    app_.pushScreen(std::make_unique<ProfileScreen>(app_, opponentName_));
}

void GameOverScreen::cycleReportReason()
{
    reportReason_ = report::nextReason(reportReason_);
    updateReportReasonLabel();
}

void GameOverScreen::updateReportReasonLabel()
{
    reportReasonBtn_.setLabel(format(tr("Reason: {0}"),
        {tr(report::reasonAt(reportReason_))}));
}

void GameOverScreen::activateReportPlayer()
{
    if (opponentName_.empty()) return;
    if (app_.connection().state() != ConnectionState::Connected) return;
    // 23.5: no ack on the wire; a failed send reports, and a stored report
    // disables the button so one finished game reports once.
    if (app_.connection().send(chess::net::ReportPlayerMsg{
            opponentName_, report::reasonAt(reportReason_)})) {
        reportPlayerBtn_.setEnabled(false);
        reportReasonBtn_.setEnabled(false);
        setStatusText(tr("Report sent"));
    } else {
        setStatusText(tr("Connection lost - report not sent"));
    }
}

void GameOverScreen::cycleFocus()
{
    Button* order[] = {&rematchBtn_, &offerAcceptBtn_, &offerDeclineBtn_,
                       &profileBtn_, &archiveBtn_, &reportReasonBtn_,
                       &reportPlayerBtn_, &analyzeBtn_, &reportBtn_,
                       &menuBtn_};
    constexpr int kFocusCount = 10;
    for (int step = 1; step <= kFocusCount; ++step) {
        const int next = (focus_ + step) % kFocusCount;
        const bool visible = order[next] != &offerAcceptBtn_
            && order[next] != &offerDeclineBtn_;
        if (visible && order[next]->isEnabled()) {
            focus_ = next;
            for (int i = 0; i < kFocusCount; ++i)
                order[i]->setFocused(false);
            order[focus_]->setFocused(true);
            return;
        }
    }
}

void GameOverScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            activateMenu();
            return;
        }
        if (kp->code == sf::Keyboard::Key::Tab) {
            cycleFocus();
            return;
        }
    }

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);

    if (rematchBtn_.handleEvent(event, local)) return;
    if (rematchPhase_ == RematchPhase::Offered) {
        if (offerAcceptBtn_.handleEvent(event, local)) return;
        if (offerDeclineBtn_.handleEvent(event, local)) return;
    }
    if (profileBtn_.handleEvent(event, local)) return;
    if (archiveBtn_.handleEvent(event, local)) return;
    if (reportReasonBtn_.handleEvent(event, local)) return;
    if (reportPlayerBtn_.handleEvent(event, local)) return;
    if (menuBtn_.handleEvent(event, local)) return;
    if (moves_.empty()) return;
    if (analyzeBtn_.handleEvent(event, local)) return;
    if (reportBtn_.handleEvent(event, local)) return;
}

void GameOverScreen::update(float /*dtSec*/)
{
    // The result screen now owns the live socket (11.7): it must pump the
    // connection so pings keep flowing and the rematch conversation
    // (offer, answer, the rematched game's WelcomeMsg) arrives here.
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();

        if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            // The rematched game: same construction as the connect flow's
            // pairing path — a fresh screen, colors already swapped by the
            // server, the new seat's resume token riding along.
            std::optional<std::pair<double, double>> opponentRating;
            if (welcome->rated)
                opponentRating = std::make_pair(welcome->rating,
                                                welcome->deviation);
            setStatusText("");
            app_.switchScreen(std::make_unique<GameScreen>(
                app_, welcome->color, welcome->opponent, opponentRating,
                welcome->rated, welcome->timeControl, welcome->resumeToken,
                welcome->startFen, welcome->arena, false, welcome->rounds,
                welcome->variant));
            return;
        }
        if (std::holds_alternative<chess::net::ServerRematchRequestMsg>(msg)) {
            // The opponent asks for a rematch: the answer row replaces the
            // question mark, focus jumps to Accept for a fast yes.
            rematchPhase_ = RematchPhase::Offered;
            rematchBtn_.setEnabled(false);
            offerAcceptBtn_.setEnabled(true);
            offerDeclineBtn_.setEnabled(true);
            setStatusText(tr("Opponent offers a rematch"));
            offerAcceptBtn_.setFocused(true);
            rematchBtn_.setFocused(false);
            offerDeclineBtn_.setFocused(false);
            focus_ = 1;
            continue;
        }
        if (auto* decline = std::get_if<chess::net::ServerRematchDeclineMsg>(
                &msg)) {
            enterIdleRematch(decline->withdrawn
                                 ? tr("Rematch offer withdrawn")
                                 : tr("Rematch declined"));
            continue;
        }
        if (auto* profileMsg = std::get_if<chess::net::ProfileMsg>(&msg)) {
            app_.setProfile(*profileMsg);
            continue;
        }
        if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            // A failed request/error clears whatever rematch state this
            // screen was in (the server has none pending for us).
            enterIdleRematch(err->message);
            continue;
        }
    }
}

void GameOverScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    // 15.6: card chrome first; the stack reads on it.
    backdrop_.draw(window);

    resultLabel_.draw(window, font);
    if (!reasonText_.empty())
        reasonLabel_.draw(window, font);
    if (!statusLabel_.text().empty())
        statusLabel_.draw(window, font);

    if (rematchPhase_ == RematchPhase::Offered) {
        offerAcceptBtn_.draw(window, font);
        offerDeclineBtn_.draw(window, font);
    } else {
        rematchBtn_.draw(window, font);
    }
    profileBtn_.draw(window, font);
    archiveBtn_.draw(window, font);
    if (!moves_.empty()) {
        analyzeBtn_.draw(window, font);
        reportBtn_.draw(window, font);
    }
    reportReasonBtn_.draw(window, font);
    reportPlayerBtn_.draw(window, font);
    menuBtn_.draw(window, font);

    hint_.draw(window, font);
}

} // namespace chess::client
