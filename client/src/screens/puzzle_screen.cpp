#include "puzzle_screen.h"

#include "daily.h"
#include "motion.h"
#include "puzzle_tactics.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "asset_paths.h"
#include "keyboard.h"
#include "ui_helpers.h"

#include <chess/movegen.h>
#include <chess/san.h>
#include <chess/time_compat.h>

#include <algorithm>
#include <chrono>
#include <ctime>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

PuzzleScreen::PuzzleScreen(App& app, bool daily)
    : app_(app)
    , boardView_(static_cast<float>(App::WindowWidth),
                 static_cast<float>(App::WindowHeight),
                 Color::White,
                 app.boardTheme(),
                 app.showCoordinates(),
                 app.coordinateStyle())
    , panelLayout_(layout::composeBoardLayout(
          static_cast<float>(App::WindowWidth),
          static_cast<float>(App::WindowHeight), boardView_,
          layout::BoardLayoutOptions{false, false, false, true}))
{
    puzzles_ = loadPuzzlesFromDirs(assetRoots());
    streak_.best = app_.config().getInt("puzzle.best_streak", 0);
    themeFilter_ = app_.config().get("puzzle.theme_filter");
    rebuildThemeFilter();

    if (!puzzles_.empty())
        loadPuzzle(filtered_.empty() ? 0 : filtered_.front());
    else
        setStatus(tr("No puzzles found (missing puzzles.pgn)"), 999.f);

    // 17.2: session day + the Daily button (normal mode only).
    {
        const auto hours = std::chrono::duration_cast<std::chrono::hours>(
            std::chrono::system_clock::now().time_since_epoch());
        today_ = static_cast<int>(hours.count() / 24);
    }
    dailyBtn_.setLabel(tr("Daily puzzle"));
    dailyBtn_.setIcon(std::nullopt);
    dailyBtn_.setStyle(ui::buttonSecondary());
    dailyBtn_.setRect(sf::FloatRect(
        {panelLayout_.panelX + panelLayout_.buttonInsetX,
         panelLayout_.buttonY(4)},
        {panelLayout_.buttonWidth, panelLayout_.buttonHeight}));
    dailyBtn_.setOnClick([this] { enterDailyMode(); });

    themeBtn_.setIcon(std::nullopt);
    themeBtn_.setStyle(ui::buttonSubtle());
    themeBtn_.setRect(sf::FloatRect(
        {panelLayout_.panelX + panelLayout_.buttonInsetX,
         panelLayout_.buttonY(5)},
        {panelLayout_.buttonWidth, panelLayout_.buttonHeight}));
    themeBtn_.setOnClick([this] { cycleThemeFilter(); });

    auto place = [&](Button& b, int fromBottom) {
        b.setRect(sf::FloatRect(
            {panelLayout_.panelX + panelLayout_.buttonInsetX,
             panelLayout_.buttonY(fromBottom)},
            {panelLayout_.buttonWidth, panelLayout_.buttonHeight}));
    };

    hintBtn_.setLabel(tr("Hint"));
    hintBtn_.setIcon(ui::icons::IconKind::Bulb);
    hintBtn_.setStyle(ui::buttonSecondary());
    place(hintBtn_, 3);
    hintBtn_.setOnClick([this] { hint(); });

    solutionBtn_.setLabel(tr("Show solution"));
    solutionBtn_.setStyle(ui::buttonSecondary());
    place(solutionBtn_, 2);
    solutionBtn_.setOnClick([this] { revealSolution(); });

    nextBtn_.setLabel(tr("Next puzzle"));
    nextBtn_.setStyle(ui::buttonPrimary());
    place(nextBtn_, 1);
    nextBtn_.setOnClick([this] { nextPuzzle(); });

    backBtn_.setLabel(tr("Menu"));
    backBtn_.setIcon(ui::icons::IconKind::ArrowBack);
    backBtn_.setStyle(ui::buttonDanger());
    place(backBtn_, 0);
    backBtn_.setOnClick([this] { backToMenu(); });

    if (daily)
        enterDailyMode();
}

const Puzzle* PuzzleScreen::current() const
{
    if (index_ < 0 || index_ >= static_cast<int>(puzzles_.size()))
        return nullptr;
    return &puzzles_[index_];
}

void PuzzleScreen::rebuildThemeFilter()
{
    const auto themes = puzzleThemes(puzzles_);
    if (!themeFilter_.empty()
        && std::find(themes.begin(), themes.end(), themeFilter_)
            == themes.end())
        themeFilter_.clear(); // stale hand-edited / removed tag -> All
    filtered_ = puzzleIndicesForTheme(puzzles_, themeFilter_);
    themeBtn_.setLabel(format("Theme: {0}",
        {themeFilter_.empty() ? tr("All") : themeFilter_}));
}

void PuzzleScreen::cycleThemeFilter()
{
    const auto themes = puzzleThemes(puzzles_);
    if (themes.empty())
        return;
    int pos = -1;
    if (!themeFilter_.empty()) {
        const auto it = std::find(themes.begin(), themes.end(), themeFilter_);
        if (it != themes.end())
            pos = static_cast<int>(it - themes.begin());
    }
    ++pos;
    themeFilter_ = pos >= static_cast<int>(themes.size()) ? "" : themes[pos];
    app_.config().set("puzzle.theme_filter", themeFilter_);
    app_.config().save();
    rebuildThemeFilter();
    if (!daily_ && !filtered_.empty())
        loadPuzzle(filtered_.front());
}

void PuzzleScreen::rateAttempt(bool solved)
{
    const auto* puzzle = current();
    if (attemptRated_ || !puzzle)
        return;
    attemptRated_ = true;

    auto& cfg = app_.config();
    const int opponent = tactics::puzzleDifficulty(puzzle->mateIn());
    cfg.setInt("puzzle.rating",
        tactics::ratingAfter(cfg.getInt("puzzle.rating",
                                       tactics::kInitialRating),
            opponent, solved));
    cfg.setInt("puzzle.rating_games",
        cfg.getInt("puzzle.rating_games", 0) + 1);
    if (solved)
        cfg.setInt("puzzle.rating_solves",
            cfg.getInt("puzzle.rating_solves", 0) + 1);
    for (const auto& theme : puzzle->themes) {
        const std::string base = "puzzle.theme." + theme;
        cfg.setInt(base + ".attempts", cfg.getInt(base + ".attempts", 0) + 1);
        if (solved)
            cfg.setInt(base + ".solved", cfg.getInt(base + ".solved", 0) + 1);
    }
    cfg.save();
}

std::string PuzzleScreen::themeAccuracyLine() const
{
    const auto& cfg = app_.config();
    int attempts = 0;
    int solved = 0;
    if (themeFilter_.empty()) {
        attempts = cfg.getInt("puzzle.rating_games", 0);
        solved = cfg.getInt("puzzle.rating_solves", 0);
    } else {
        const std::string base = "puzzle.theme." + themeFilter_;
        attempts = cfg.getInt(base + ".attempts", 0);
        solved = cfg.getInt(base + ".solved", 0);
    }
    const std::string label = themeFilter_.empty() ? tr("Themes") : themeFilter_;
    if (attempts <= 0)
        return format("{0}: no attempts yet", {label});
    const int pct = tactics::accuracyPercent(solved, attempts);
    return format("{0}: {1}/{2} ({3}%)", {label, std::to_string(solved),
                                         std::to_string(attempts),
                                         std::to_string(pct)});
}

void PuzzleScreen::loadPuzzle(int index)
{
    index_ = index;
    attemptRated_ = false;
    resetPosition();

    const auto* puzzle = current();
    if (!puzzle)
        return;

    board_ = *chess::Board::fromFen(puzzle->startFen);
    boardView_.setFlipped(puzzle->solverColor == chess::Color::Black);
    keyCursor_ = {4, 4};
}

void PuzzleScreen::resetPosition()
{
    const auto* puzzle = current();
    if (puzzle)
        board_ = *chess::Board::fromFen(puzzle->startFen);
    solutionPly_ = 0;
    playedSans_.clear();
    solved_ = false;
    revealed_ = false;
    hintLevel_ = 0;
    pendingReply_.reset();
    replyTimer_ = 0.f;
    promo_.reset();
    promoHover_ = -1;
    anim_.cancel();
    annotations_.clear();
    deselect();
    lastFrom_.reset();
    lastTo_.reset();
    refreshStatus();
}

bool PuzzleScreen::solverTurn() const
{
    const auto* puzzle = current();
    if (!puzzle || solved_)
        return false;
    return board_.sideToMove() == puzzle->solverColor && !pendingReply_;
}

bool PuzzleScreen::solverPieceAt(int file, int rank) const
{
    chess::Piece piece = board_.pieceAt(chess::squareOf(file, rank));
    const auto* puzzle = current();
    if (!puzzle)
        return false;
    return !piece.isNone() && piece.color == puzzle->solverColor;
}

void PuzzleScreen::selectPiece(int file, int rank)
{
    hl_.selectedSquare = {file, rank};
    hl_.legalMoveTargets.clear();
    chess::Square from = chess::squareOf(file, rank);
    for (const auto& m : chess::generateLegalMoves(board_)) {
        if (m.from == from) {
            hl_.legalMoveTargets.push_back({
                static_cast<int>(chess::fileOf(m.to)),
                static_cast<int>(chess::rankOf(m.to))});
        }
    }
}

void PuzzleScreen::tryMove(int targetFile, int targetRank)
{
    if (!hl_.selectedSquare || !solverTurn())
        return;

    chess::Square from =
        chess::squareOf(hl_.selectedSquare->first, hl_.selectedSquare->second);
    chess::Square to = chess::squareOf(targetFile, targetRank);

    const chess::Move* found = nullptr;
    std::vector<chess::Move> promos;
    // Named local: the pointer below must not dangle into a range-for
    // temporary (the game/local-game siblings hoist the vector too).
    const auto moves = chess::generateLegalMoves(board_);
    for (const auto& m : moves) {
        if (m.from == from && m.to == to) {
            found = &m;
            if (m.isPromotion()) promos.push_back(m);
        }
    }

    if (!found) {
        setStatus(tr("Illegal move"), 2.f);
        deselect();
        return;
    }

    // Puzzle mode always shows the picker: a stored line may need a
    // specific promotion piece, so auto-queen must not pre-empt it.
    if (found->isPromotion()) {
        buildPromotion(hl_.selectedSquare->first, hl_.selectedSquare->second,
                       targetFile, targetRank);
        return;
    }

    applySolverMove(*found);
}

void PuzzleScreen::buildPromotion(int fromFile, int fromRank, int toFile,
                                  int toRank)
{
    PromotionState ps;
    ps.fromFile = fromFile;
    ps.fromRank = fromRank;
    ps.toFile = toFile;
    ps.toRank = toRank;

    chess::Square from = chess::squareOf(fromFile, fromRank);
    chess::Square to = chess::squareOf(toFile, toRank);
    for (const auto& m : chess::generateLegalMoves(board_)) {
        if (m.from == from && m.to == to && m.isPromotion())
            ps.candidates.push_back(m);
    }
    promo_ = std::move(ps);
    promoHover_ = -1;
}

void PuzzleScreen::applyPromotionMove(chess::PieceType type)
{
    if (!promo_) return;
    for (const auto& m : promo_->candidates) {
        if (m.promotion == type) {
            promo_.reset();
            promoHover_ = -1;
            applySolverMove(m);
            return;
        }
    }
    cancelPromotion();
}

void PuzzleScreen::cancelPromotion()
{
    promo_.reset();
    promoHover_ = -1;
    deselect();
}

void PuzzleScreen::applySolverMove(const chess::Move& m)
{
    const auto* puzzle = current();
    if (!puzzle || !solverTurn())
        return;

    const chess::Move& expected = puzzle->solution[solutionPly_];
    if (!(m == expected)) {
        onWrongMove();
        return;
    }

    startMovePresentation(m);
    playedSans_.push_back(chess::san::toSan(board_, m));
    board_.makeMove(m);
    ++solutionPly_;
    deselect();
    refreshStatus();
    if (solutionPly_ >= static_cast<int>(puzzle->solution.size())) {
        onSolved();
        return;
    }
    scheduleReply();
}

void PuzzleScreen::startMovePresentation(const chess::Move& m)
{
    const auto& cfg = app_.config();
    const float duration = static_cast<float>(cfg.getFloat("animation.duration", 0.3));
    if (motion::movesEnabled(cfg) && duration > 0.f)
        anim_.start(m, board_, duration);
    app_.sounds().playMove(board_, m);
    lastFrom_ = {static_cast<int>(chess::fileOf(m.from)),
                 static_cast<int>(chess::rankOf(m.from))};
    lastTo_ = {static_cast<int>(chess::fileOf(m.to)),
               static_cast<int>(chess::rankOf(m.to))};
}

void PuzzleScreen::scheduleReply()
{
    const auto* puzzle = current();
    if (!puzzle)
        return;
    if (solutionPly_ >= static_cast<int>(puzzle->solution.size()))
        return;

    const auto& cfg = app_.config();
    const float duration = static_cast<float>(cfg.getFloat("animation.duration", 0.3));
    if (motion::movesEnabled(cfg) && duration > 0.f) {
        // Let the solver's slide finish before the defender answers.
        pendingReply_ = puzzle->solution[solutionPly_];
        replyTimer_ = duration;
        return;
    }
    fireReply();
}

void PuzzleScreen::fireReply()
{
    if (!pendingReply_)
        return;
    const chess::Move reply = *pendingReply_;
    pendingReply_.reset();
    replyTimer_ = 0.f;

    if (solutionPly_ >= static_cast<int>(current()->solution.size())) {
        refreshStatus();
        return;
    }

    startMovePresentation(reply);
    playedSans_.push_back(chess::san::toSan(board_, reply));
    board_.makeMove(reply);
    ++solutionPly_;
    refreshStatus();
}

void PuzzleScreen::onSolved()
{
    solved_ = true;
    rateAttempt(true);
    streak_.onSolved();
    app_.config().setInt("puzzle.best_streak", streak_.best);
    app_.config().save();
    setStatus(format("Solved! Streak {0}",
                     {std::to_string(streak_.current)}), 5.f);

    // 17.2: every solve counts toward all-time; the daily also marks its
    // day + streak (a skipped day resets via daily::solveStreak).
    const int solvedTotal = app_.config().getInt("puzzle.solved_total", 0) + 1;
    app_.config().setInt("puzzle.solved_total", solvedTotal);
    if (daily_) {
        const int last = app_.config().getInt("puzzle.daily_last", -1);
        const int streak = daily::solveStreak(
            last, app_.config().getInt("puzzle.daily_streak", 0), today_);
        app_.config().setInt("puzzle.daily_last", today_);
        app_.config().setInt("puzzle.daily_streak", streak);
        dailyStreak_ = streak;
        setStatus(format("Daily solved! Streak {0} - come back tomorrow.",
                         {std::to_string(streak)}), 999.f);
    }
    app_.config().save();
}

void PuzzleScreen::onWrongMove()
{
    rateAttempt(false);
    streak_.onFail();
    setStatus(tr("Not the move - puzzle restarted. Streak reset to 0."), 4.f);
    deselect();
    clearBoardInput();
    const std::string text = status_;
    resetPosition();
    status_ = text;
    statusTimer_ = 4.f;
}

void PuzzleScreen::hint()
{
    const auto* puzzle = current();
    // Audit 13: the defender-reply window is not the solver's turn — the
    // stored ply at solutionPly_ is the opponent's answer, so a hint there
    // circled the wrong piece and spent the one rated attempt on it.
    if (!puzzle || solved_ || revealed_ || !solverTurn())
        return;
    if (puzzle->solution.empty())
        return;

    if (hintLevel_ == 0) {
        rateAttempt(false); // the first hint makes the attempt assisted
        ++hintLevel_;
        const auto& m = puzzle->solution[solutionPly_];
        annotations_.clear();
        annotations_.toggleCircle(static_cast<int>(chess::fileOf(m.from)),
                                  static_cast<int>(chess::rankOf(m.from)));
        setStatus(tr("Hint: the mouse may circle the piece"), 4.f);
    } else if (hintLevel_ == 1) {
        ++hintLevel_;
        const auto& m = puzzle->solution[solutionPly_];
        annotations_.addArrow(static_cast<int>(chess::fileOf(m.from)),
                              static_cast<int>(chess::rankOf(m.from)),
                              static_cast<int>(chess::fileOf(m.to)),
                              static_cast<int>(chess::rankOf(m.to)));
        setStatus(tr("Arrow shows the full move"), 4.f);
    } else {
        setStatus(tr("The move is marked - play it!"), 2.f);
    }
}

void PuzzleScreen::revealLine()
{
    // Shared by the manual reveal and the daily's already-solved replay:
    // applies the whole stored line, no status or streak side effects.
    const auto* puzzle = current();
    if (!puzzle)
        return;
    // Audit 13: a reveal during the delayed defender reply used to leave
    // the armed reply behind; fireReply() then ran after the line was
    // played and refreshStatus() overwrote the reveal's status.
    pendingReply_.reset();
    replyTimer_ = 0.f;
    deselect();
    clearBoardInput();

    while (solutionPly_ < static_cast<int>(puzzle->solution.size())) {
        const chess::Move& m = puzzle->solution[solutionPly_];
        playedSans_.push_back(chess::san::toSan(board_, m));
        lastFrom_ = {static_cast<int>(chess::fileOf(m.from)),
                     static_cast<int>(chess::rankOf(m.from))};
        lastTo_ = {static_cast<int>(chess::fileOf(m.to)),
                   static_cast<int>(chess::rankOf(m.to))};
        board_.makeMove(m);
        ++solutionPly_;
    }
    app_.sounds().play(chess::client::Sfx::Checkmate);
}

void PuzzleScreen::revealSolution()
{
    const auto* puzzle = current();
    if (!puzzle || solved_ || revealed_)
        return;

    rateAttempt(false);
    streak_.onFail();
    revealed_ = true;
    hintLevel_ = 2;
    revealLine();

    if (daily_)
        setStatus(tr("Solution shown - come back tomorrow for a new daily."), 6.f);
    else
        setStatus(tr("Solution shown - streak reset. Press Next."), 6.f);
}

void PuzzleScreen::nextPuzzle()
{
    if (daily_) {
        leaveDailyMode();
        return;
    }
    if (filtered_.empty())
        return;
    const auto it = std::find(filtered_.begin(), filtered_.end(), index_);
    const int pos = it == filtered_.end()
        ? 0
        : (static_cast<int>(it - filtered_.begin()) + 1)
            % static_cast<int>(filtered_.size());
    loadPuzzle(filtered_[pos]);
}

void PuzzleScreen::enterDailyMode()
{
    if (puzzles_.empty())
        return;
    daily_ = true;
    refreshDailyStats();
    loadPuzzle(daily::dailyIndex(today_, static_cast<int>(puzzles_.size())));
    nextBtn_.setLabel(tr("Back to puzzles"));

    if (daily::solvedToday(app_.config().getInt("puzzle.daily_last", -1),
                           today_)) {
        // Already done today: replay the line for viewing, no new marks.
        revealed_ = true;
        hintLevel_ = 2;
        revealLine();
        setStatus(format("Daily solved - streak {0}. Come back tomorrow!",
                         {std::to_string(dailyStreak_)}), 999.f);
    } else {
        refreshStatus();
    }
}

void PuzzleScreen::leaveDailyMode()
{
    daily_ = false;
    nextBtn_.setLabel(tr("Next puzzle"));
    if (!filtered_.empty())
        loadPuzzle(filtered_.front());
}

void PuzzleScreen::refreshDailyStats()
{
    const int last = app_.config().getInt("puzzle.daily_last", -1);
    dailyStreak_ = daily::displayStreak(
        last, app_.config().getInt("puzzle.daily_streak", 0), today_);
}

void PuzzleScreen::backToMenu()
{
    // Audit 9.3: return to the app home — the hub when a hub card opened
    // this puzzle set, the legacy menu only for `general.entry` opt-outs.
    // RushScreen's override persists a beaten best before delegating.
    app_.goHome();
}

void PuzzleScreen::deselect()
{
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
}

void PuzzleScreen::clearBoardInput()
{
    drag_.cancel();
    dragFrom_.reset();
    rightPress_.reset();
}

void PuzzleScreen::syncViewHighlights()
{
    hl_.hoverSquare = boardView_.pixelToSquare(cursor_);
    hl_.lastMoveFrom = lastFrom_;
    hl_.lastMoveTo = lastTo_;
    hl_.cursorSquare = keyCursor_;
    chess::Color stm = board_.sideToMove();
    hl_.checkSquare = chess::inCheck(board_, stm)
        ? findKingSquare(board_, stm)
        : std::optional<std::pair<int, int>>{};
}

void PuzzleScreen::setStatus(std::string text, float seconds)
{
    status_ = std::move(text);
    statusTimer_ = seconds;
}

void PuzzleScreen::refreshStatus()
{
    const auto* puzzle = current();
    if (!puzzle) {
        setStatus(tr("No puzzles found (missing puzzles.pgn)"), 999.f);
        return;
    }
    if (daily_) {
        refreshDailyStats();
        if (daily::solvedToday(app_.config().getInt("puzzle.daily_last", -1),
                               today_))
            setStatus(format("Daily solved - streak {0}. Come back tomorrow!",
                             {std::to_string(dailyStreak_)}), 999.f);
        else {
            const std::string side = tr(
                puzzle->solverColor == chess::Color::White ? "White" : "Black");
            setStatus(format("{0} to move - mate in {1}",
                             {side, std::to_string(puzzle->mateIn())}), 999.f);
        }
        return;
    }
    if (solved_) {
        setStatus(format("Solved! Streak {0}  -  next puzzle?",
                         {std::to_string(streak_.current)}), 999.f);
        return;
    }
    const std::string side = tr(
        puzzle->solverColor == chess::Color::White ? "White" : "Black");
    setStatus(format("{0} to move - mate in {1}",
                     {side, std::to_string(puzzle->mateIn())}), 999.f);
}

PromoCell PuzzleScreen::promoCell(int index) const
{
    if (!promo_)
        return {{0.f, 0.f}, 0.f};
    return promoStackCell(boardView_.squareSize(), boardView_.boardOrigin(),
                          boardView_.isFlipped(), promo_->toFile,
                          promo_->toRank, index);
}

std::optional<chess::PieceType>
PuzzleScreen::promoTypeForKey(sf::Keyboard::Key key) const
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

void PuzzleScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (showingHelp_) { showingHelp_ = false; return; }
            if (promo_) { cancelPromotion(); return; }
            clearBoardInput();
            deselect();
            return;
        }

        // Tier 4 (v2.0.3 rule, round-4 audit): the help overlay gates every
        // other input — keys and clicks beneath it must not drive the board
        // (a cursor move or a click under the dim was a real move attempt).
        // Escape above and the Help toggle here are the only exits.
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
            case KeyboardAction::MoveCursor: {
                auto [df, dr] = cursorDelta(kp->code, boardView_.isFlipped());
                keyCursor_ = moveCursorStep(keyCursor_.first, keyCursor_.second, df, dr);
                return;
            }
            case KeyboardAction::Enter: {
                if (!solverTurn()) return;
                if (hl_.selectedSquare) {
                    if (*hl_.selectedSquare == keyCursor_) {
                        const auto from = chess::squareOf(
                            keyCursor_.first, keyCursor_.second);
                        if (selfCastleMove(board_, from))
                            tryMove(keyCursor_.first, keyCursor_.second);
                        else
                            deselect();
                    } else if (solverPieceAt(keyCursor_.first, keyCursor_.second)) {
                        selectPiece(keyCursor_.first, keyCursor_.second);
                    } else {
                        tryMove(keyCursor_.first, keyCursor_.second);
                    }
                } else {
                    if (solverPieceAt(keyCursor_.first, keyCursor_.second))
                        selectPiece(keyCursor_.first, keyCursor_.second);
                }
                return;
            }
            case KeyboardAction::PrevMove:
            case KeyboardAction::NextMove:
            case KeyboardAction::None:
            default:
                break;
        }
        return;
    }

    // Tier 4: clicks beneath the help overlay do nothing (buttons, promo
    // cells, and board squares all sit under the dim).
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
            return;
        }
        if (drag_.isActive()) drag_.move(local.x, local.y);
    }

    if (backBtn_.handleEvent(event, local)) return;
    if (hintBtn_.handleEvent(event, local)) return;
    if (solutionBtn_.handleEvent(event, local)) return;
    if (nextBtn_.handleEvent(event, local)) return;
    if (dailyBtn_.handleEvent(event, local)) return;
    if (themeBtn_.handleEvent(event, local)) return;

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left) {
            if (promo_) {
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
            hintLevel_ = 0;
            if (!solverTurn()) return;

            auto square = boardView_.pixelToSquare(local);
            if (!square) return;

            keyCursor_ = *square;
            drag_.press(local.x, local.y);
            cursor_ = local;
            dragFrom_ = *square;

            if (solverPieceAt(square->first, square->second))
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
                        && solverPieceAt(dragFrom_->first, dragFrom_->second)) {
                        selectPiece(dragFrom_->first, dragFrom_->second);
                        tryMove(square->first, square->second);
                    }
                } else if (hl_.selectedSquare) {
                    if (square && *square == *hl_.selectedSquare) {
                        const auto from =
                            chess::squareOf(square->first, square->second);
                        if (solverTurn() && selfCastleMove(board_, from))
                            tryMove(square->first, square->second);
                        else
                            deselect();
                    } else if (square && solverPieceAt(square->first, square->second)) {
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

void PuzzleScreen::update(float dtSec)
{
    anim_.update(dtSec);

    if (statusTimer_ < 999.f) {
        statusTimer_ -= dtSec;
        if (statusTimer_ <= 0.f)
            refreshStatus();
    }

    if (pendingReply_) {
        replyTimer_ -= dtSec;
        if (replyTimer_ <= 0.f)
            fireReply();
    }
}

void PuzzleScreen::drawBoardLayer(sf::RenderWindow& window)
{
    auto& font = app_.font();

    boardView_.drawSquares(window);
    syncViewHighlights();
    boardView_.drawHighlights(window, hl_, board_);
    boardView_.drawLabels(window, font);
    boardView_.drawPieces(window, font, board_, app_, &anim_);
    boardView_.drawAnnotations(window, annotations_.arrows(), annotations_.circles());

    if (drag_.isDragging() && dragFrom_) {
        chess::Piece dragged = board_.pieceAt(
            chess::squareOf(dragFrom_->first, dragFrom_->second));
        const auto* puzzle = current();
        if (!dragged.isNone() && puzzle && dragged.color == puzzle->solverColor)
            boardView_.drawDraggedPiece(window, font, dragged, cursor_, app_);
    }

    if (!promo_)
        return;
    const auto* puzzle = current();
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

        chess::PieceType pt = promo_->candidates[i].promotion;
        float pieceSize = c.size * 0.8f;
        float offset = (c.size - pieceSize) / 2.f;

        if (app_.piecesLoaded() && puzzle) {
            const auto& tex = app_.pieceTexture(puzzle->solverColor, pt);
            sf::Sprite sprite(tex);
            float scale = pieceSize / static_cast<float>(tex.getSize().x);
            sprite.setScale({scale, scale});
            sprite.setPosition({c.pos.x + offset, c.pos.y + offset});
            window.draw(sprite);
        } else {
            const char letters[] = {'P', 'N', 'B', 'R', 'Q', 'K'};
            unsigned int letterSize = static_cast<unsigned int>(c.size * 0.5f);
            if (letterSize < 12) letterSize = 12;
            ui::ScaledText letter(font,
                            std::string(1, letters[static_cast<int>(pt)]),
                            letterSize);
            letter.setFillColor(ui::overlay::cellGlyph);
            auto lb = letter.getLocalBounds();
            letter.setPosition({
                c.pos.x + (c.size - lb.size.x) / 2.f - lb.position.x,
                c.pos.y + (c.size - lb.size.y) / 2.f - lb.position.y});
            letter.draw(window);
        }
    }
}

void PuzzleScreen::draw(sf::RenderWindow& window)
{
    drawBoardLayer(window);

    // Panel
    const float px = panelLayout_.panelX;
    const float height = static_cast<float>(App::WindowHeight);
    sf::RectangleShape panel({panelLayout_.panelEdgeWidth, height});
    panel.setPosition({px, 0.f});
    panel.setFillColor(ui::pal::puzzlePanel);
    window.draw(panel);

    auto& font = app_.font();
    const auto* puzzle = current();
    std::string title = tr("Puzzles");
    if (daily_) {
        title = tr("Daily puzzle");
        std::time_t t = std::chrono::system_clock::to_time_t(
            std::chrono::system_clock::now());
        std::tm tm{};
        chess::time_compat::localTime(t, tm);
        char buf[32];
        if (std::strftime(buf, sizeof(buf), "%b %d", &tm) > 0)
            title = format("{0}  -  {1}", {title, std::string(buf)});
    } else if (puzzle) {
        // Position within the active filtered set (All keeps absolute order).
        const auto it = std::find(filtered_.begin(), filtered_.end(), index_);
        const int pos = it == filtered_.end()
            ? index_ + 1
            : static_cast<int>(it - filtered_.begin()) + 1;
        const int count = static_cast<int>(filtered_.size());
        const std::string side = tr(
            puzzle->solverColor == chess::Color::White ? "White" : "Black");
        title = format("Puzzle {0} of {1}  -  {2} mates in {3}",
                       {std::to_string(pos), std::to_string(count), side,
                        std::to_string(puzzle->mateIn())});
    }
    ui::ScaledText titleText(font, title, 15);
    titleText.setFillColor(ui::pal::textPrimary);
    titleText.setPosition({px + panelLayout_.buttonInsetX,
                           panelLayout_.puzzleTitleY});
    titleText.draw(window);

    ui::ScaledText streakText(font,
                        format("Streak {0}   best {1}",
                               {std::to_string(streak_.current),
                                std::to_string(streak_.best)}),
                        14);
    streakText.setFillColor(ui::pal::streakSage);
    streakText.setPosition({px + panelLayout_.buttonInsetX,
                            panelLayout_.puzzleStreakY});
    streakText.draw(window);

    ui::ScaledText statusText(font, status_, 14);
    statusText.setFillColor(solved_ ? ui::pal::ok
                                    : ui::pal::warnBanner);
    statusText.setPosition({px + panelLayout_.buttonInsetX,
                            panelLayout_.puzzleStatusY});
    statusText.draw(window);

    if (!playedSans_.empty()) {
        std::string line;
        for (const auto& s : playedSans_) {
            if (!line.empty()) line += ' ';
            line += s;
        }
        ui::ScaledText lineText(font, safeTruncate(line, 32), 14);
        lineText.setFillColor(ui::pal::solutionSlate);
        lineText.setPosition({px + panelLayout_.buttonInsetX,
                              panelLayout_.puzzleSolutionY});
        lineText.draw(window);
    }

    // 17.2 daily stats line: chain-alive streak + all-time solve count.
    {
        const int allTime = app_.config().getInt("puzzle.solved_total", 0);
        ui::ScaledText dailyText(font,
                           format("Daily streak {0}  -  all-time {1}",
                                  {std::to_string(dailyStreak_),
                                   std::to_string(allTime)}),
                           13);
        dailyText.setFillColor(ui::pal::textGhost);
        dailyText.setPosition({px + panelLayout_.buttonInsetX,
                               panelLayout_.puzzleDailyY});
        dailyText.draw(window);
    }

    // 21.2 tactics dashboard: rating plus the active theme's accuracy.
    {
        const int rating =
            app_.config().getInt("puzzle.rating", tactics::kInitialRating);
        ui::ScaledText ratingText(font,
                            format("Rating {0}  -  {1}",
                                   {std::to_string(rating),
                                    themeAccuracyLine()}),
                            13);
        ratingText.setFillColor(ui::pal::textGhost);
        ratingText.setPosition({px + panelLayout_.buttonInsetX,
                                panelLayout_.puzzleThemeY});
        ratingText.draw(window);
    }

    // 21.2 all-themes accuracy breakdown under the dashboard line.
    {
        auto& cfg = app_.config();
        const auto rows = tactics::themeProgress(puzzleThemes(puzzles_),
            [&](const std::string& key, int fallback) {
                return cfg.getInt(key, fallback);
            });
        const float listBottom = panelLayout_.buttonY(5) - 14.f;
        float y = panelLayout_.puzzleBreakdownY;
        for (const auto& row : rows) {
            if (y > listBottom)
                break;
            const std::string line = row.attempts <= 0
                ? format("{0}: no attempts yet", {row.theme})
                : format("{0}: {1}/{2} ({3}%)",
                    {row.theme, std::to_string(row.solved),
                     std::to_string(row.attempts),
                     std::to_string(row.percent())});
            ui::ScaledText rowText(font, line, 12);
            rowText.setFillColor(ui::pal::textGhost);
            rowText.setPosition({px + panelLayout_.buttonInsetX, y});
            rowText.draw(window);
            y += panelLayout_.puzzleBreakdownStep;
        }
    }

    hintBtn_.setEnabled(puzzle && !solved_);
    solutionBtn_.setEnabled(puzzle && !solved_ && !revealed_);
    nextBtn_.setEnabled(puzzle);
    dailyBtn_.setEnabled(puzzle && !daily_);
    themeBtn_.setEnabled(puzzle && !daily_);
    hintBtn_.draw(window, font);
    solutionBtn_.draw(window, font);
    nextBtn_.draw(window, font);
    if (!daily_) dailyBtn_.draw(window, font);
    if (!daily_) themeBtn_.draw(window, font);
    backBtn_.draw(window, font);

    if (showingHelp_) drawHelpOverlay(window);
}

void PuzzleScreen::drawHelpOverlay(sf::RenderWindow& window)
{
    auto& font = app_.font();

    sf::RectangleShape dim(
        {static_cast<float>(App::WindowWidth),
         static_cast<float>(App::WindowHeight)});
    dim.setFillColor(ui::overlay::dim);
    window.draw(dim);

    const std::string lines[] = {
        tr("Puzzle shortcuts"),
        tr("Drag or click - play the winning move"),
        tr("Arrows - move cursor, Enter - play"),
        tr("Space - deselect"),
        tr("F - flip board"),
        tr("Q R B N or 1-4 - choose promotion"),
        tr("Right drag - draw arrows"),
        tr("Hint (twice) / Show solution - assist"),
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
    const float px = (static_cast<float>(App::WindowWidth) - panelW) / 2.f;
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
        auto lb = t.getLocalBounds();
        t.setPosition({
            px + (panelW - lb.size.x) / 2.f - lb.position.x,
            y - lb.position.y});
        t.draw(window);
        y += RowH;
    }
}

} // namespace chess::client
