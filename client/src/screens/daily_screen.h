#pragma once

#include "app.h"
#include "board_interaction.h"
#include "board_layout.h"
#include "boardview.h"
#include "promo_state.h"
#include "widgets/button.h"
#include "widgets/checkbox.h"
#include "widgets/label.h"
#include "widgets/move_navigator.h"
#include "widgets/panel.h"
#include "widgets/text_field.h"

#include <chess/board.h>
#include <chess/move.h>
#include <chess/net/messages.h>
#include <chess/types.h>
#include <chess/variant.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chess::client {

// Daily/correspondence browser (22.4): lists this account's daily games
// (your move first), creates a game, joins an open game by id, and hands
// a selected game to DailyGameScreen. Runs on the connect flow's
// browse-only link; leaving disconnects (audit 9.4).
class DailyScreen : public Screen {
public:
    explicit DailyScreen(App& app);
    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    enum class Phase { Busy, List };

    void request();
    void leaveScreen();
    void createGame();
    void joinById();
    void openRow(std::int64_t id);
    void cycleVariant();
    void cycleDays();
    void updateCycleLabels();
    void rebuildRows();
    void refreshRowLabels(std::int64_t now);
    void layoutWidgets();

    App& app_;
    Phase phase_ = Phase::Busy;
    std::vector<chess::net::DailyGameRowMsg> rows_;
    std::size_t topRow_ = 0;
    float panelX_ = 170.f;
    std::int64_t lastTickSec_ = 0;
    bool needsRefresh_ = false;
    int variantIndex_ = 0;
    int daysIndex_ = 1; // presets {1,3,7,14} -> 3d default

    static constexpr int PageRows = 10;
    static constexpr int VariantCount = 6;
    static constexpr int DayPresetCount = 4;

    Panel bg_;
    Label title_;
    Label status_;
    Button backBtn_;
    Button variantBtn_;
    Button daysBtn_;
    Button createBtn_;
    Button joinBtn_;
    TextField joinField_;
    std::vector<Button> rowButtons_;
};

// One daily game over the live browse link: replays the SAN chain, lets
// the player step through it with the MoveNavigator, and sends moves /
// resign / draw offer / draw answer. The server echoes DailyStateMsg
// after every accepted action, so the board is server-authoritative.
class DailyGameScreen : public Screen {
public:
    DailyGameScreen(App& app, const chess::net::DailyStateMsg& state);
    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    void layoutPanel();
    void applyState(const chess::net::DailyStateMsg& state, bool initial);
    void refreshStatus();
    void setStatus(std::string text, bool warn);
    bool liveConn() const;
    bool canPlay() const;
    bool ownPieceAt(int file, int rank) const;
    void selectPiece(int file, int rank);
    void deselect();
    void clearBoardInput();
    void tryMove(int targetFile, int targetRank);
    void commitMove(const chess::Move& move);
    void sendPendingMove();
    void cancelPendingMove();
    void buildPromotion(const std::vector<chess::Move>& moves,
                        int toFile, int toRank);
    void applyPromotionMove(chess::PieceType type);
    void cancelPromotion();
    PromoCell promoCell(int index) const;
    std::optional<chess::PieceType> promoTypeForKey(
        sf::Keyboard::Key key) const;
    void sendResign();
    void sendDrawOffer();
    void sendDrawAnswer(bool accept);
    void requestRefresh();
    void updateButtons();
    void syncViewHighlights();
    void drawBoardLayer(sf::RenderWindow& window);
    void drawHelpOverlay(sf::RenderWindow& window);

    App& app_;
    chess::net::DailyGameRowMsg row_;
    chess::Variant variant_ = chess::Variant::Standard;
    bool hasState_ = false;

    BoardView boardView_;
    layout::BoardLayout panelLayout_;
    MoveNavigator navigator_;
    HighlightState hl_;
    DragTracker drag_;
    std::optional<std::pair<int, int>> dragFrom_;
    bool pressWasOwn_ = false;
    bool wasSelectedBeforePress_ = false;
    std::pair<int, int> keyCursor_{4, 4};
    sf::Vector2f cursor_{0.f, 0.f};
    std::optional<PromotionState> promo_;
    int promoHover_ = -1;
    std::optional<chess::net::DailyMoveMsg> pendingMove_;
    bool moveSent_ = false;
    bool showingHelp_ = false;

    std::string status_;
    bool statusWarn_ = false;

    Checkbox confirmCheck_;
    Button resignBtn_;
    Button drawBtn_;
    Button acceptBtn_;
    Button declineBtn_;
    Button confirmBtn_;
    Button cancelBtn_;
    Button backBtn_;
};

} // namespace chess::client
