#pragma once

#include <SFML/Graphics.hpp>

namespace chess::client {

class BoardView;

// 15.1: the shared board composer — the ONE writer of the right-panel
// rect math. Every board-bearing screen queries this struct for its
// geometry (player cards, status, move list, action rows, chat bundle,
// eval slot, puzzle header); screens keep their event handling and own
// no rect arithmetic of their own.
//
// Row values reproduce the pre-15.1 hand-drawn geometry of each screen
// verbatim — this is a consolidation refactor, not a restyle. New panel
// shapes are built by changing THIS module, never re-deriving floats on
// a call site.
namespace layout {

// Per-screen parameterization (exactly one stack flag per screen; chat
// accompanies the card stack on the online GameScreen — spectator mode
// renders the same bundle with the input disabled by the screen).
struct BoardLayoutOptions {
    bool cards = false;    // player-card bands + status + "Moves" header stack
    bool analysis = false; // analysis label stack + eval text slot
    bool chat = false;     // chat bundle pinned under the action row
    bool puzzle = false;   // puzzle header rows + stacked action column
    bool report = false;   // 16.3 game report: label pile, accuracy bars,
                           // legend, worst-move rows
    bool daily = false;    // 22.4 daily correspondence game: label pile,
                           // move list, action rows, confirm box, back row
    bool lesson = false;   // 21.4 read-only annotated lesson browser
};

struct BoardLayout {
    // Panel band. `panelWidth` leaves the 8 px right margin the Hud
    // family widgets use; `panelEdgeWidth` is the full-bleed band the
    // puzzle (and any edge-to-edge) renderer paints.
    float panelX = 0.f;
    float panelWidth = 0.f;
    float panelEdgeWidth = 0.f;

    // 24.2: card surface behind the right-panel stack. Wraps the content
    // columns with padding, stays 4 px off the window edge and 8 px off
    // the board; a chat-less card stack stops under its action row.
    sf::FloatRect panelCard{};

    // Card-stack rows (opts.cards): the Hud family's fixed vertical
    // table — opponent band, status, separator, "Moves" header, move
    // list, nav buttons, then the shared action row.
    float opponentNameY = 0.f;
    float opponentCapturedY = 0.f;
    float localNameY = 0.f;
    float localCapturedY = 0.f;
    float statusY = 0.f;
    float separatorY = 0.f;
    float moveHeaderY = 0.f;
    sf::FloatRect moveList{};
    sf::FloatRect navRow{};
    float actionRowY = 0.f; // first action row top (former contentBottom)
    float actionRowH = 30.f;

    // Player card bands (opts.cards): a full card backdrop spanning both
    //rows of one seat (name row on top, captured glyphs below). Name /
    // captured rows keep their exact pre-15.1 Y positions — the bands
    // frame them without shifting anything.
    sf::FloatRect opponentCard{};
    sf::FloatRect localCard{};

    // Quick-message chips (15.4, opts.chat): one row of canned greetings
    // pinned between the log and the input; the log yields room for it.
    sf::FloatRect chipRow{};

    // Action slot in the card stack's action row: a left-to-right run of
    // equal-pitch buttons starting at the panel edge (the writer of the
    // 96/6 and 140/8 shapes the screens quoted before the composer).
    sf::FloatRect actionRect(int index, float width, float gap = 6.f) const
    {
        return sf::FloatRect(
            sf::Vector2f(panelX + static_cast<float>(index) * (width + gap),
                         actionRowY),
            sf::Vector2f(width, actionRowH));
    }

    // Same left-to-right strip at an arbitrary composed row.
    sf::FloatRect actionRectAt(float y, int index, float width,
                               float gap = 6.f, float height = 30.f) const
    {
        return sf::FloatRect(
            sf::Vector2f(panelX + static_cast<float>(index) * (width + gap), y),
            sf::Vector2f(width, height));
    }

    // Chat bundle (opts.chat), online GameScreen only.
    float chatSeparatorY = 0.f;
    float chatLabelY = 0.f;
    sf::FloatRect chatPanel{}; // log area under the label
    sf::FloatRect chatInput{};

    // Analysis rows (opts.analysis).
    float analysisTitleY = 0.f;
    float analysisInfoY = 0.f;
    float analysisPlyY = 0.f;
    float moveListTop = 0.f;   // analysis move list spans moveListTop..-Bottom
    float moveListBottom = 0.f;
    sf::FloatRect navRowA{};   // analysis nav row (taller than the Hud's)
    float evalTextY = 0.f;
    float evalTurnY = 0.f;
    float evalGraphY = 0.f;    // 16.4: win% polyline strip
    float evalGraphH = 0.f;
    float pvToggleY = 0.f;     // 16.4: PV-arrows checkbox row
    float freeButtonsY = 0.f;  // 25.3: Undo / Reset / Game line row
    float fenFieldY = 0.f;     // 25.3: FEN field + Load / Paste row
    float ioFieldY = 0.f;      // 21.3: PGN path / study name field
    float ioButtonsY = 0.f;    // 21.3: Import / Save / Open row
    float hintY = 0.f;

    // Puzzle rows (opts.puzzle).
    float puzzleTitleY = 0.f;
    float puzzleStreakY = 0.f;
    float puzzleStatusY = 0.f;
    float puzzleSolutionY = 0.f;
    float puzzleDailyY = 0.f; // 17.2: daily-streak + all-time stats line
    float puzzleThemeY = 0.f; // 21.2: active-theme accuracy line
    float puzzleBreakdownY = 0.f;  // 21.2: all-themes accuracy list
    float puzzleBreakdownStep = 0.f;
    float buttonInsetX = 0.f;
    float buttonWidth = 0.f;
    float buttonHeight = 0.f;
    float buttonStep = 0.f;   // vertical pitch of the action column
    float buttonBottomY = 0.f; // bottom row (the "Menu" button)
    // Row for the k-th button counted from the bottom (0 = Menu).
    float buttonY(int fromBottom) const
    {
        return buttonBottomY - static_cast<float>(fromBottom) * buttonStep;
    }

    // Report rows (opts.report): the label pile over an analysis-sized move
    // list, then the report body under the nav row — accuracy bars (label
    // column + 12 px track), a one-line class legend, and the worst-move
    // rows (worstTop + worstStep pitch, bounded by the bottom-edge hint).
    float reportTitleY = 0.f;
    float reportResultY = 0.f;
    float reportOpeningY = 0.f;
    float reportPlyY = 0.f;
    float accuracyWhiteY = 0.f;
    float accuracyBlackY = 0.f;
    float accuracyLabelW = 0.f; // left label column before the bar track
    float accuracyBarH = 0.f;
    float legendY = 0.f;
    float worstHeaderY = 0.f;
    float worstTop = 0.f;
    float worstStep = 0.f;

    // Daily correspondence stack (22.4): label pile over the move list and
    // nav row, then the two action rows, confirm-moves checkbox and back
    // button.
    float dailyTitleY = 0.f;
    float dailyInsetX = 0.f; // small left gutter for daily panel labels
    float dailyStatusY = 0.f;
    float dailyPlyY = 0.f;
    float dailyActionY = 0.f;
    float dailyAction2Y = 0.f;
    float dailyConfirmY = 0.f;
    float dailyBackY = 0.f;

    // Lesson stack (21.4): title / progress / description pile, wrapped
    // comment body, move-step navigation, lesson navigation and Back.
    float lessonTitleY = 0.f;
    float lessonProgressY = 0.f;
    float lessonDescriptionY = 0.f;
    float lessonCommentY = 0.f;
    float lessonCommentBottom = 0.f;
    float lessonNavY = 0.f;
    float lessonLessonNavY = 0.f;
    float lessonBackY = 0.f;

    // Board rect passthrough read from the BoardView — consumers get the
    // full picture from one struct.
    sf::Vector2f boardOrigin{};
    float boardSize = 0.f;
    float squareSize = 0.f;
};

BoardLayout composeBoardLayout(float windowWidth, float windowHeight,
                               const BoardView& board,
                               BoardLayoutOptions options);

} // namespace layout
} // namespace chess::client
