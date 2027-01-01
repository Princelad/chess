#pragma once

#include "app.h"
#include "board_layout.h"
#include "boardview.h"
#include "analysis_lines.h"
#include "board_edit.h"
#include "board_interaction.h"
#include "eval_harness.h"
#include "promo_state.h"
#include "widgets/button.h"
#include "widgets/checkbox.h"
#include "widgets/label.h"
#include "widgets/move_navigator.h"
#include "widgets/text_field.h"
#include <chess/board.h>
#include <chess/move.h>
#include <chess/uci/engine.h>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <chess/net/messages.h>

namespace chess::client {

struct PlyEval {
    int score_cp = 0;
    bool isMate = false;
    int mateIn = 0;
    std::string bestMove;
    std::vector<std::string> pv; // 16.4: full principal variation (UCI tokens)
};

class AnalysisScreen : public Screen {
public:
    AnalysisScreen(App& app,
                   Board initialBoard,
                   std::vector<chess::Move> moves,
                   std::vector<std::string> sanMoves,
                   std::string result);
    ~AnalysisScreen() override;

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    void startEngineAnalysis();
    void syncHighlights();
    void drawEvalBar(sf::RenderWindow& window) const;
    void drawBestMoveArrows(sf::RenderWindow& window) const;
    void drawEvalText(sf::RenderWindow& window);
    void drawEvalGraph(sf::RenderWindow& window);
    void drawExplorer(sf::RenderWindow& window);
    void drawLines(sf::RenderWindow& window);
    void layoutPanel();

    // 21.1 opening explorer: request stats for the shown position, apply a
    // clicked archive move onto a scratch line, and drop the scratch line
    // when the navigator moves again.
    void refreshExplorer();
    bool applyExplorerReply(const net::ExplorerReplyMsg& msg);
    int explorerRowAt(float y) const;
    void exploreMove(const std::string& san);
    void previewLine(const std::vector<std::string>& uci);
    void clearScratch();
    void invalidateExplorerCache();
    const Board& shownBoard() const;

    // 25.3 free play + board editing: scratch board input, promotion picker,
    // FEN row and scratch-position annotation keying.
    void loadFenFromField();
    void pasteFen();
    void selectPiece(int file, int rank);
    void deselect();
    bool ownPieceAt(int file, int rank) const;
    void tryScratchMove(int targetFile, int targetRank);
    void applyScratchMove(const chess::Move& m);
    void buildPromotion(int fromFile, int fromRank, int toFile, int toRank);
    void applyPromotionMove(chess::PieceType type);
    void cancelPromotion();
    void clearBoardInput();
    PromoCell promoCell(int index) const;
    std::optional<chess::PieceType> promoTypeForKey(sf::Keyboard::Key key) const;
    std::string scratchNotesKey() const;
    void syncScratchNotes();
    void saveScratchNotes();

    // 16.4 annotation editing + persistence (client-local config).
    void loadNotes();
    void saveCurrentNotes();

    // 25.2 whole-game review: start/stream the harness report and jump to
    // mistakes through the move list.
    void startReview();
    void pollReview();
    void applyReviewSnapshot(const EvalReport& report);
    void jumpToMistake(bool forward);

    // 21.3: PGN import + studies. loadGame swaps the whole replay identity
    // (notes hash, eval key, navigator, engine search) in place.
    void loadGame(Board initialBoard, std::vector<chess::Move> moves,
                  std::vector<std::string> sanMoves, std::string result);
    void importPgnFile(const std::string& path);
    void saveStudy(const std::string& name);
    void openStudy(const std::string& name);
    void setStatus(std::string text);
    void layoutIoRow();

    static constexpr float EvalBarWidth = 20.f;

    App& app_;
    std::string resultText_;
    std::vector<PlyEval> evals_;
    std::vector<bool> evalDone_;   // ply holds engine data (eval graph)
    MoveNavigator navigator_;

    BoardView boardView_;
    // 15.1: composed panel geometry (shared board composer consumer).
    layout::BoardLayout panelLayout_;
    HighlightState hl_;

    std::unique_ptr<uci::UciEngine> engine_;
    bool engineReady_ = false;
    // Atomic: the engine's onInfo callback reads it from the search
    // thread while the UI writes it in update()/startEngineAnalysis().
    std::atomic<int> analysisPly_{-1};
    int lastAnalyzedPly_ = -1; // re-arm trigger when navigation moves on
    mutable std::mutex evalMutex_;
    // Round-4 audit: every bestmove this screen can receive is an artifact
    // of a search that stop() killed (analysis runs go infinite — a search
    // never completes on its own). The flag marks the artifact window of a
    // restart so the stale answer is dropped instead of stopping the fresh
    // search against the new position.
    bool dropNextBestMove_ = false;

    Label resultLabel_;
    Label analysisLabel_;
    Label plyLabel_;
    Label hint_;
    Label evalTextLabel_;
    Label turnLabel_;

    // 16.4: PV-arrows toggle + eval-graph chip source + annotations.
    Checkbox pvToggle_;
    std::vector<signed char> classLayer_;
    EvalKey key_{};

    // 25.2 whole-game review: harness progress mirrors + mistake jumps.
    Button reviewBtn_;
    Button prevMistakeBtn_;
    Button nextMistakeBtn_;
    std::vector<int> mistakes_;
    int lastReviewDone_ = -1;
    int seededNodes_ = 0;
    EvalState lastReviewState_ = EvalState::Idle;
    EvalState reviewState_ = EvalState::Idle;
    int reviewDone_ = 0;
    int reviewTotal_ = 0;
    bool reviewStarted_ = false;
    std::string notesHash_;
    std::vector<BoardAnnotations> notes_;
    DragTracker rightDrag_{12.f};

    // 21.1 opening explorer. `explorerReplyFen_`/`explorerRequestFen_` key
    // the rows and the in-flight request so a late reply for a position the
    // user already left is dropped; `exploreBoard_` is a click-built scratch
    // line shown instead of the navigator's position until any nav step.
    Checkbox explorerToggle_;
    Checkbox linesToggle_;
    std::vector<uci::SearchInfo> lines_; // Multi-PV top lines for the shown ply
    struct LineHit {
        sf::FloatRect rect;
        std::vector<std::string> prefix;
    };
    std::vector<LineHit> lineHits_;
    std::vector<net::ExplorerRowMsg> explorerRows_;
    std::string explorerReplyFen_;
    std::string explorerRequestFen_;
    std::string explorerNote_;
    bool explorerWaiting_ = false;
    boardedit::Line scratch_;
    int scratchBasePly_ = 0;

    // 25.3: left-board scratch input + promotion picker.
    DragTracker drag_;
    std::optional<std::pair<int, int>> dragFrom_;
    std::optional<PromotionState> promo_;
    int promoHover_ = -1;
    sf::Vector2f cursor_{0.f, 0.f};
    BoardAnnotations scratchNotes_;
    std::string scratchNotesKey_;

    // 25.3 free-play controls: Undo/Reset/Game line row + FEN field row.
    Button freeUndoBtn_;
    Button freeResetBtn_;
    Button gameLineBtn_;
    TextField fenField_;
    Button loadFenBtn_;
    Button pasteFenBtn_;

    // 21.3 PGN import / study row: one field serves both (a path for Import,
    // a study name for Save/Open) with a timed status in the hint line.
    TextField pathField_;
    Button importBtn_;
    Button saveStudyBtn_;
    Button openStudyBtn_;
    std::string statusText_;
    float statusSec_ = 0.f;
};

} // namespace chess::client