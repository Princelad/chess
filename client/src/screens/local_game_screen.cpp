#include "local_game_screen.h"

#include "entrance.h"
#include "motion.h"
#include "ui/rounded_rect.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "game_over_screen.h"
#include "keyboard.h"
#include "ui_helpers.h"

#include <chess/movegen.h>
#include <chess/net/messages.h>
#include <chess/san.h>

#include <algorithm>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

namespace {

net::GameOverReason detectDrawReason(const Board& board)
{
    if (board.halfmoveClock() >= 100)
        return net::GameOverReason::FiftyMove;
    if (chess::threefoldRepetition(board))
        return net::GameOverReason::Repetition;
    if (chess::insufficientMaterial(board))
        return net::GameOverReason::InsufficientMaterial;
    return net::GameOverReason::Abort;
}

net::GameOverReason toReason(GameState state, const Board& board)
{
    switch (state) {
        case GameState::Checkmate:  return net::GameOverReason::Checkmate;
        case GameState::Stalemate:  return net::GameOverReason::Stalemate;
        case GameState::Draw:       return detectDrawReason(board);
        default:                    return net::GameOverReason::Abort;
    }
}

net::GameResult toResult(GameState state, Color sideToMove)
{
    switch (state) {
        case GameState::Checkmate:
            return sideToMove == Color::White
                ? net::GameResult::BlackWins
                : net::GameResult::WhiteWins;
        case GameState::Stalemate:
        case GameState::Draw:
            return net::GameResult::Draw;
        default:
            return net::GameResult::Abort;
    }
}
}

LocalGameScreen::LocalGameScreen(App& app, Color myColor,
                                 std::string enginePath,
                                 const personas::Persona& persona)
    : app_(app)
    , myColor_(myColor)
    , boardView_(static_cast<float>(App::WindowWidth),
                 static_cast<float>(App::WindowHeight),
                 myColor,
                 app.boardTheme(),
                 app.showCoordinates(),
                 app.coordinateStyle())
    , panelLayout_(layout::composeBoardLayout(
          app.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
          layout::BoardLayoutOptions{true, false, false}))
    , hud_(app_, panelLayout_)
    , myTurn_(myColor == Color::White)
    , persona_(persona)
{
    // 15.5 board entrance: opt-in config key (default off), ctor-armed.
    if (motion::entranceEnabled(app_.config()))
        entranceSec_ = 0.f;

    hud_.setGame(Board::fromStartPos(), {}, {});
    hud_.setInfo(persona_.name, myColor_, myTurn_, gameOver_);

    backBtn_.setLabel(tr("Menu"));
    backBtn_.setIcon(ui::icons::IconKind::ArrowBack);
    backBtn_.setStyle(ui::buttonDanger());
    backBtn_.setOnClick([this] { returnToMenu(); });

    takebackBtn_.setLabel(tr("Takeback"));
    takebackBtn_.setOnClick([this] { takeback(); });
    layoutPanel();

    autoQueenCheck_.setOnToggle([this](bool checked) {
        app_.setAutoQueen(checked);
    });

    engine_ = std::make_unique<uci::UciEngine>(std::move(enginePath));
    auto info = engine_->init();
    if (info.name.empty() && !engine_->isRunning()) {
        // Audit 7.2: a missing engine can never answer a search — the
        // board used to stay playable and wedge after the player's first
        // move (applyMove armed engineThinking_ against the dead engine,
        // and update()'s engineFailed_ early-return skipped the poll
        // forever). Mirror the v2.0.3 server rule ("a bot engine that
        // fails to START resigns"): the engine resigns and the game ends.
        // The longer delay keeps the hint readable during the transition.
        engineResign(2.5f, tr("Engine not found. Set CHESS_ENGINE_PATH."));
        return;
    }

    engine_->setOption("Threads", "1");
    engine_->setOption("Hash", "64");
    // 17.3: the persona's strength preset (Skill Level is standard on
    // UCI engines; unknown options are ignored by the engine).
    engine_->setOption("Skill Level", std::to_string(persona_.skill));
    engine_->newGame();
    engine_->position("startpos");

    if (myColor_ == Color::Black) {
        myTurn_ = false;
        engineThinking_ = true;
        hud_.setStatus(format("{0} thinking...", {persona_.name}), 999.f);
        engine_->go(persona_.depth, persona_.movetimeMs);
    }
}

void LocalGameScreen::relayout()
{
    panelLayout_ = layout::composeBoardLayout(
        app_.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
        layout::BoardLayoutOptions{true, false, false});
    hud_.relayout(panelLayout_);
    layoutPanel();
}

void LocalGameScreen::layoutPanel()
{
    backBtn_.setRect(panelLayout_.actionRect(0, 140.f, 8.f));
    takebackBtn_.setRect(panelLayout_.actionRect(1, 140.f, 8.f));
}

LocalGameScreen::~LocalGameScreen()
{
    if (engine_) engine_->quit();
}

void LocalGameScreen::selectPiece(int file, int rank)
{
    hl_.selectedSquare = { file, rank };
    hl_.legalMoveTargets.clear();
    Square from = squareOf(file, rank);
    auto moves = chess::generateLegalMoves(hud_.navigator().finalBoard());
    for (const auto& m : moves) {
        if (m.from == from) {
            hl_.legalMoveTargets.push_back({
                static_cast<int>(chess::fileOf(m.to)),
                static_cast<int>(chess::rankOf(m.to))
            });
        }
    }
}

void LocalGameScreen::tryMove(int targetFile, int targetRank)
{
    const Board& live = hud_.navigator().finalBoard();
    Square from = squareOf(hl_.selectedSquare->first, hl_.selectedSquare->second);
    Square to = squareOf(targetFile, targetRank);

    auto moves = chess::generateLegalMoves(live);
    const chess::Move* found = nullptr;
    std::vector<chess::Move> promos;
    for (const auto& m : moves) {
        if (m.from == from && m.to == to) {
            found = &m;
            if (m.isPromotion()) promos.push_back(m);
        }
    }

    if (!found) {
        hud_.setStatus(tr("Illegal move"), 2.0f);
        deselect();
        return;
    }

    if (found->isPromotion()) {
        // Auto-queen ON commits the queen directly; OFF opens the picker.
        if (app_.autoQueen()) {
            if (auto qm = autoQueenMove(promos)) {
                applyMove(*qm);
                return;
            }
        }
        buildPromotion(hl_.selectedSquare->first, hl_.selectedSquare->second,
                       targetFile, targetRank);
        return;
    }

    applyMove(*found);
}

void LocalGameScreen::buildPromotion(int fromFile, int fromRank, int toFile, int toRank)
{
    PromotionState ps;
    ps.fromFile = fromFile;
    ps.fromRank = fromRank;
    ps.toFile = toFile;
    ps.toRank = toRank;

    const Board& live = hud_.navigator().finalBoard();
    Square from = squareOf(ps.fromFile, ps.fromRank);
    Square to = squareOf(ps.toFile, ps.toRank);
    auto moves = chess::generateLegalMoves(live);
    for (const auto& m : moves) {
        if (m.from == from && m.to == to && m.isPromotion())
            ps.candidates.push_back(m);
    }
    promo_ = std::move(ps);
    promoHover_ = -1;
}

void LocalGameScreen::applyMove(const chess::Move& m)
{
    const auto& cfg = app_.config();
    const float duration = static_cast<float>(cfg.getFloat("animation.duration", 0.3));
    if (motion::movesEnabled(cfg) && duration > 0.f)
        anim_.start(m, hud_.navigator().finalBoard(), duration);
    app_.sounds().playMove(hud_.navigator().finalBoard(), m);

    std::string san = chess::san::toSan(hud_.navigator().finalBoard(), m);
    hud_.navigator().appendMove(m, san);
    deselect();

    auto state = chess::evaluateGameState(hud_.navigator().finalBoard());
    if (state != GameState::Ongoing) {
        gameOver_ = true;
        myTurn_ = false;
        hud_.setGameOver(true);
        hud_.setInfo(persona_.name, myColor_, myTurn_, gameOver_);
        const auto& cfg = app_.config();
        const float animDur = static_cast<float>(
            cfg.getFloat("animation.duration", 0.3));
        const bool animOn = motion::movesEnabled(cfg);
        gameOverTransition_.arm(
            toResult(state, hud_.navigator().finalBoard().sideToMove()),
            toReason(state, hud_.navigator().finalBoard()),
            gameOverDelaySec(animOn, animDur));
        return;
    }

    myTurn_ = false;
    engineThinking_ = true;
    hud_.setStatus(format("{0} thinking...", {persona_.name}), 999.f);
    engine_->position(hud_.navigator().finalBoard().toFen());
    engine_->go(persona_.depth, persona_.movetimeMs);
    hud_.setInfo(persona_.name, myColor_, myTurn_, gameOver_);
}

void LocalGameScreen::deselect()
{
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
}

void LocalGameScreen::syncViewHighlights()
{
    const Board& shown = hud_.navigator().board();
    hl_.hoverSquare = boardView_.pixelToSquare(cursor_);
    hl_.lastMoveFrom = hud_.navigator().lastMoveFrom();
    hl_.lastMoveTo = hud_.navigator().lastMoveTo();
    hl_.cursorSquare = keyCursor_;
    Color stm = shown.sideToMove();
    hl_.checkSquare = chess::inCheck(shown, stm)
        ? findKingSquare(shown, stm)
        : std::optional<std::pair<int, int>>{};
}

void LocalGameScreen::applyPromotionMove(chess::PieceType type)
{
    if (!promo_) return;
    for (const auto& m : promo_->candidates) {
        if (m.promotion == type) {
            promo_.reset();
            promoHover_ = -1;
            applyMove(m);
            return;
        }
    }
    promo_.reset();
    promoHover_ = -1;
    deselect();
}

void LocalGameScreen::cancelPromotion()
{
    promo_.reset();
    promoHover_ = -1;
    deselect();
}

void LocalGameScreen::clearBoardInput()
{
    drag_.cancel();
    dragFrom_.reset();
    rightPress_.reset();
}

bool LocalGameScreen::ownPieceAt(int file, int rank)
{
    Piece piece = hud_.navigator().finalBoard().pieceAt(squareOf(file, rank));
    return !piece.isNone() && piece.color == myColor_;
}

sf::FloatRect LocalGameScreen::autoQueenRect() const
{
    // Audit 8.1: the stack may grow upward (bottom-anchored promotion) —
    // the checkbox hangs below the LOWEST cell, never below the last-index
    // one (which would cover the stack).
    const auto& cell0 = promoCell(0);
    auto last = promoCell(static_cast<int>(promo_->candidates.size()) - 1);
    float sq = boardView_.squareSize();
    const float base = std::max(cell0.pos.y, last.pos.y) + cell0.size;
    return { { cell0.pos.x, base + 3.f },
             { sq * 1.6f, 22.f } };
}

std::optional<chess::PieceType> LocalGameScreen::promoTypeForKey(sf::Keyboard::Key key) const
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

bool LocalGameScreen::applyEngineMove()
{
    chess::Move move;
    // Audit 7.2: tryGetBestMove's nullopt cannot distinguish "still
    // thinking" from "the engine is gone" (the audit-1.3 gap) — a mid-game
    // engine death or a consumed-but-unusable bestmove used to leave
    // engineThinking_ stuck forever with every input path blocked. The
    // tri-state poll lets a dead/rejecting engine resign instead, like the
    // server's bots do.
    const auto poll = engine_->pollBestMove(
        hud_.navigator().finalBoard(), move);
    if (poll == uci::UciEngine::PollResult::NoAnswer)
        return false; // still thinking — keep polling

    const auto& cfg = app_.config();
    const float animDur = static_cast<float>(
        cfg.getFloat("animation.duration", 0.3));
    const bool animOn = motion::movesEnabled(cfg);

    if (poll != uci::UciEngine::PollResult::Move) {
        engineResign(gameOverDelaySec(animOn, animDur),
                     format("{0} resigns - engine error", {persona_.name}));
        return false;
    }

    if (motion::movesEnabled(cfg) && animDur > 0.f)
        anim_.start(move, hud_.navigator().finalBoard(), animDur);
    app_.sounds().playMove(hud_.navigator().finalBoard(), move);

    std::string san = chess::san::toSan(hud_.navigator().finalBoard(), move);
    hud_.navigator().appendMove(move, san);
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();

    engineThinking_ = false;
    hud_.setStatus("", 0.f);
    myTurn_ = true;
    hud_.setInfo(persona_.name, myColor_, myTurn_, gameOver_);
    return true;
}

void LocalGameScreen::checkGameOver()
{
    auto state = chess::evaluateGameState(hud_.navigator().finalBoard());
    if (state == GameState::Ongoing) return;

    gameOver_ = true;
    myTurn_ = false;
    hud_.setGameOver(true);
    hud_.setInfo(persona_.name, myColor_, myTurn_, gameOver_);
    const auto& cfg = app_.config();
    const float animDur = static_cast<float>(
        cfg.getFloat("animation.duration", 0.3));
    const bool animOn = motion::movesEnabled(cfg);
    gameOverTransition_.arm(
        toResult(state, hud_.navigator().finalBoard().sideToMove()),
        toReason(state, hud_.navigator().finalBoard()),
        gameOverDelaySec(animOn, animDur));
}

// Audit 7.2: the engine can never move again — it resigns, the human wins
// (mirror of the v2.0.3 server rule "a bot engine that fails to START
// resigns"; engine results never rate, locally the game is unrated anyway).
// The note rides the HUD through the transition delay so the cause is
// readable before the game-over screen takes over.
void LocalGameScreen::engineResign(float delaySec, const std::string& note)
{
    gameOver_ = true;
    engineThinking_ = false;
    engineFailed_ = true;
    hud_.setGameOver(true);
    hud_.setInfo(persona_.name, myColor_, myTurn_, gameOver_);
    hud_.setStatus(note, 999.f);
    const net::GameResult humanWins = myColor_ == Color::White
        ? net::GameResult::WhiteWins
        : net::GameResult::BlackWins;
    gameOverTransition_.arm(humanWins, net::GameOverReason::Resignation,
                            delaySec);
}

void LocalGameScreen::finishGameOver()
{
    app_.switchScreen(std::make_unique<GameOverScreen>(
        app_, gameOverTransition_.result(), gameOverTransition_.reason(),
        hud_.navigator().initialBoard(), hud_.navigator().moves(),
        hud_.navigator().sans()));
}

void LocalGameScreen::returnToMenu()
{
    // Audit 9.3: home (hub by default) — see App::goHome. The hub's
    // persona cards start this screen, so a hard-wired MenuScreen dropped
    // them somewhere they never came from.
    app_.goHome();
}

// 8.2 leftover: local takeback vs the engine. Only offered while it is the
// player's turn (engine search never straddles the rollback, so no stale
// bestmove can land on the rebuilt position); retracts the engine's reply
// and the player's own move — the classic two-ply frame, rebuilt through
// MoveNavigator::setGame like every other history-append/adjustment here.
void LocalGameScreen::takeback()
{
    auto& nav = hud_.navigator();
    if (gameOver_ || engineThinking_ || engineFailed_ || !myTurn_
        || nav.totalPlies() < 2)
        return;

    anim_.cancel();
    const auto& moves = nav.moves();
    const auto& sans = nav.sans();
    nav.setGame(nav.initialBoard(),
                {moves.begin(), moves.end() - 2},
                {sans.begin(), sans.end() - 2});
    nav.goEnd();
    clearBoardInput();
    deselect();
    // Audit 2.8: a promotion picker armed before the takeback showed
    // candidates for the pre-takeback position — clicking one applied a
    // move that no longer existed and corrupted the rebuilt game (the
    // online applyTakeback already resets promo_).
    cancelPromotion();
    hl_.lastMoveFrom = nav.lastMoveFrom();
    hl_.lastMoveTo = nav.lastMoveTo();
    syncViewHighlights();
    hud_.setStatus(tr("Takeback - your move"), 2.f);
}

PromoCell LocalGameScreen::promoCell(int index) const
{
    return promoStackCell(boardView_.squareSize(), boardView_.boardOrigin(),
                          boardView_.isFlipped(), promo_->toFile,
                          promo_->toRank, index);
}

void LocalGameScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (showingHelp_) { showingHelp_ = false; return; }
            if (promo_) { cancelPromotion(); return; }
            clearBoardInput();
            deselect();
            return;
        }

        // Tier 4 gate (mirrors GameScreen): the help overlay covers the
        // board, so keys beneath it must not drive it — Escape above and
        // the Help toggle here are the only exits.
        if (showingHelp_) {
            if (keyToAction(kp->code, kp->shift) == KeyboardAction::Help)
                showingHelp_ = false;
            return;
        }

        if (promo_) {
            if (kp->code == sf::Keyboard::Key::Space) { cancelPromotion(); return; }
            if (auto t = promoTypeForKey(kp->code)) {
                applyPromotionMove(*t);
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
                showingHelp_ = !showingHelp_;
                return;
            case KeyboardAction::PrevMove:
                hud_.navigator().goBack();
                clearBoardInput();
                return;
            case KeyboardAction::NextMove:
                hud_.navigator().goForward();
                clearBoardInput();
                return;
            case KeyboardAction::MoveCursor: {
                auto [df, dr] = cursorDelta(kp->code, boardView_.isFlipped());
                keyCursor_ = moveCursorStep(keyCursor_.first, keyCursor_.second, df, dr);
                return;
            }
            case KeyboardAction::Enter: {
                if (!hud_.navigator().atEnd()) {
                    hud_.navigator().goEnd();
                    deselect();
                }
                if (gameOver_ || !myTurn_ || engineThinking_ || engineFailed_) return;
                if (hl_.selectedSquare) {
                    if (*hl_.selectedSquare == keyCursor_) {
                        const auto from = chess::squareOf(
                            keyCursor_.first, keyCursor_.second);
                        if (selfCastleMove(hud_.navigator().finalBoard(),
                                           from))
                            tryMove(keyCursor_.first, keyCursor_.second);
                        else
                            deselect();
                    } else if (ownPieceAt(keyCursor_.first, keyCursor_.second)) {
                        selectPiece(keyCursor_.first, keyCursor_.second);
                    } else {
                        tryMove(keyCursor_.first, keyCursor_.second);
                    }
                } else {
                    if (ownPieceAt(keyCursor_.first, keyCursor_.second))
                        selectPiece(keyCursor_.first, keyCursor_.second);
                }
                return;
            }
            case KeyboardAction::None:
            default:
                break;
        }

        if (hud_.navigator().handleEvent(event, {0.f, 0.f})) {
            clearBoardInput();
            return;
        }
        return;
    }

    // Tier 4 gate (mirrors GameScreen): clicks beneath the help overlay do
    // nothing — the overlay covers the board.
    if (showingHelp_) return;

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);

    if (const auto* mm = event.getIf<sf::Event::MouseMoved>()) {
        (void)mm;
        cursor_ = local;
        if (promo_) {
            promoHover_ = -1;
            for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                auto cell = promoCell(i);
                if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                    promoHover_ = i;
                    break;
                }
            }
            autoQueenCheck_.setRect(autoQueenRect());
            autoQueenCheck_.handleEvent(event, local);
            return;
        }
        if (drag_.isActive()) drag_.move(local.x, local.y);
    }

    if (const auto* we = event.getIf<sf::Event::MouseWheelScrolled>()) {
        if (app_.toLocal(we->position).x >= panelLayout_.panelX) {
            hud_.handleScroll(we->delta);
            return;
        }
    }

    if (hud_.navigator().handleEvent(event, local)) {
        clearBoardInput();
        return;
    }

    if (!gameOver_ && backBtn_.handleEvent(event, local)) return;
    if (takebackBtn_.handleEvent(event, local)) return;

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left) {
            if (promo_) {
                autoQueenCheck_.setRect(autoQueenRect());
                if (autoQueenCheck_.handleEvent(*mb, local)) return;
                for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                    auto cell = promoCell(i);
                    if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                        applyPromotionMove(promo_->candidates[i].promotion);
                        return;
                    }
                }
                cancelPromotion();
                return;
            }

            annotations_.clear();
            if (gameOver_ || !myTurn_ || engineThinking_ || engineFailed_) return;

            if (!hud_.navigator().atEnd()) {
                hud_.navigator().goEnd();
                deselect();
            }

            auto square = boardView_.pixelToSquare(local);
            if (!square) return;

            keyCursor_ = *square;
            drag_.press(local.x, local.y);
            cursor_ = local;
            dragFrom_ = *square;

            if (ownPieceAt(square->first, square->second))
                selectPiece(square->first, square->second);
        } else if (mb->button == sf::Mouse::Button::Right) {
            if (promo_) cancelPromotion();
            clearBoardInput();
            deselect();
            rightPress_ = boardView_.pixelToSquare(local);
        }
        return;
    }

    if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>()) {
        if (rb->button == sf::Mouse::Button::Left) {
            bool wasDragging = drag_.release();
            auto square = boardView_.pixelToSquare(local);
            cursor_ = local;

            if (dragFrom_) {
                if (wasDragging) {
                    if (square && *square != *dragFrom_
                        && ownPieceAt(dragFrom_->first, dragFrom_->second)) {
                        selectPiece(dragFrom_->first, dragFrom_->second);
                        tryMove(square->first, square->second);
                    }
                } else if (hl_.selectedSquare) {
                    if (square && *square == *hl_.selectedSquare) {
                        const auto from =
                            chess::squareOf(square->first, square->second);
                        if (selfCastleMove(hud_.navigator().finalBoard(),
                                           from))
                            tryMove(square->first, square->second);
                        else
                            deselect();
                    } else if (square && ownPieceAt(square->first, square->second)) {
                        selectPiece(square->first, square->second);
                    } else if (square) {
                        tryMove(square->first, square->second);
                    } else {
                        deselect();
                    }
                }
            }
            dragFrom_.reset();
            return;
        }

        if (rb->button == sf::Mouse::Button::Right) {
            auto square = boardView_.pixelToSquare(local);
            if (rightPress_) {
                if (square && *square == *rightPress_) {
                    annotations_.toggleCircle(square->first, square->second);
                } else if (square) {
                    annotations_.addArrow(rightPress_->first, rightPress_->second,
                                          square->first, square->second);
                }
            }
            rightPress_.reset();
            return;
        }
    }
}

void LocalGameScreen::update(float dtSec)
{
    hud_.update(dtSec);
    // 15.5 board entrance: advance the fade while the timer runs.
    if (entranceSec_ && *entranceSec_ < kEntranceSec)
        *entranceSec_ += dtSec;
    // 15.2: the engine card's thinking dot mirrors the search state
    // (setInfo already carries myTurn for the own card's dot).
    hud_.setOpponentThinking(engineThinking_ && !gameOver_);
    anim_.update(dtSec);

    takebackBtn_.setEnabled(!gameOver_ && !engineFailed_ && myTurn_
                            && !engineThinking_
                            && hud_.navigator().totalPlies() >= 2);

    if (gameOverTransition_.armed()) {
        if (gameOverTransition_.tick(dtSec))
            finishGameOver();
        return;
    }

    if (gameOver_ || engineFailed_) return;

    if (engineThinking_) {
        if (applyEngineMove()) {
            checkGameOver();
        }
    }
}

void LocalGameScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();
    const Board& shown = hud_.navigator().board();

    if (!hud_.navigator().atEnd() && !annotations_.empty())
        annotations_.clear();

    boardView_.drawSquares(window);
    syncViewHighlights();
    boardView_.drawHighlights(window, hl_, shown);
    boardView_.drawLabels(window, font);
    // 15.5: the entrance fade rides the piece layer (squares stay put).
    boardView_.drawPieces(window, font, shown, app_, &anim_,
        entranceSec_ ? entranceOpacity(*entranceSec_) : 1.f);
    boardView_.drawAnnotations(window, annotations_.arrows(), annotations_.circles());

    if (drag_.isDragging() && dragFrom_) {
        Piece dragged = hud_.navigator().finalBoard().pieceAt(
            squareOf(dragFrom_->first, dragFrom_->second));
        if (!dragged.isNone() && dragged.color == myColor_)
            boardView_.drawDraggedPiece(window, font, dragged, cursor_, app_);
    }

    if (promo_) {
        for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
            auto c = promoCell(i);
            sf::RectangleShape cell({c.size, c.size});
            cell.setPosition(c.pos);
            cell.setFillColor(ui::overlay::cellFill);
            cell.setOutlineColor(ui::overlay::cellStroke);
            cell.setOutlineThickness(ui::overlay::promoStrokeW);
            window.draw(cell);

            if (i == promoHover_) {
                sf::RectangleShape hover({c.size, c.size});
                hover.setPosition(c.pos);
                hover.setFillColor(ui::overlay::cellHover);
                window.draw(hover);
            }

            PieceType pt = promo_->candidates[i].promotion;
            float pieceSize = c.size * 0.8f;
            float offset = (c.size - pieceSize) / 2.f;

            if (app_.piecesLoaded()) {
                const auto& tex = app_.pieceTexture(myColor_, pt);
                sf::Sprite sprite(tex);
                float scale = pieceSize / static_cast<float>(tex.getSize().x);
                sprite.setScale({scale, scale});
                sprite.setPosition({c.pos.x + offset, c.pos.y + offset});
                window.draw(sprite);
            } else {
                const char letters[] = { 'P', 'N', 'B', 'R', 'Q', 'K' };
                unsigned int letterSize = static_cast<unsigned int>(c.size * 0.5f);
                if (letterSize < 12) letterSize = 12;
                ui::ScaledText letter(font, std::string(1, letters[static_cast<int>(pt)]), letterSize);
                letter.setFillColor(ui::overlay::cellGlyph);
                auto lb = letter.getLocalBounds();
                letter.setPosition({
                    c.pos.x + (c.size - lb.size.x) / 2.f - lb.position.x,
                    c.pos.y + (c.size - lb.size.y) / 2.f - lb.position.y
                });
                letter.draw(window);
            }
        }

        autoQueenCheck_.setLabel(tr("Auto-queen"));
        autoQueenCheck_.setChecked(app_.autoQueen());
        autoQueenCheck_.setRect(autoQueenRect());
        autoQueenCheck_.draw(window, font);
    }

    hud_.draw(window, font);

    if (!gameOver_)
        backBtn_.draw(window, font);
    takebackBtn_.draw(window, font);

    if (showingHelp_) drawHelpOverlay(window);
}

void LocalGameScreen::drawHelpOverlay(sf::RenderWindow& window)
{
    auto& font = app_.font();

    const float canvasW = app_.canvasWidth();
    sf::RectangleShape dim({canvasW, static_cast<float>(App::WindowHeight)});
    dim.setFillColor(ui::overlay::dim);
    window.draw(dim);

    std::string lines[] = {
        tr("Shortcuts"),
        tr("Arrows - move cursor"),
        tr("Enter - select / move"),
        tr("Space - cancel / deselect"),
        tr("Esc - close help / deselect"),
        tr("F - flip board"),
        tr("[ / ] - previous / next move"),
        tr("Home / End - go to start / end"),
        tr("Q R B N or 1-4 - pick promotion"),
        tr("Takeback button - undo your move + the engine's reply"),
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

    ui::RoundedRectShape bg({panelW, panelH}, ui::shape::panelRadius);
    bg.setPosition({px, py});
    bg.setFillColor(ui::overlay::panelFill);
    bg.setOutlineColor(ui::overlay::panelStroke);
    bg.setOutlineThickness(1.f);
    window.draw(bg);

    float y = py + PadY;
    for (int i = 0; i < Count; ++i) {
        ui::ScaledText t(font, lines[i], (i == 0) ? HdrSize : RowSize);
        t.setFillColor(i == 0 ? ui::pal::white : ui::pal::textCell);
        auto lb = t.getLocalBounds();
        t.setPosition({
            px + (panelW - lb.size.x) / 2.f - lb.position.x,
            y - lb.position.y
        });
        t.draw(window);
        y += RowH;
    }
}

} // namespace chess::client
