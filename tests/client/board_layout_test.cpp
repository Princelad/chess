#include "screens/board_layout.h"
#include "boardview.h"
#include "app.h"

#include <gtest/gtest.h>

#include <chess/types.h>

using namespace chess;
using namespace chess::client;
using namespace chess::client::layout;

namespace {

// Shared window shape (the app's fixed window); the expected values below
// are the pre-15.1 hand-drawn geometry, pinned so the consolidation stays
// pixel-identical.
constexpr float WinW = static_cast<float>(App::WindowWidth);
constexpr float WinH = static_cast<float>(App::WindowHeight);

struct BoardFixture {
    BoardFixture()
        : board(WinW, WinH, Color::White)
    {
    }
    BoardView board;
};

} // namespace

TEST(BoardLayout, PanelBandIsTheSingleWidthDefinition)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board, {});

    // White-oriented board: margin 20, board fills the height (960x640).
    EXPECT_FLOAT_EQ(f.board.panelX(), 640.f);
    EXPECT_FLOAT_EQ(l.panelX, 640.f);
    EXPECT_FLOAT_EQ(l.panelWidth, WinW - l.panelX - 8.f); // 312
    EXPECT_FLOAT_EQ(l.panelWidth, 312.f);
    // Full-bleed band (puzzle renderer): no right margin.
    EXPECT_FLOAT_EQ(l.panelEdgeWidth, 320.f);

    // The board rect rides along.
    EXPECT_FLOAT_EQ(l.squareSize, 75.f);
    EXPECT_FLOAT_EQ(l.boardSize, 600.f);
    EXPECT_FLOAT_EQ(l.boardOrigin.x, 20.f);
}

TEST(BoardLayout, CardStackMatchesTheFormerHudTable)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board, {true});

    EXPECT_FLOAT_EQ(l.opponentNameY, 20.f);
    EXPECT_FLOAT_EQ(l.opponentCapturedY, 42.f);
    EXPECT_FLOAT_EQ(l.localNameY, 66.f);
    EXPECT_FLOAT_EQ(l.localCapturedY, 88.f);
    EXPECT_FLOAT_EQ(l.statusY, 112.f);
    EXPECT_FLOAT_EQ(l.separatorY, 134.f);
    EXPECT_FLOAT_EQ(l.moveHeaderY, 144.f);

    EXPECT_FLOAT_EQ(l.moveList.position.x, 640.f);
    EXPECT_FLOAT_EQ(l.moveList.position.y, 162.f);
    EXPECT_FLOAT_EQ(l.moveList.size.x, 312.f);
    EXPECT_FLOAT_EQ(l.moveList.size.y, 236.f); // 398 - 162

    EXPECT_FLOAT_EQ(l.navRow.position.y, 402.f);
    EXPECT_FLOAT_EQ(l.navRow.size.y, 26.f);

    // Former Hud::contentBottom: nav row bottom + 4.
    EXPECT_FLOAT_EQ(l.actionRowY, 432.f);
    EXPECT_FLOAT_EQ(l.actionRowH, 30.f);

    // 15.2 card bands: full-width rows framing name (at +6) and captured
    // (+28) without shifting either — 44 px tall each seat.
    EXPECT_FLOAT_EQ(l.opponentCard.position.x, 640.f);
    EXPECT_FLOAT_EQ(l.opponentCard.position.y, 14.f);  // 20 - 6
    EXPECT_FLOAT_EQ(l.opponentCard.size.x, 312.f);
    EXPECT_FLOAT_EQ(l.opponentCard.size.y, 44.f);
    EXPECT_FLOAT_EQ(l.localCard.position.x, 640.f);
    EXPECT_FLOAT_EQ(l.localCard.position.y, 60.f);     // 66 - 6
    EXPECT_FLOAT_EQ(l.localCard.size.x, 312.f);
    EXPECT_FLOAT_EQ(l.localCard.size.y, 44.f);
}

TEST(BoardLayout, ActionRowPlacesEqualPitchButtons)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board, {true});

    // GameScreen trio: 96-wide buttons on a 6px gap (former 0/102/204 pitch).
    auto b0 = l.actionRect(0, 96.f);
    auto b1 = l.actionRect(1, 96.f);
    auto b2 = l.actionRect(2, 96.f);
    EXPECT_FLOAT_EQ(b0.position.x, 640.f);
    EXPECT_FLOAT_EQ(b0.position.y, 432.f);
    EXPECT_FLOAT_EQ(b0.size.x, 96.f);
    EXPECT_FLOAT_EQ(b0.size.y, 30.f);
    EXPECT_FLOAT_EQ(b1.position.x, 742.f);
    EXPECT_FLOAT_EQ(b2.position.x, 844.f);

    // Accept/decline pair: 90-wide, 8px gap (former 0/98 pitch).
    EXPECT_FLOAT_EQ(l.actionRect(0, 90.f, 8.f).position.x, 640.f);
    EXPECT_FLOAT_EQ(l.actionRect(1, 90.f, 8.f).position.x, 738.f);

    // Local game duo: 140-wide, 8px gap (former pitch 148).
    EXPECT_FLOAT_EQ(l.actionRect(1, 140.f, 8.f).position.x, 788.f);
}

TEST(BoardLayout, ChatBundlePinsInputToTheWindowBottom)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board, {true, false, true});

    EXPECT_FLOAT_EQ(l.chatSeparatorY, 470.f); // 432 + 30 + 8
    EXPECT_FLOAT_EQ(l.chatLabelY, 476.f);

    // 15.4: the chip row eats into the former log band — log ends 4 px
    // above the 22-px chip row; the chips end 4 px above the input.
    EXPECT_FLOAT_EQ(l.chatPanel.position.y, 494.f);
    EXPECT_FLOAT_EQ(l.chatPanel.size.x, 312.f);
    EXPECT_FLOAT_EQ(l.chatPanel.position.y + l.chatPanel.size.y, 562.f);
    EXPECT_FLOAT_EQ(l.chipRow.position.y, 566.f);
    EXPECT_FLOAT_EQ(l.chipRow.size.y, 22.f);
    EXPECT_FLOAT_EQ(l.chipRow.position.y + l.chipRow.size.y,
                    l.chatInput.position.y - 4.f);
    EXPECT_FLOAT_EQ(l.chatInput.position.y, WinH - 20.f - 28.f); // 592
    EXPECT_FLOAT_EQ(l.chatInput.size.x, 312.f);
    EXPECT_FLOAT_EQ(l.chatInput.size.y, 28.f);
}

TEST(BoardLayout, NonChatCardStackLeavesBundleZeroed)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board, {true});
    EXPECT_FLOAT_EQ(l.chatSeparatorY, 0.f);
    EXPECT_FLOAT_EQ(l.chatPanel.size.x, 0.f);
    EXPECT_FLOAT_EQ(l.chatInput.size.y, 0.f);
}

TEST(BoardLayout, AnalysisStackShiftsTheTableAndAddsEvalSlot)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board, {false, true});

    EXPECT_FLOAT_EQ(l.analysisTitleY, 30.f);
    EXPECT_FLOAT_EQ(l.analysisInfoY, 55.f);
    EXPECT_FLOAT_EQ(l.analysisPlyY, 80.f);

    EXPECT_FLOAT_EQ(l.moveList.position.y, 130.f);
    EXPECT_FLOAT_EQ(l.moveList.size.y, 240.f); // 370 - 130
    EXPECT_FLOAT_EQ(l.navRowA.position.y, 380.f);
    EXPECT_FLOAT_EQ(l.navRowA.size.y, 30.f); // taller than the Hud's 26

    EXPECT_FLOAT_EQ(l.evalTextY, 416.f);
    EXPECT_FLOAT_EQ(l.evalTurnY, 434.f);
    // 16.4: the eval graph strip and PV toggle slot between the eval text
    // and the free-play rows.
    EXPECT_FLOAT_EQ(l.evalGraphY, 452.f);
    EXPECT_FLOAT_EQ(l.evalGraphH, 32.f);
    EXPECT_FLOAT_EQ(l.pvToggleY, 488.f);
    // 25.3: free-play button row then FEN input row, then the 21.3 PGN/study
    // field and button trio above the bottom-edge hint.
    EXPECT_FLOAT_EQ(l.freeButtonsY, 512.f);
    EXPECT_FLOAT_EQ(l.fenFieldY, 536.f);
    EXPECT_FLOAT_EQ(l.ioFieldY, 561.f);
    EXPECT_FLOAT_EQ(l.ioButtonsY, 586.f);
    EXPECT_FLOAT_EQ(l.hintY, WinH - 28.f); // 612
}

TEST(BoardLayout, PuzzleStackBottomAnchorsTheActionColumn)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board,
                                       {false, false, false, true});

    EXPECT_FLOAT_EQ(l.puzzleTitleY, 18.f);
    EXPECT_FLOAT_EQ(l.puzzleStreakY, 44.f);
    EXPECT_FLOAT_EQ(l.puzzleStatusY, 68.f);
    EXPECT_FLOAT_EQ(l.puzzleSolutionY, 96.f);
    // 17.2: the daily stats line rides right under the solution line.
    EXPECT_FLOAT_EQ(l.puzzleDailyY, 118.f);
    // 21.2: the theme accuracy line sits below the stats line, followed
    // by the all-themes breakdown list.
    EXPECT_FLOAT_EQ(l.puzzleThemeY, 138.f);
    EXPECT_FLOAT_EQ(l.puzzleBreakdownY, 158.f);
    EXPECT_FLOAT_EQ(l.puzzleBreakdownStep, 16.f);

    EXPECT_FLOAT_EQ(l.buttonInsetX, 14.f);
    EXPECT_FLOAT_EQ(l.buttonWidth, 150.f);
    EXPECT_FLOAT_EQ(l.buttonHeight, 30.f);
    EXPECT_FLOAT_EQ(l.buttonStep, 38.f);
    EXPECT_FLOAT_EQ(l.buttonBottomY, WinH - 56.f); // 584

    // Four rows counted from the bottom: Menu / Next / Solution / Hint.
    EXPECT_FLOAT_EQ(l.buttonY(0), 584.f);
    EXPECT_FLOAT_EQ(l.buttonY(1), 546.f);
    EXPECT_FLOAT_EQ(l.buttonY(2), 508.f);
    EXPECT_FLOAT_EQ(l.buttonY(3), 470.f);
}

TEST(BoardLayout, ReportStackPinsTheAccuracyBodyRows)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board,
                                       {false, false, false, false, true});

    // Header pile over an analysis-sized move list.
    EXPECT_FLOAT_EQ(l.reportTitleY, 30.f);
    EXPECT_FLOAT_EQ(l.reportResultY, 55.f);
    EXPECT_FLOAT_EQ(l.reportOpeningY, 78.f);
    EXPECT_FLOAT_EQ(l.reportPlyY, 100.f);

    EXPECT_FLOAT_EQ(l.moveList.position.y, 124.f);
    EXPECT_FLOAT_EQ(l.moveList.size.y, 272.f); // 396 - 124
    EXPECT_FLOAT_EQ(l.navRowA.position.y, 404.f);
    EXPECT_FLOAT_EQ(l.navRowA.size.y, 30.f);

    // Accuracy bars: a 56 px label column, a 12 px track per seat.
    EXPECT_FLOAT_EQ(l.accuracyWhiteY, 446.f);
    EXPECT_FLOAT_EQ(l.accuracyBlackY, 464.f);
    EXPECT_FLOAT_EQ(l.accuracyLabelW, 56.f);
    EXPECT_FLOAT_EQ(l.accuracyBarH, 12.f);

    // Legend, worst-move header, and worst rows running to the hint.
    EXPECT_FLOAT_EQ(l.legendY, 488.f);
    EXPECT_FLOAT_EQ(l.worstHeaderY, 508.f);
    EXPECT_FLOAT_EQ(l.worstTop, 526.f);
    EXPECT_FLOAT_EQ(l.worstStep, 18.f);
    EXPECT_FLOAT_EQ(l.hintY, WinH - 40.f); // 600

    // Non-report rows stay zeroed (defaults; legacy pin).
    BoardLayout plain = composeBoardLayout(WinW, WinH, f.board, {});
    EXPECT_FLOAT_EQ(plain.legendY, 0.f);
    EXPECT_FLOAT_EQ(plain.worstTop, 0.f);
}

TEST(BoardLayout, ReportStackReDerivesOnOtherWindowShapes)
{
    // The worst-row pile anchors its end to the bottom-edge hint — the one
    // window-derived row; the fixed table above stays put.
    BoardView board(1280.f, 800.f, Color::White);
    BoardLayout l = composeBoardLayout(1280.f, 800.f, board,
                                       {false, false, false, false, true});

    EXPECT_FLOAT_EQ(l.legendY, 488.f);
    EXPECT_FLOAT_EQ(l.worstHeaderY, 508.f);
    EXPECT_FLOAT_EQ(l.worstTop, 526.f);
    EXPECT_FLOAT_EQ(l.worstStep, 18.f);
    EXPECT_FLOAT_EQ(l.hintY, 800.f - 40.f);
}

TEST(BoardLayout, DailyStackPinsMoveListActionsAndConfirmRow)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(WinW, WinH, f.board,
                                       {false, false, false, false, false, true});

    EXPECT_FLOAT_EQ(l.dailyTitleY, 30.f);
    EXPECT_FLOAT_EQ(l.dailyStatusY, 54.f);
    EXPECT_FLOAT_EQ(l.dailyPlyY, 78.f);
    EXPECT_FLOAT_EQ(l.moveList.position.x, l.panelX);
    EXPECT_FLOAT_EQ(l.moveList.position.y, 126.f);
    EXPECT_FLOAT_EQ(l.moveList.size.x, l.panelWidth);
    EXPECT_FLOAT_EQ(l.moveList.size.y, 270.f); // 396 - 126
    EXPECT_FLOAT_EQ(l.navRowA.position.y, 404.f);
    EXPECT_FLOAT_EQ(l.navRowA.size.y, 30.f);
    EXPECT_FLOAT_EQ(l.dailyActionY, 444.f);
    EXPECT_FLOAT_EQ(l.dailyAction2Y, 482.f);
    EXPECT_FLOAT_EQ(l.dailyConfirmY, 522.f);
    EXPECT_FLOAT_EQ(l.dailyBackY, 566.f);
    EXPECT_LT(l.dailyBackY + 30.f, l.boardSize + 20.f);
}

TEST(BoardLayout, LessonStackPinsHeaderCommentAndNavRows)
{
    BoardFixture f;
    BoardLayout l = composeBoardLayout(
        WinW, WinH, f.board,
        {false, false, false, false, false, false, true});

    EXPECT_FLOAT_EQ(l.lessonTitleY, 30.f);
    EXPECT_FLOAT_EQ(l.lessonProgressY, 54.f);
    EXPECT_FLOAT_EQ(l.lessonDescriptionY, 78.f);
    EXPECT_FLOAT_EQ(l.lessonCommentY, 102.f);
    EXPECT_FLOAT_EQ(l.lessonCommentBottom, 426.f);
    EXPECT_FLOAT_EQ(l.lessonNavY, 440.f);
    EXPECT_FLOAT_EQ(l.lessonLessonNavY, 480.f);
    EXPECT_FLOAT_EQ(l.lessonBackY, 520.f);
    EXPECT_FLOAT_EQ(l.hintY, WinH - 40.f);

    // Non-lesson rows stay zeroed.
    BoardLayout plain = composeBoardLayout(WinW, WinH, f.board, {});
    EXPECT_FLOAT_EQ(plain.lessonTitleY, 0.f);
    EXPECT_FLOAT_EQ(plain.lessonBackY, 0.f);
}

TEST(BoardLayout, ComposeFormulaHoldsForOtherWindowShapes)
{
    // The existing clock/perft discipline: formulas, not magic screen
    // constants. A different window must re-derive every band.
    BoardView board(1280.f, 800.f, Color::White);
    BoardLayout l = composeBoardLayout(1280.f, 800.f, board, {true, false, true});

    const float boardSize = 800.f - 2.f * 20.f; // height-limited
    const float panelX = 20.f + boardSize + 20.f;
    EXPECT_FLOAT_EQ(l.panelX, panelX);
    EXPECT_FLOAT_EQ(l.panelWidth, 1280.f - panelX - 8.f);
    EXPECT_FLOAT_EQ(l.actionRowY, 432.f); // vertical table is window-independent
    EXPECT_FLOAT_EQ(l.chatInput.position.y, 800.f - 48.f);
}

TEST(BoardLayout, PanelGrowsOnWideCanvas)
{
    // Adaptive canvas: logical height stays 640 and the board stays at the
    // base 960 geometry, so only the right panel absorbs extra width.
    BoardFixture f;
    const float wideW = 1117.2147f;
    BoardLayout l = composeBoardLayout(wideW, WinH, f.board, {true, false, true});

    EXPECT_FLOAT_EQ(l.panelX, 640.f);
    EXPECT_FLOAT_EQ(l.panelWidth, wideW - 648.f);
    EXPECT_FLOAT_EQ(l.panelEdgeWidth, wideW - 640.f);
    EXPECT_FLOAT_EQ(l.moveList.size.x, wideW - 648.f);
    EXPECT_FLOAT_EQ(l.chatPanel.size.x, wideW - 648.f);
    EXPECT_FLOAT_EQ(l.chipRow.size.x, wideW - 648.f);
    EXPECT_FLOAT_EQ(l.chatInput.size.x, wideW - 648.f);

    const auto b0 = l.actionRect(0, 96.f);
    const auto b1 = l.actionRect(1, 96.f);
    EXPECT_FLOAT_EQ(b0.position.x, 640.f);
    EXPECT_FLOAT_EQ(b1.position.x - (b0.position.x + b0.size.x), 6.f);

    // Vertical rows are still the 960 table.
    BoardLayout base = composeBoardLayout(WinW, WinH, f.board, {true, false, true});
    EXPECT_FLOAT_EQ(l.opponentNameY, base.opponentNameY);
    EXPECT_FLOAT_EQ(l.moveHeaderY, base.moveHeaderY);
    EXPECT_FLOAT_EQ(l.actionRowY, base.actionRowY);
    EXPECT_FLOAT_EQ(l.chatSeparatorY, base.chatSeparatorY);
    EXPECT_FLOAT_EQ(l.chatInput.position.y, base.chatInput.position.y);
    EXPECT_FLOAT_EQ(l.chatInput.size.y, base.chatInput.size.y);
}

TEST(BoardLayout, PanelCardWrapsTheRightStack)
{
    BoardFixture f;

    // Online card stack + chat runs the full logical height.
    BoardLayout chat = composeBoardLayout(WinW, WinH, f.board,
                                          {true, false, true});
    EXPECT_FLOAT_EQ(chat.panelCard.position.x, 632.f);
    EXPECT_FLOAT_EQ(chat.panelCard.position.y, 8.f);
    EXPECT_FLOAT_EQ(chat.panelCard.size.x, WinW - 636.f);
    EXPECT_FLOAT_EQ(chat.panelCard.size.y, WinH - 16.f);
    // Content columns stay inside the card with padding.
    EXPECT_LE(chat.panelCard.position.x, chat.panelX);
    EXPECT_GE(chat.panelCard.position.x + chat.panelCard.size.x,
              chat.panelX + chat.panelWidth);
    EXPECT_GE(chat.panelCard.position.x + chat.panelCard.size.x,
              WinW - 4.f);

    // A chat-less card stack (local play) stops under its action row.
    BoardLayout local = composeBoardLayout(WinW, WinH, f.board,
                                           {true, false, false});
    EXPECT_FLOAT_EQ(local.panelCard.position.y, 8.f);
    EXPECT_FLOAT_EQ(local.panelCard.position.y + local.panelCard.size.y,
                    local.actionRowY + local.actionRowH + 12.f);

    // Puzzle/report/daily/lesson stacks get the same full-height card and
    // it follows the adaptive canvas width.
    const float wideW = 1117.2147f;
    BoardLayout puzzle = composeBoardLayout(wideW, WinH, f.board,
                                            {false, false, false, true});
    EXPECT_FLOAT_EQ(puzzle.panelCard.position.x, 632.f);
    EXPECT_FLOAT_EQ(puzzle.panelCard.position.y, 8.f);
    EXPECT_FLOAT_EQ(puzzle.panelCard.size.y, WinH - 16.f);
    EXPECT_FLOAT_EQ(puzzle.panelCard.position.x + puzzle.panelCard.size.x,
                    wideW - 4.f);
}
