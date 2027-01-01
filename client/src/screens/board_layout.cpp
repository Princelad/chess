#include "board_layout.h"

#include "boardview.h"

namespace chess::client::layout {

BoardLayout composeBoardLayout(float windowWidth, float windowHeight,
                               const BoardView& board,
                               BoardLayoutOptions options)
{
    BoardLayout l;

    // Board rect passthrough.
    l.boardOrigin = board.boardOrigin();
    l.boardSize = board.squareSize() * 8.f;
    l.squareSize = board.squareSize();

    // Panel band: the single definition of both width shapes.
    l.panelX = board.panelX();
    l.panelEdgeWidth = windowWidth - l.panelX;
    l.panelWidth = windowWidth - l.panelX - 8.f;

    // 24.2 screen recomposition: one card surface behind the right stack.
    // A chat-less card stack (local play) ends under its action row.
    const float cardTop = 8.f;
    float cardBottom = windowHeight - 8.f;
    const bool cardStackOnly = options.cards && !options.chat;

    // Card stack (Hud family): the fixed vertical table games have always
    // drawn — opponent band, status, separator, "Moves" header, move list,
    // nav buttons, shared action row.
    if (options.cards) {
        l.opponentNameY = 20.f;
        l.opponentCapturedY = 42.f;
        l.localNameY = 66.f;
        l.localCapturedY = 88.f;
        l.statusY = 112.f;
        l.separatorY = 134.f;
        l.moveHeaderY = 144.f;

        l.moveList = sf::FloatRect(
            sf::Vector2f(l.panelX, 162.f),
            sf::Vector2f(l.panelWidth, 398.f - 162.f));
        l.navRow = sf::FloatRect(
            sf::Vector2f(l.panelX, 402.f),
            sf::Vector2f(l.panelWidth, 26.f));
        // First action row sits just below the nav buttons.
        l.actionRowY = l.navRow.position.y + l.navRow.size.y + 4.f;
        l.actionRowH = 30.f;
        if (cardStackOnly)
            cardBottom = l.actionRowY + l.actionRowH + 12.f;

        // Card bands frame the four card rows (name at +6, captured at
        // +28 inside each 44-px band).
        l.opponentCard = sf::FloatRect(
            sf::Vector2f(l.panelX, l.opponentNameY - 6.f),
            sf::Vector2f(l.panelWidth, 44.f));
        l.localCard = sf::FloatRect(
            sf::Vector2f(l.panelX, l.localNameY - 6.f),
            sf::Vector2f(l.panelWidth, 44.f));
    }

    // Chat bundle: pinned between the action row and the window bottom
    // (online GameScreen; spectators render it with the input disabled).
    if (options.chat) {
        l.chatSeparatorY = l.actionRowY + l.actionRowH + 8.f;
        l.chatLabelY = l.chatSeparatorY + 6.f;

        const float logTop = l.chatSeparatorY + 24.f;
        const float inputY = windowHeight - 20.f - 28.f;

        // 15.4 quick-message chips: 22 px high, 4 px off the input; the
        // log band ends 4 px above the chip row.
        l.chipRow = sf::FloatRect(
            sf::Vector2f(l.panelX, inputY - 26.f),
            sf::Vector2f(l.panelWidth, 22.f));

        l.chatPanel = sf::FloatRect(
            sf::Vector2f(l.panelX, logTop),
            sf::Vector2f(l.panelWidth, (inputY - 30.f) - logTop));
        l.chatInput = sf::FloatRect(
            sf::Vector2f(l.panelX, inputY),
            sf::Vector2f(l.panelWidth, 28.f));
    }

    // Analysis stack: the label pile above a taller move list, an eval
    // text slot under the nav row, and the bottom-edge hint.
    if (options.analysis) {
        l.analysisTitleY = 30.f;
        l.analysisInfoY = 55.f;
        l.analysisPlyY = 80.f;

        l.moveListTop = 130.f;
        l.moveListBottom = 370.f;
        l.moveList = sf::FloatRect(
            sf::Vector2f(l.panelX, l.moveListTop),
            sf::Vector2f(l.panelWidth, l.moveListBottom - l.moveListTop));
        l.navRowA = sf::FloatRect(
            sf::Vector2f(l.panelX, 380.f),
            sf::Vector2f(l.panelWidth, 30.f));

        l.evalTextY = 416.f;
        l.evalTurnY = l.evalTextY + 18.f;
        // 16.4: eval graph strip (win% polyline with class markers) and the
        // PV-arrows toggle under it.
        l.evalGraphY = l.evalTurnY + 18.f;
        l.evalGraphH = 32.f;
        l.pvToggleY = l.evalGraphY + l.evalGraphH + 4.f;
        // 25.3: free-play controls (Undo/Reset/Game line) then the FEN row.
        l.freeButtonsY = l.pvToggleY + 24.f;
        l.fenFieldY = l.freeButtonsY + 24.f;
        // 21.3: two dense rows for PGN import / studies above the hint.
        l.ioFieldY = l.fenFieldY + 25.f;
        l.ioButtonsY = l.ioFieldY + 25.f;
        l.hintY = windowHeight - 28.f;
    }

    // Puzzle stack: header rows and a bottom-anchored column of action
    // buttons; no cards, no move list.
    if (options.puzzle) {
        l.puzzleTitleY = 18.f;
        l.puzzleStreakY = 44.f;
        l.puzzleStatusY = 68.f;
        l.puzzleSolutionY = 96.f;
        l.puzzleDailyY = l.puzzleSolutionY + 22.f;
        l.puzzleThemeY = l.puzzleDailyY + 20.f; // 21.2: theme accuracy line
        l.puzzleBreakdownY = l.puzzleThemeY + 20.f;
        l.puzzleBreakdownStep = 16.f;

        l.buttonInsetX = 14.f;
        l.buttonWidth = 150.f;
        l.buttonHeight = 30.f;
        l.buttonStep = l.buttonHeight + 8.f; // button height + gap
        l.buttonBottomY = windowHeight - 56.f;
    }

    // Report stack (16.3): the same move-list span the analysis stack uses,
    // an accuracy-bar body under the nav row, and the worst-move pile that
    // runs to the bottom-edge hint.
    if (options.report) {
        l.reportTitleY = 30.f;
        l.reportResultY = 55.f;
        l.reportOpeningY = 78.f;
        l.reportPlyY = 100.f;

        l.moveListTop = 124.f;
        l.moveListBottom = 396.f;
        l.moveList = sf::FloatRect(
            sf::Vector2f(l.panelX, l.moveListTop),
            sf::Vector2f(l.panelWidth, l.moveListBottom - l.moveListTop));
        l.navRowA = sf::FloatRect(
            sf::Vector2f(l.panelX, 404.f),
            sf::Vector2f(l.panelWidth, 30.f));

        l.accuracyWhiteY = 446.f;
        l.accuracyBlackY = 464.f;
        l.accuracyLabelW = 56.f;
        l.accuracyBarH = 12.f;
        l.legendY = 488.f;
        l.worstHeaderY = 508.f;
        l.worstTop = 526.f;
        l.worstStep = 18.f;
        l.hintY = windowHeight - 40.f;
    }

    // Daily stack (22.4): the analysis move-list span plus the daily
    // action rows down to the back button.
    if (options.daily) {
        l.dailyTitleY = 30.f;
        l.dailyInsetX = 8.f;
        l.dailyStatusY = 54.f;
        l.dailyPlyY = 78.f;

        l.moveListTop = 126.f;
        l.moveListBottom = 396.f;
        l.moveList = sf::FloatRect(
            sf::Vector2f(l.panelX, l.moveListTop),
            sf::Vector2f(l.panelWidth, l.moveListBottom - l.moveListTop));
        l.navRowA = sf::FloatRect(
            sf::Vector2f(l.panelX, 404.f),
            sf::Vector2f(l.panelWidth, 30.f));

        l.dailyActionY = 444.f;
        l.dailyAction2Y = 482.f;
        l.dailyConfirmY = 522.f;
        l.dailyBackY = 566.f;
    }

    // Lesson stack (21.4): the board's side panel hosts the comment body
    // between the header pile and the two navigation rows + Back button.
    if (options.lesson) {
        l.lessonTitleY = 30.f;
        l.lessonProgressY = 54.f;
        l.lessonDescriptionY = 78.f;
        l.lessonCommentY = 102.f;
        l.lessonCommentBottom = 426.f;
        l.lessonNavY = 440.f;
        l.lessonLessonNavY = 480.f;
        l.lessonBackY = 520.f;
        l.hintY = windowHeight - 40.f;
    }

    l.panelCard = sf::FloatRect(
        sf::Vector2f(l.panelX - 8.f, cardTop),
        sf::Vector2f(windowWidth - l.panelX + 4.f, cardBottom - cardTop));

    return l;
}

} // namespace chess::client::layout
