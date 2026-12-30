#include "daily_screen.h"

#include "canvas_layout.h"
#include "daily_games.h"
#include "game_screen.h"
#include "keyboard.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "ui_helpers.h"

#include <chess/fen.h>
#include <chess/movegen.h>
#include <chess/san.h>

#include <algorithm>
#include <ctime>
#include <utility>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {

constexpr float ListPanelY = 40.f;
constexpr float ListPanelW = 620.f;
constexpr float ListPanelH = 560.f;
constexpr float ListRowH = 28.f;
constexpr float ListRowStep = 30.f;
constexpr float ListRowsY = 232.f;

constexpr chess::Variant VariantPresets[] = {
    chess::Variant::Standard, chess::Variant::Chess960,
    chess::Variant::KingOfTheHill, chess::Variant::ThreeCheck,
    chess::Variant::Antichess, chess::Variant::Crazyhouse,
};
constexpr int VariantPresetCount =
    static_cast<int>(sizeof(VariantPresets) / sizeof(VariantPresets[0]));
constexpr int DayPresets[] = { 1, 3, 7, 14 };

std::int64_t nowSeconds()
{
    return static_cast<std::int64_t>(std::time(nullptr));
}

} // namespace

DailyScreen::DailyScreen(App& app)
    : app_(app)
    , panelX_(canvas::centeredX(app.canvasWidth(), ListPanelW))
    , bg_(sf::FloatRect(sf::Vector2f(panelX_, ListPanelY),
                        sf::Vector2f(ListPanelW, ListPanelH)),
          ui::pal::bgPanel, ui::overlay::panelStroke, 1.f)
{
    const std::string savedVariant = app_.config().get("general.variant", "");
    for (int i = VariantPresetCount; i-- > 0;) {
        if (savedVariant == chess::variantTag(VariantPresets[i])) {
            variantIndex_ = i;
            break;
        }
    }
    const int savedDays = app_.config().getInt("daily.days_per_move", 3);
    for (int i = static_cast<int>(sizeof(DayPresets) / sizeof(DayPresets[0]));
         i-- > 0;) {
        if (savedDays == DayPresets[i]) {
            daysIndex_ = i;
            break;
        }
    }

    title_.setText(tr("Daily games"));
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::textPrimary);

    status_.setFontSize(15);
    status_.setColor(ui::pal::textSoft);

    ui::ButtonStyle cycle = ui::buttonSubtle();
    cycle.textSize = 15;

    variantBtn_.setStyle(cycle);
    variantBtn_.setOnClick([this] { cycleVariant(); });
    daysBtn_.setStyle(cycle);
    daysBtn_.setOnClick([this] { cycleDays(); });
    updateCycleLabels();

    createBtn_.setLabel(tr("Create game"));
    createBtn_.setStyle(ui::buttonPrimary());
    createBtn_.setOnClick([this] { createGame(); });

    joinField_.setMaxLength(18);
    joinField_.setPlaceholder(tr("Game id"));
    joinField_.setOnCommit([this] { joinById(); });

    joinBtn_.setLabel(tr("Join"));
    joinBtn_.setStyle(ui::buttonSecondary());
    joinBtn_.setOnClick([this] { joinById(); });

    backBtn_.setLabel(tr("OK"));
    backBtn_.setStyle(ui::buttonSecondary());
    backBtn_.setOnClick([this] { leaveScreen(); });

    layoutWidgets();
    request();
}

void DailyScreen::relayout()
{
    panelX_ = canvas::centeredX(app_.canvasWidth(), ListPanelW);
    layoutWidgets();
    rebuildRows();
}

void DailyScreen::layoutWidgets()
{
    const float leftX = panelX_ + 20.f;
    bg_.setRect(sf::FloatRect(sf::Vector2f(panelX_, ListPanelY),
                              sf::Vector2f(ListPanelW, ListPanelH)));
    title_.setPosition({leftX, ListPanelY + 16.f});
    status_.setPosition({leftX, ListPanelY + 54.f});
    variantBtn_.setRect(sf::FloatRect(
        sf::Vector2f(leftX, ListPanelY + 84.f),
        sf::Vector2f(200.f, 32.f)));
    daysBtn_.setRect(sf::FloatRect(
        sf::Vector2f(leftX + 208.f, ListPanelY + 84.f),
        sf::Vector2f(100.f, 32.f)));
    createBtn_.setRect(sf::FloatRect(
        sf::Vector2f(leftX + 316.f, ListPanelY + 84.f),
        sf::Vector2f(140.f, 32.f)));
    joinField_.setRect(sf::FloatRect(
        sf::Vector2f(leftX, ListPanelY + 126.f),
        sf::Vector2f(260.f, 32.f)));
    joinBtn_.setRect(sf::FloatRect(
        sf::Vector2f(leftX + 268.f, ListPanelY + 126.f),
        sf::Vector2f(100.f, 32.f)));
    backBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + ListPanelW - 90.f,
                     ListPanelY + ListPanelH - 42.f),
        sf::Vector2f(70.f, 30.f)));
}

void DailyScreen::updateCycleLabels()
{
    variantBtn_.setLabel(format("Variant: {0}",
        {tr(std::string(chess::variantDisplayName(
            VariantPresets[variantIndex_])))}));
    daysBtn_.setLabel(format("Days: {0}d",
        {std::to_string(DayPresets[daysIndex_])}));
}

void DailyScreen::cycleVariant()
{
    variantIndex_ = (variantIndex_ + 1) % VariantPresetCount;
    app_.config().set("general.variant",
        std::string(chess::variantTag(VariantPresets[variantIndex_])));
    app_.config().save();
    updateCycleLabels();
}

void DailyScreen::cycleDays()
{
    daysIndex_ = (daysIndex_ + 1)
        % static_cast<int>(sizeof(DayPresets) / sizeof(DayPresets[0]));
    app_.config().setInt("daily.days_per_move", DayPresets[daysIndex_]);
    app_.config().save();
    updateCycleLabels();
}

void DailyScreen::request()
{
    phase_ = Phase::Busy;
    rows_.clear();
    topRow_ = 0;
    rebuildRows();
    status_.setText(tr("Loading your daily games..."));
    if (!app_.connection().send(chess::net::DailyListRequestMsg{}))
        status_.setText(tr("Connection lost - leave and connect again."));
}

void DailyScreen::rebuildRows()
{
    rowButtons_.clear();
    if (phase_ != Phase::List || topRow_ >= rows_.size())
        return;

    const std::size_t visible = std::min<std::size_t>(
        PageRows, rows_.size() - topRow_);
    rowButtons_.reserve(visible);
    const std::int64_t now = nowSeconds();
    lastTickSec_ = now;
    for (std::size_t i = topRow_; i < topRow_ + visible; ++i) {
        const auto& row = rows_[i];
        rowButtons_.emplace_back(
            sf::FloatRect(
                sf::Vector2f(panelX_ + 20.f,
                             ListRowsY
                                 + static_cast<float>(i - topRow_) * ListRowStep),
                sf::Vector2f(ListPanelW - 40.f, ListRowH)),
            safeTruncate(dailygames::rowLabel(row, now), 70));
        Button& button = rowButtons_.back();
        ui::ButtonStyle style = dailygames::isYourMove(row)
            ? ui::buttonRowSelected() : ui::buttonRow();
        style.textSize = 15;
        button.setStyle(style);
        const std::int64_t id = row.id;
        button.setOnClick([this, id] { openRow(id); });
    }
}

void DailyScreen::refreshRowLabels(std::int64_t now)
{
    lastTickSec_ = now;
    for (std::size_t i = 0; i < rowButtons_.size()
         && topRow_ + i < rows_.size(); ++i) {
        rowButtons_[i].setLabel(safeTruncate(
            dailygames::rowLabel(rows_[topRow_ + i], now), 70));
    }
}

void DailyScreen::leaveScreen()
{
    // Audit 9.4: browse-only link opened by the connect flow/hub drawer.
    app_.connection().disconnect();
    app_.goBack();
}

void DailyScreen::createGame()
{
    if (!app_.connection().send(chess::net::DailyCreateMsg{
            std::string(chess::variantTag(VariantPresets[variantIndex_])),
            DayPresets[daysIndex_]})) {
        status_.setText(tr("Connection lost - game not created."));
        return;
    }
    status_.setText(tr("Creating a new daily game..."));
}

void DailyScreen::joinById()
{
    const auto id = dailygames::parseGameId(joinField_.text());
    if (!id.has_value()) {
        status_.setText(tr("Enter a numeric game id."));
        return;
    }
    if (!app_.connection().send(chess::net::DailyJoinMsg{*id})) {
        status_.setText(tr("Connection lost - not joined."));
        return;
    }
    status_.setText(format("Joining game {0}...", {std::to_string(*id)}));
}

void DailyScreen::openRow(std::int64_t id)
{
    if (!app_.connection().send(chess::net::DailyOpenMsg{id})) {
        status_.setText(tr("Connection lost - game not opened."));
        return;
    }
    status_.setText(format("Opening game {0}...", {std::to_string(id)}));
}

void DailyScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (joinField_.isFocused()) {
                joinField_.setFocused(false);
                return;
            }
            leaveScreen();
            return;
        }
        if (!joinField_.isFocused()) {
            if (kp->code == sf::Keyboard::Key::Up && topRow_ > 0) {
                --topRow_;
                rebuildRows();
                return;
            }
            if (kp->code == sf::Keyboard::Key::Down
                && rows_.size() > PageRows
                && topRow_ + PageRows < rows_.size()) {
                ++topRow_;
                rebuildRows();
                return;
            }
        }
    }

    if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {
        int steps = static_cast<int>(wheel->delta > 0.f ? wheel->delta
                                                         : -wheel->delta);
        bool moved = false;
        while (steps-- > 0) {
            if (wheel->delta > 0.f && topRow_ > 0) {
                --topRow_;
                moved = true;
            } else if (wheel->delta < 0.f && rows_.size() > PageRows
                       && topRow_ + PageRows < rows_.size()) {
                ++topRow_;
                moved = true;
            }
        }
        if (moved) {
            rebuildRows();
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

    if (joinField_.handleEvent(event, local))
        return;
    if (backBtn_.handleEvent(event, local)) return;
    if (variantBtn_.handleEvent(event, local)) return;
    if (daysBtn_.handleEvent(event, local)) return;
    if (createBtn_.handleEvent(event, local)) return;
    if (joinBtn_.handleEvent(event, local)) return;
    for (auto& row : rowButtons_)
        if (row.handleEvent(event, local)) return;
}

void DailyScreen::update(float dtSec)
{
    joinField_.update(dtSec);

    if (needsRefresh_) {
        needsRefresh_ = false;
        request();
    }

    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();
        if (auto* list = std::get_if<chess::net::DailyListMsg>(&msg)) {
            rows_ = dailygames::sortRows(std::move(list->games));
            phase_ = Phase::List;
            topRow_ = 0;
            status_.setText(rows_.empty()
                ? tr("No daily games yet - create one or join by id.") : "");
            rebuildRows();
        } else if (auto* state = std::get_if<chess::net::DailyStateMsg>(&msg)) {
            needsRefresh_ = true;
            app_.pushScreen(std::make_unique<DailyGameScreen>(app_, *state));
            return;
        } else if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            status_.setText(err->message);
            if (phase_ == Phase::Busy)
                phase_ = Phase::List;
            rebuildRows();
        } else if (auto* notice =
                       std::get_if<chess::net::DailyNoticeMsg>(&msg)) {
            (void)notice;
            needsRefresh_ = true;
        } else if (auto* profileMsg =
                       std::get_if<chess::net::ProfileMsg>(&msg)) {
            app_.setProfile(*profileMsg);
        } else if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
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

    const std::int64_t now = nowSeconds();
    if (phase_ == Phase::List && now != lastTickSec_)
        refreshRowLabels(now);

    const auto state = app_.connection().state();
    if (state != ConnectionState::Connected
        && state != ConnectionState::Connecting) {
        status_.setText(tr("Not connected. Leave and connect again."));
        if (phase_ == Phase::Busy)
            phase_ = Phase::List;
        rebuildRows();
    }
}

void DailyScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    bg_.draw(window);
    title_.draw(window, font);
    status_.draw(window, font);
    variantBtn_.draw(window, font);
    daysBtn_.draw(window, font);
    createBtn_.draw(window, font);
    joinField_.draw(window, font);
    joinBtn_.draw(window, font);

    ui::ScaledText header(font, tr("My games - click to open"), 14);
    header.setFillColor(ui::pal::textMuted);
    header.setPosition({panelX_ + 20.f, ListRowsY - 24.f});
    header.draw(window);

    for (auto& rowButton : rowButtons_)
        rowButton.draw(window, font);
    backBtn_.draw(window, font);
}

// ── DailyGameScreen ─────────────────────────────────────────────────────────

DailyGameScreen::DailyGameScreen(App& app,
                                 const chess::net::DailyStateMsg& state)
    : app_(app)
    , boardView_(static_cast<float>(App::WindowWidth),
                 static_cast<float>(App::WindowHeight),
                 state.row.yourColor == 1 ? Color::Black : Color::White,
                 app.boardTheme(), app.showCoordinates(),
                 app.coordinateStyle())
    , panelLayout_(layout::composeBoardLayout(
          app.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
          layout::BoardLayoutOptions{false, false, false, false, false, true}))
{
    navigator_.setLayout(panelLayout_.moveList, panelLayout_.navRowA);

    resignBtn_.setLabel(tr("Resign"));
    resignBtn_.setStyle(ui::buttonDanger());
    resignBtn_.setOnClick([this] { sendResign(); });

    drawBtn_.setLabel(tr("Draw"));
    drawBtn_.setStyle(ui::buttonSecondary());
    drawBtn_.setOnClick([this] { sendDrawOffer(); });

    acceptBtn_.setLabel(tr("Accept"));
    acceptBtn_.setStyle(ui::buttonPrimary());
    acceptBtn_.setOnClick([this] { sendDrawAnswer(true); });

    declineBtn_.setLabel(tr("Decline"));
    declineBtn_.setStyle(ui::buttonDanger());
    declineBtn_.setOnClick([this] { sendDrawAnswer(false); });

    confirmBtn_.setLabel(tr("Confirm"));
    confirmBtn_.setStyle(ui::buttonPrimary());
    confirmBtn_.setOnClick([this] { sendPendingMove(); });

    cancelBtn_.setLabel(tr("Cancel"));
    cancelBtn_.setStyle(ui::buttonSecondary());
    cancelBtn_.setOnClick([this] { cancelPendingMove(); });

    confirmCheck_.setLabel(tr("Confirm moves"));
    confirmCheck_.setFontSize(14);
    confirmCheck_.setChecked(app_.config().getBool("daily.confirm_moves", false));
    confirmCheck_.setOnToggle([this](bool checked) {
        app_.config().setBool("daily.confirm_moves", checked);
        app_.config().save();
    });

    backBtn_.setLabel(tr("Back"));
    backBtn_.setStyle(ui::buttonSecondary());
    backBtn_.setOnClick([this] { app_.goBack(); });

    layoutPanel();
    applyState(state, true);
}

void DailyGameScreen::relayout()
{
    panelLayout_ = layout::composeBoardLayout(
        app_.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
        layout::BoardLayoutOptions{false, false, false, false, false, true});
    navigator_.setLayout(panelLayout_.moveList, panelLayout_.navRowA);
    layoutPanel();
}

void DailyGameScreen::layoutPanel()
{
    resignBtn_.setRect(panelLayout_.actionRectAt(
        panelLayout_.dailyActionY, 0, 92.f));
    drawBtn_.setRect(panelLayout_.actionRectAt(
        panelLayout_.dailyActionY, 1, 92.f));
    acceptBtn_.setRect(panelLayout_.actionRectAt(
        panelLayout_.dailyActionY, 1, 92.f));
    declineBtn_.setRect(panelLayout_.actionRectAt(
        panelLayout_.dailyActionY, 2, 92.f));
    confirmBtn_.setRect(panelLayout_.actionRectAt(
        panelLayout_.dailyAction2Y, 0, 140.f));
    cancelBtn_.setRect(panelLayout_.actionRectAt(
        panelLayout_.dailyAction2Y, 1, 140.f));
    confirmCheck_.setRect(sf::FloatRect(
        sf::Vector2f(panelLayout_.panelX + panelLayout_.dailyInsetX,
                     panelLayout_.dailyConfirmY),
        sf::Vector2f(200.f, 24.f)));
    backBtn_.setRect(panelLayout_.actionRectAt(
        panelLayout_.dailyBackY, 0, 120.f));
}

void DailyGameScreen::setStatus(std::string text, bool warn)
{
    status_ = std::move(text);
    statusWarn_ = warn;
}

bool DailyGameScreen::liveConn() const
{
    return app_.connection().state() == ConnectionState::Connected;
}

void DailyGameScreen::applyState(const chess::net::DailyStateMsg& state,
                                 bool initial)
{
    moveSent_ = false;
    const bool wasEnd = initial || navigator_.atEnd();
    const int oldPly = navigator_.currentPly();

    row_ = state.row;
    variant_ = chess::variantFromTag(row_.variant)
        .value_or(chess::Variant::Standard);
    boardView_.setFlipped(row_.yourColor == 1);

    auto replay = dailygames::buildReplay(state);
    if (!replay) {
        hasState_ = false;
        setStatus(tr("Could not replay this game."), true);
        return;
    }
    hasState_ = true;
    navigator_.setGame(replay->initialBoard, std::move(replay->moves),
                       std::move(replay->sans));
    if (wasEnd)
        navigator_.goEnd();
    else
        navigator_.goToPly(std::min(oldPly, navigator_.totalPlies()));

    clearBoardInput();
    deselect();
    promo_.reset();
    promoHover_ = -1;
    pendingMove_.reset();
    if (initial)
        keyCursor_ = {4, 4};
    refreshStatus();
}

void DailyGameScreen::refreshStatus()
{
    if (!hasState_) {
        setStatus(tr("Could not replay this game."), true);
        return;
    }
    if (row_.finished) {
        setStatus(format("Finished - {0}",
            {dailygames::resultText(row_)}), false);
        return;
    }
    if (!liveConn()) {
        setStatus(tr("Connection lost - press Back."), true);
        return;
    }
    if (dailygames::isWaiting(row_)) {
        setStatus(format("Waiting for opponent - game id {0}",
            {std::to_string(row_.id)}), false);
        return;
    }
    if (dailygames::isOwnDrawOffer(row_)) {
        setStatus(tr("Draw offered - waiting for reply."), false);
        return;
    }
    if (dailygames::isOpponentDrawOffer(row_)) {
        setStatus(tr("Opponent offered a draw."), false);
        return;
    }
    if (pendingMove_) {
        setStatus(tr("Move pending - press Confirm to send."), false);
        return;
    }
    if (moveSent_) {
        setStatus(tr("Move sent - waiting for server..."), false);
        return;
    }
    if (!navigator_.atEnd()) {
        setStatus(tr("Viewing history - press End or Back to live."), false);
        return;
    }
    if (dailygames::isYourMove(row_)) {
        setStatus(tr("Your move."), false);
        return;
    }
    setStatus(tr("Opponent's move."), false);
}

bool DailyGameScreen::canPlay() const
{
    return hasState_ && liveConn() && !row_.finished
        && !dailygames::isWaiting(row_) && row_.yourTurn
        && navigator_.atEnd() && !pendingMove_ && !promo_ && !moveSent_;
}

bool DailyGameScreen::ownPieceAt(int file, int rank) const
{
    const Piece piece = navigator_.board().pieceAt(squareOf(file, rank));
    const Color mine = row_.yourColor == 1 ? Color::Black : Color::White;
    return !piece.isNone() && piece.color == mine;
}

void DailyGameScreen::selectPiece(int file, int rank)
{
    hl_.selectedSquare = { file, rank };
    hl_.legalMoveTargets.clear();
    const Square from = squareOf(file, rank);
    const auto moves = chess::generateLegalMoves(navigator_.finalBoard());
    for (const auto& m : moves) {
        if (m.from == from)
            hl_.legalMoveTargets.push_back({
                static_cast<int>(chess::fileOf(m.to)),
                static_cast<int>(chess::rankOf(m.to))});
    }
}

void DailyGameScreen::deselect()
{
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
}

void DailyGameScreen::clearBoardInput()
{
    drag_.cancel();
    dragFrom_.reset();
    pressWasOwn_ = false;
    wasSelectedBeforePress_ = false;
}

void DailyGameScreen::tryMove(int targetFile, int targetRank)
{
    if (!canPlay() || !hl_.selectedSquare)
        return;
    const Square from = squareOf(hl_.selectedSquare->first,
                                 hl_.selectedSquare->second);
    const Square to = squareOf(targetFile, targetRank);
    std::vector<chess::Move> matches;
    std::vector<chess::Move> promos;
    const auto legal = chess::generateLegalMoves(navigator_.finalBoard());
    for (const auto& m : legal) {
        if (m.from != from || m.to != to)
            continue;
        if (m.isPromotion())
            promos.push_back(m);
        else
            matches.push_back(m);
    }
    if (!promos.empty()) {
        if (app_.autoQueen()) {
            if (auto q = autoQueenMove(promos)) {
                commitMove(*q);
                return;
            }
        }
        buildPromotion(promos, targetFile, targetRank);
        return;
    }
    if (!matches.empty())
        commitMove(matches.front());
}

void DailyGameScreen::commitMove(const chess::Move& move)
{
    if (!canPlay())
        return;
    pendingMove_ =
        dailygames::moveMessage(row_.id, navigator_.finalBoard(), move);
    deselect();
    if (!app_.config().getBool("daily.confirm_moves", false)) {
        sendPendingMove();
        return;
    }
    setStatus(tr("Move pending - press Confirm to send."), false);
}

void DailyGameScreen::sendPendingMove()
{
    if (!pendingMove_)
        return;
    const auto msg = *pendingMove_;
    if (!liveConn() || !app_.connection().send(msg)) {
        setStatus(tr("Connection lost - move not sent."), true);
        return;
    }
    pendingMove_.reset();
    moveSent_ = true;
    setStatus(tr("Move sent - waiting for server..."), false);
}

void DailyGameScreen::cancelPendingMove()
{
    pendingMove_.reset();
    refreshStatus();
}

void DailyGameScreen::buildPromotion(const std::vector<chess::Move>& moves,
                                     int toFile, int toRank)
{
    if (!hl_.selectedSquare)
        return;
    PromotionState ps;
    ps.fromFile = hl_.selectedSquare->first;
    ps.fromRank = hl_.selectedSquare->second;
    ps.toFile = toFile;
    ps.toRank = toRank;
    ps.candidates = moves;
    promo_ = std::move(ps);
    promoHover_ = -1;
}

void DailyGameScreen::applyPromotionMove(chess::PieceType type)
{
    if (!promo_)
        return;
    for (const auto& m : promo_->candidates) {
        if (m.promotion == type) {
            promo_.reset();
            promoHover_ = -1;
            commitMove(m);
            return;
        }
    }
    cancelPromotion();
}

void DailyGameScreen::cancelPromotion()
{
    promo_.reset();
    promoHover_ = -1;
    deselect();
}

PromoCell DailyGameScreen::promoCell(int index) const
{
    if (!promo_)
        return {{0.f, 0.f}, 0.f};
    return promoStackCell(boardView_.squareSize(), boardView_.boardOrigin(),
                          boardView_.isFlipped(), promo_->toFile,
                          promo_->toRank, index);
}

std::optional<chess::PieceType>
DailyGameScreen::promoTypeForKey(sf::Keyboard::Key key) const
{
    switch (key) {
        case sf::Keyboard::Key::Q:
        case sf::Keyboard::Key::Num1: return chess::PieceType::Queen;
        case sf::Keyboard::Key::R:
        case sf::Keyboard::Key::Num2: return chess::PieceType::Rook;
        case sf::Keyboard::Key::B:
        case sf::Keyboard::Key::Num3: return chess::PieceType::Bishop;
        case sf::Keyboard::Key::N:
        case sf::Keyboard::Key::Num4: return chess::PieceType::Knight;
        default: return std::nullopt;
    }
}

void DailyGameScreen::sendResign()
{
    if (!liveConn()) {
        setStatus(tr("Connection lost - not sent."), true);
        return;
    }
    if (!app_.connection().send(chess::net::DailyResignMsg{row_.id})) {
        setStatus(tr("Connection lost - not sent."), true);
        return;
    }
    clearBoardInput();
    deselect();
    promo_.reset();
    pendingMove_.reset();
    setStatus(tr("Resignation sent."), false);
}

void DailyGameScreen::sendDrawOffer()
{
    if (!liveConn()) {
        setStatus(tr("Connection lost - not sent."), true);
        return;
    }
    if (!app_.connection().send(chess::net::DailyDrawOfferMsg{row_.id})) {
        setStatus(tr("Connection lost - not sent."), true);
        return;
    }
    setStatus(tr("Draw offered - waiting for reply."), false);
}

void DailyGameScreen::sendDrawAnswer(bool accept)
{
    if (!liveConn()) {
        setStatus(tr("Connection lost - not sent."), true);
        return;
    }
    if (!app_.connection().send(
            dailygames::drawAnswerMessage(row_.id, accept))) {
        setStatus(tr("Connection lost - not sent."), true);
        return;
    }
    setStatus(accept ? tr("Draw accepted.") : tr("Draw declined."), false);
}

void DailyGameScreen::requestRefresh()
{
    if (!liveConn())
        return;
    app_.connection().send(chess::net::DailyOpenMsg{row_.id});
}

void DailyGameScreen::update(float)
{
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();
        if (auto* state = std::get_if<chess::net::DailyStateMsg>(&msg)) {
            if (state->row.id == row_.id)
                applyState(*state, false);
        } else if (auto* notice = std::get_if<chess::net::DailyNoticeMsg>(&msg)) {
            if (notice->id == row_.id)
                requestRefresh();
        } else if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            moveSent_ = false;
            setStatus(err->message, true);
        } else if (auto* profileMsg =
                       std::get_if<chess::net::ProfileMsg>(&msg)) {
            app_.setProfile(*profileMsg);
        }
    }

    const auto state = app_.connection().state();
    if (state != ConnectionState::Connected
        && state != ConnectionState::Connecting) {
        setStatus(tr("Connection lost - press Back."), true);
        clearBoardInput();
    }
}

void DailyGameScreen::updateButtons()
{
    const bool live = liveConn() && hasState_;
    const bool finished = row_.finished;
    const bool waiting = dailygames::isWaiting(row_);
    const bool opponentOffer = dailygames::isOpponentDrawOffer(row_);
    const bool ownOffer = dailygames::isOwnDrawOffer(row_);

    resignBtn_.setEnabled(live && !finished);
    drawBtn_.setEnabled(live && !finished && !waiting
                        && !opponentOffer && !ownOffer);
    acceptBtn_.setEnabled(live && !finished && opponentOffer);
    declineBtn_.setEnabled(live && !finished && opponentOffer);
    confirmBtn_.setEnabled(live && pendingMove_.has_value());
    cancelBtn_.setEnabled(pendingMove_.has_value());
    confirmCheck_.setEnabled(true);
    backBtn_.setEnabled(true);
}

void DailyGameScreen::syncViewHighlights()
{
    hl_.hoverSquare = boardView_.pixelToSquare(cursor_);
    hl_.lastMoveFrom = navigator_.lastMoveFrom();
    hl_.lastMoveTo = navigator_.lastMoveTo();
    hl_.cursorSquare = keyCursor_;
    const Color stm = navigator_.board().sideToMove();
    hl_.checkSquare = chess::inCheck(navigator_.board(), stm)
        ? findKingSquare(navigator_.board(), stm)
        : std::optional<std::pair<int, int>>{};
}

void DailyGameScreen::handleEvent(const sf::Event& event)
{
    updateButtons();

    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (showingHelp_) { showingHelp_ = false; return; }
            if (promo_) { cancelPromotion(); return; }
            if (pendingMove_) { cancelPendingMove(); return; }
            clearBoardInput();
            deselect();
            return;
        }

        if (showingHelp_) {
            if (keyToAction(kp->code, kp->shift) == KeyboardAction::Help)
                showingHelp_ = false;
            return;
        }

        if (promo_) {
            if (kp->code == sf::Keyboard::Key::Space) {
                cancelPromotion();
                return;
            }
            if (auto type = promoTypeForKey(kp->code)) {
                applyPromotionMove(*type);
                return;
            }
            return;
        }

        switch (keyToAction(kp->code, kp->shift)) {
            case KeyboardAction::Deselect:
                clearBoardInput();
                deselect();
                return;
            case KeyboardAction::Flip:
                boardView_.toggleFlipped();
                return;
            case KeyboardAction::Help:
                if (!showingHelp_) clearBoardInput();
                showingHelp_ = !showingHelp_;
                return;
            case KeyboardAction::PrevMove:
                navigator_.goBack();
                clearBoardInput();
                deselect();
                return;
            case KeyboardAction::NextMove:
                navigator_.goForward();
                clearBoardInput();
                deselect();
                return;
            case KeyboardAction::MoveCursor: {
                auto [df, dr] = cursorDelta(kp->code, boardView_.isFlipped());
                keyCursor_ = moveCursorStep(keyCursor_.first,
                                            keyCursor_.second, df, dr);
                return;
            }
            case KeyboardAction::Enter: {
                if (!navigator_.atEnd()) {
                    navigator_.goEnd();
                    deselect();
                }
                if (!canPlay())
                    return;
                if (hl_.selectedSquare) {
                    if (*hl_.selectedSquare == keyCursor_) {
                        const Square from = squareOf(
                            keyCursor_.first, keyCursor_.second);
                        if (selfCastleMove(navigator_.finalBoard(), from))
                            tryMove(keyCursor_.first, keyCursor_.second);
                        else
                            deselect();
                    } else if (ownPieceAt(keyCursor_.first,
                                           keyCursor_.second)) {
                        selectPiece(keyCursor_.first, keyCursor_.second);
                    } else {
                        tryMove(keyCursor_.first, keyCursor_.second);
                    }
                } else if (ownPieceAt(keyCursor_.first, keyCursor_.second)) {
                    selectPiece(keyCursor_.first, keyCursor_.second);
                }
                return;
            }
            case KeyboardAction::None:
            default:
                break;
        }

        if (navigator_.handleEvent(event, {0.f, 0.f})) {
            clearBoardInput();
            deselect();
        }
        return;
    }

    if (showingHelp_)
        return;

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);
    else if (const auto* we = event.getIf<sf::Event::MouseWheelScrolled>())
        local = app_.toLocal(we->position);

    if (const auto* mm = event.getIf<sf::Event::MouseMoved>()) {
        (void)mm;
        cursor_ = local;
        if (promo_) {
            promoHover_ = -1;
            for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                const auto cell = promoCell(i);
                if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                    promoHover_ = i;
                    break;
                }
            }
            return;
        }
        if (drag_.isActive())
            drag_.move(local.x, local.y);
    }

    if (promo_) {
        if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
            if (mb->button == sf::Mouse::Button::Left) {
                for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                    const auto cell = promoCell(i);
                    if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                        applyPromotionMove(promo_->candidates[i].promotion);
                        return;
                    }
                }
                cancelPromotion();
            }
        }
        return;
    }

    if (const auto* we = event.getIf<sf::Event::MouseWheelScrolled>()) {
        if (local.x >= panelLayout_.panelX && hasState_) {
            navigator_.handleScroll(we->delta);
            return;
        }
    }

    if (navigator_.handleEvent(event, local)) {
        clearBoardInput();
        deselect();
        return;
    }

    const bool finished = row_.finished;
    const bool opponentOffer = dailygames::isOpponentDrawOffer(row_);
    if (!finished) {
        if (resignBtn_.handleEvent(event, local)) return;
        if (opponentOffer) {
            if (acceptBtn_.handleEvent(event, local)) return;
            if (declineBtn_.handleEvent(event, local)) return;
        } else if (drawBtn_.handleEvent(event, local)) {
            return;
        }
        if (pendingMove_) {
            if (confirmBtn_.handleEvent(event, local)) return;
            if (cancelBtn_.handleEvent(event, local)) return;
        }
    }
    if (confirmCheck_.handleEvent(event, local)) return;
    if (backBtn_.handleEvent(event, local)) return;

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left) {
            if (!canPlay())
                return;
            const auto square = boardView_.pixelToSquare(local);
            if (!square)
                return;
            keyCursor_ = *square;
            cursor_ = local;
            drag_.press(local.x, local.y);
            dragFrom_ = *square;
            pressWasOwn_ = ownPieceAt(square->first, square->second);
            wasSelectedBeforePress_ = hl_.selectedSquare.has_value()
                && *hl_.selectedSquare == *square;
            if (pressWasOwn_)
                selectPiece(square->first, square->second);
        } else if (mb->button == sf::Mouse::Button::Right) {
            clearBoardInput();
            deselect();
        }
        return;
    }

    if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>()) {
        if (rb->button != sf::Mouse::Button::Left)
            return;
        const bool wasDragging = drag_.release();
        const auto square = boardView_.pixelToSquare(local);
        cursor_ = local;

        if (dragFrom_) {
            if (wasDragging) {
                if (square && *square != *dragFrom_ && pressWasOwn_) {
                    selectPiece(dragFrom_->first, dragFrom_->second);
                    tryMove(square->first, square->second);
                }
            } else if (pressWasOwn_) {
                if (wasSelectedBeforePress_) {
                    const Square from = squareOf(dragFrom_->first,
                                                 dragFrom_->second);
                    if (selfCastleMove(navigator_.finalBoard(), from))
                        tryMove(dragFrom_->first, dragFrom_->second);
                    else
                        deselect();
                }
            } else if (hl_.selectedSquare) {
                if (square)
                    tryMove(square->first, square->second);
                else
                    deselect();
            }
        }
        dragFrom_.reset();
        pressWasOwn_ = false;
        wasSelectedBeforePress_ = false;
        return;
    }
}

void DailyGameScreen::drawBoardLayer(sf::RenderWindow& window)
{
    auto& font = app_.font();
    const Board& shown = hasState_ ? navigator_.board() : Board::fromStartPos();

    boardView_.drawSquares(window);
    syncViewHighlights();
    boardView_.drawHighlights(window, hl_, shown);
    boardView_.drawLabels(window, font);
    boardView_.drawPieces(window, font, shown, app_);

    if (drag_.isDragging() && dragFrom_ && pressWasOwn_) {
        const Piece dragged =
            shown.pieceAt(squareOf(dragFrom_->first, dragFrom_->second));
        if (!dragged.isNone())
            boardView_.drawDraggedPiece(window, font, dragged, cursor_, app_);
    }

    if (!promo_)
        return;
    const Color promoColor =
        row_.yourColor == 1 ? Color::Black : Color::White;
    for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
        const auto cell = promoCell(i);
        sf::RectangleShape box({cell.size, cell.size});
        box.setPosition(cell.pos);
        box.setFillColor(ui::overlay::cellFill);
        box.setOutlineColor(ui::overlay::cellStroke);
        box.setOutlineThickness(ui::overlay::promoStrokeW);
        window.draw(box);

        if (i == promoHover_) {
            sf::RectangleShape hover({cell.size, cell.size});
            hover.setPosition(cell.pos);
            hover.setFillColor(ui::overlay::cellHover);
            window.draw(hover);
        }

        const PieceType pt = promo_->candidates[i].promotion;
        const float pieceSize = cell.size * 0.8f;
        const float offset = (cell.size - pieceSize) / 2.f;
        if (app_.piecesLoaded()) {
            const auto& tex = app_.pieceTexture(promoColor, pt);
            sf::Sprite sprite(tex);
            const float scale = pieceSize / static_cast<float>(tex.getSize().x);
            sprite.setScale({scale, scale});
            sprite.setPosition({cell.pos.x + offset, cell.pos.y + offset});
            window.draw(sprite);
        } else {
            const char letters[] = {'P', 'N', 'B', 'R', 'Q', 'K'};
            unsigned int letterSize =
                static_cast<unsigned int>(cell.size * 0.5f);
            if (letterSize < 12) letterSize = 12;
            ui::ScaledText letter(font,
                            std::string(1, letters[static_cast<int>(pt)]),
                            letterSize);
            letter.setFillColor(ui::overlay::cellGlyph);
            const auto lb = letter.getLocalBounds();
            letter.setPosition({
                cell.pos.x + (cell.size - lb.size.x) / 2.f - lb.position.x,
                cell.pos.y + (cell.size - lb.size.y) / 2.f - lb.position.y});
            letter.draw(window);
        }
    }
}

void DailyGameScreen::draw(sf::RenderWindow& window)
{
    drawBoardLayer(window);

    const float px = panelLayout_.panelX;
    const float height = static_cast<float>(App::WindowHeight);
    sf::RectangleShape panel({panelLayout_.panelEdgeWidth, height});
    panel.setPosition({px, 0.f});
    panel.setFillColor(ui::pal::puzzlePanel);
    window.draw(panel);

    auto& font = app_.font();
    const float tx = px + panelLayout_.dailyInsetX;

    std::string title = tr("Daily game");
    if (hasState_) {
        title = format("Daily {0}d - {1} vs {2}",
            {std::to_string(row_.daysPerMove), row_.whiteName,
             row_.blackName.empty() ? tr("open seat") : row_.blackName});
        if (variant_ != chess::Variant::Standard)
            title += format(" [{0}]",
                {tr(std::string(chess::variantDisplayName(variant_)))});
    }
    ui::ScaledText titleText(font, safeTruncate(title, 46), 15);
    titleText.setFillColor(ui::pal::textPrimary);
    titleText.setPosition({tx, panelLayout_.dailyTitleY});
    titleText.draw(window);

    ui::ScaledText statusText(font, safeTruncate(status_, 46), 14);
    statusText.setFillColor(statusWarn_ ? ui::pal::warnBanner
                                        : ui::pal::textSoft);
    statusText.setPosition({tx, panelLayout_.dailyStatusY});
    statusText.draw(window);

    std::string plyLine = tr("No game loaded");
    if (hasState_) {
        plyLine = format("Ply {0} of {1}",
            {std::to_string(navigator_.currentPly()),
             std::to_string(navigator_.totalPlies())});
        if (row_.finished)
            plyLine += tr("  -  final");
        else if (navigator_.atEnd())
            plyLine += format("  -  {0} to move",
                {navigator_.board().sideToMove() == Color::White
                     ? tr("White") : tr("Black")});
        else
            plyLine += tr("  -  viewing history");
    }
    ui::ScaledText plyText(font, safeTruncate(plyLine, 46), 13);
    plyText.setFillColor(ui::pal::textGhost);
    plyText.setPosition({tx, panelLayout_.dailyPlyY});
    plyText.draw(window);

    navigator_.draw(window, font);

    updateButtons();
    const bool opponentOffer = dailygames::isOpponentDrawOffer(row_);
    if (!row_.finished) {
        resignBtn_.draw(window, font);
        if (opponentOffer) {
            acceptBtn_.draw(window, font);
            declineBtn_.draw(window, font);
        } else {
            drawBtn_.draw(window, font);
        }
        if (pendingMove_) {
            confirmBtn_.draw(window, font);
            cancelBtn_.draw(window, font);
        }
    }
    confirmCheck_.draw(window, font);
    backBtn_.draw(window, font);

    if (showingHelp_)
        drawHelpOverlay(window);
}

void DailyGameScreen::drawHelpOverlay(sf::RenderWindow& window)
{
    auto& font = app_.font();

    const float canvasW = app_.canvasWidth();
    sf::RectangleShape dim({canvasW, static_cast<float>(App::WindowHeight)});
    dim.setFillColor(ui::overlay::dim);
    window.draw(dim);

    const std::string lines[] = {
        tr("Daily game shortcuts"),
        tr("Click or drag - make a move"),
        tr("Arrows - move cursor, Enter - play"),
        tr("Space - cancel / deselect"),
        tr("Esc - close help / deselect"),
        tr("F - flip board"),
        tr("[ / ] - previous / next move"),
        tr("Home / End - go to start / end"),
        tr("Q R B N or 1-4 - pick promotion"),
        tr("? - toggle this help"),
    };
    constexpr int Count = static_cast<int>(sizeof(lines) / sizeof(lines[0]));

    constexpr unsigned int HdrSize = 17;
    constexpr unsigned int RowSize = 14;
    constexpr float RowH = 24.f;
    constexpr float PadX = 22.f;
    constexpr float PadY = 18.f;

    float maxW = 0.f;
    for (int i = 0; i < Count; ++i) {
        ui::ScaledText t(font, lines[i], (i == 0) ? HdrSize : RowSize);
        maxW = std::max(maxW, t.getLocalBounds().size.x);
    }

    const float panelW = maxW + 2.f * PadX;
    const float panelH = RowH * static_cast<float>(Count) + 2.f * PadY;
    const float px = (canvasW - panelW) / 2.f;
    const float py = (static_cast<float>(App::WindowHeight) - panelH) / 2.f;

    sf::RectangleShape bg({panelW, panelH});
    bg.setPosition({px, py});
    bg.setFillColor(ui::overlay::panelFill);
    bg.setOutlineColor(ui::overlay::panelStroke);
    bg.setOutlineThickness(1.f);
    window.draw(bg);

    float y = py + PadY;
    for (int i = 0; i < Count; ++i) {
        ui::ScaledText t(font, lines[i], (i == 0) ? HdrSize : RowSize);
        t.setFillColor(i == 0 ? ui::pal::white : ui::pal::textCell);
        const auto lb = t.getLocalBounds();
        t.setPosition({
            px + (panelW - lb.size.x) / 2.f - lb.position.x,
            y - lb.position.y});
        t.draw(window);
        y += RowH;
    }
}

} // namespace chess::client
