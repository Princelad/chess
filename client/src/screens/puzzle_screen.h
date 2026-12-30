#pragma once

#include "app.h"
#include "board_interaction.h"
#include "board_layout.h"
#include "boardview.h"
#include "move_animator.h"
#include "puzzles.h"
#include "promo_state.h"
#include "widgets/button.h"

#include <chess/board.h>
#include <chess/move.h>
#include <chess/types.h>

#include <optional>
#include <string>
#include <vector>

namespace chess::client {

// Offline puzzle mode (12.2): mate-in-N positions from the bundled
// assets/puzzles.pgn. The solver plays; every correct move triggers the
// stored defender reply, a wrong move restarts the puzzle and zeroes the
// streak, and the best streak persists via config (puzzle.best_streak).
// 17.2 adds the daily mode: one date-seeded puzzle per day whose solve
// marks puzzle.daily_last / puzzle.daily_streak (a skipped day resets the
// streak); the header carries the daily streak + all-time solve stats.
// Pure puzzle data/rules live in puzzles.{h,cpp} and daily.{h,cpp}; this
// screen has no logic of its own worth testing.
class PuzzleScreen : public Screen {
public:
    explicit PuzzleScreen(App& app, bool daily = false);

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

protected:
    // 17.1: RushScreen derives and swaps the flow hooks (advance instead of
    // restart on fail, auto-advance on solve, timed solver guard).
    virtual void onSolved();
    virtual void onWrongMove();
    virtual void revealSolution();
    virtual void nextPuzzle();
    virtual void backToMenu();
    virtual bool solverTurn() const;

    // Board + promotion picker rendering shared verbatim by both screens;
    // each screen draws its own panel around it.
    void drawBoardLayer(sf::RenderWindow& window);
    void layoutPanel();

    const Puzzle* current() const;
    void loadPuzzle(int index);
    void resetPosition();
    void refreshDailyStats();
    void enterDailyMode();
    void leaveDailyMode();
    void revealLine();
    void rebuildThemeFilter();
    void cycleThemeFilter();
    void rateAttempt(bool solved);
    std::string themeAccuracyLine() const;

    void selectPiece(int file, int rank);
    void tryMove(int targetFile, int targetRank);
    void buildPromotion(int fromFile, int fromRank, int toFile, int toRank);
    void applyPromotionMove(chess::PieceType type);
    void cancelPromotion();
    void applySolverMove(const chess::Move& m);
    void startMovePresentation(const chess::Move& m);
    void scheduleReply();
    void fireReply();
    void hint();

    bool solverPieceAt(int file, int rank) const;
    void deselect();
    void clearBoardInput();
    void syncViewHighlights();
    void setStatus(std::string text, float seconds = 999.f);
    void refreshStatus();
    PromoCell promoCell(int index) const;
    std::optional<chess::PieceType> promoTypeForKey(sf::Keyboard::Key key) const;
    void drawHelpOverlay(sf::RenderWindow& window);

    App& app_;
    std::vector<Puzzle> puzzles_;
    int index_ = -1;
    PuzzleStreak streak_;

    Board board_;
    int solutionPly_ = 0; // next solution ply the solver owes
    std::vector<std::string> playedSans_;
    bool solved_ = false;
    bool revealed_ = false;
    int hintLevel_ = 0;

    BoardView boardView_;
    // 15.1: composed panel geometry (shared board composer consumer).
    layout::BoardLayout panelLayout_;
    HighlightState hl_;
    BoardAnnotations annotations_;
    DragTracker drag_;
    std::optional<std::pair<int, int>> dragFrom_;
    std::optional<std::pair<int, int>> rightPress_;
    std::optional<std::pair<int, int>> lastFrom_;
    std::optional<std::pair<int, int>> lastTo_;
    sf::Vector2f cursor_{0.f, 0.f};
    std::pair<int, int> keyCursor_{4, 4};
    bool showingHelp_ = false;

    MoveAnimator anim_;
    std::optional<chess::Move> pendingReply_;
    float replyTimer_ = 0.f;
    int promoHover_ = -1;
    std::optional<PromotionState> promo_;

    Button hintBtn_;
    Button solutionBtn_;
    Button nextBtn_;
    Button backBtn_;
    Button dailyBtn_; // 17.2: normal-mode entry into the daily puzzle
    Button themeBtn_; // 21.2: theme filter cycler

    // 21.2 themes + tactics rating. `filtered_` holds absolute puzzle
    // indices; empty filter = the whole set.
    std::string themeFilter_;
    std::vector<int> filtered_;
    bool attemptRated_ = false; // one rated attempt per puzzle load

    // 17.2 daily mode state (daily_ = the date-seeded one-a-day puzzle).
    bool daily_ = false;
    int today_ = 0;       // day number of the screen's session day
    int dailyStreak_ = 0; // display streak (chain-alive adjusted)

    // Panel text widgets rebuilt per puzzle / per status change.
    std::string title_;
    std::string status_;
    float statusTimer_ = 0.f;
    std::string playedLine_;
};

} // namespace chess::client
