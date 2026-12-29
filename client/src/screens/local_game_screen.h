#pragma once

#include "app.h"
#include "board_interaction.h"
#include "boardview.h"
#include "bot_personas.h"
#include "game_over_transition.h"
#include "hud.h"
#include "move_animator.h"
#include "promo_state.h"
#include "widgets/button.h"
#include "widgets/checkbox.h"
#include <chess/board.h>
#include <chess/move.h>
#include <chess/net/messages.h>
#include <chess/types.h>
#include <chess/uci/engine.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace chess::client {

class LocalGameScreen : public Screen {
public:
    // 17.3: local play always runs against a persona (skill level + depth
    // cap + move-time budget under a named bot card).
    LocalGameScreen(App& app, Color myColor, std::string enginePath,
                    const personas::Persona& persona);
    ~LocalGameScreen() override;

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    void selectPiece(int file, int rank);
    void tryMove(int targetFile, int targetRank);
    void deselect();
    void applyMove(const chess::Move& m);
    void buildPromotion(int fromFile, int fromRank, int toFile, int toRank);
    void applyPromotionMove(chess::PieceType type);
    void cancelPromotion();
    void syncViewHighlights();
    void clearBoardInput();
    void layoutPanel();
    bool ownPieceAt(int file, int rank);
    sf::FloatRect autoQueenRect() const;
    std::optional<chess::PieceType> promoTypeForKey(sf::Keyboard::Key key) const;
    bool applyEngineMove();
    void checkGameOver();
    // Audit 7.2: the engine can never answer again (init failure, mid-game
    // death or a consumed-but-unusable bestmove) — it resigns and the game
    // ends instead of wedging every input path behind "thinking...".
    void engineResign(float delaySec, const std::string& note);
    void takeback();
    void finishGameOver();
    void returnToMenu();
    void drawHelpOverlay(sf::RenderWindow& window);

    App& app_;
    Color myColor_;
    BoardView boardView_;
    // 15.1: composed panel geometry (shared board composer consumer).
    layout::BoardLayout panelLayout_;
    HighlightState hl_;
    BoardAnnotations annotations_;
    DragTracker drag_;
    std::optional<std::pair<int, int>> dragFrom_;
    std::optional<std::pair<int, int>> rightPress_;
    sf::Vector2f cursor_{0.f, 0.f};
    // 15.5 board entrance (see GameScreen): elapsed fade seconds, armed in
    // the ctor only; nullopt = disabled.
    std::optional<float> entranceSec_;
    std::pair<int, int> keyCursor_{4, 4};
    bool showingHelp_ = false;
    MoveAnimator anim_;
    int promoHover_ = -1;
    std::optional<PromotionState> promo_;
    Checkbox autoQueenCheck_;
    Hud hud_;
    bool myTurn_ = false;
    bool gameOver_ = false;
    bool engineThinking_ = false;
    bool engineFailed_ = false;
    GameOverTransition gameOverTransition_;

    std::unique_ptr<uci::UciEngine> engine_;
    personas::Persona persona_; // 17.3: strength preset (skill/depth/time)

    PromoCell promoCell(int index) const;
    Button backBtn_;
    Button takebackBtn_;
};

} // namespace chess::client