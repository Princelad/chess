# Free play + Board Editing Implementation Plan

**Goal:** Add scratch play, undo/reset, FEN load/paste and return-to-game-line to `AnalysisScreen`, keeping annotations and explorer working on scratch positions.

**Architecture:** Pure header `board_edit.h` holds the FEN parser and the validated scratch `Line`. `AnalysisScreen` replaces its explorer-only scratch board with one `Line`, wires board click/drag + promotion picker, adds Undo/Reset/Game line and FEN Load/Paste controls on new composer rows, keys scratch annotations through the existing notes hashing, and lets the explorer follow `shownBoard()`.

**Tech Stack:** C++17, SFML 3.1, GoogleTest.

**Spec:** `docs/superpowers/specs/2027-01-01-free-play-board-editing-design.md`

## Global Constraints

- Scratch moves validate via `generateLegalMoves`; promotion honors `general.auto_queen` and allows picking Q/R/B/N.
- New labels/statuses ASCII English keys in `ui::strings` (en+es).
- Paint from `theme.h` tokens; headless tests only; no version bump (25.3 ships later in 26.3).

## Review Focus

- Starting free play from any navigator ply resets to that shown position; Game line returns to the navigator position without altering the loaded game/sans/notes.
- Navigator step or Esc clears the scratch line; `loadGame` clears scratch, picker and selection.
- Explorer rows query the shown scratch position; annotations persisted per scratch position identity.

---

### Task 1: Pure board-edit helpers

**Files:**
- Create: `client/src/board_edit.h`
- Create: `tests/client/board_edit_test.cpp`, register in `tests/CMakeLists.txt`

- [ ] **Step 1: Write failing tests** for FEN trim/parse/variant/invalid; Line start/play/SAN/legal rejection/undo/reset/clear/promotion.
- [ ] **Step 2: Implement `board_edit.h`**.
- [ ] **Step 3: Run focused test** `ctest --test-dir build -R BoardEdit --output-on-failure`.

### Task 2: Composer rows + pins

**Files:**
- Modify: `client/src/screens/board_layout.h`, `client/src/screens/board_layout.cpp`
- Modify: `tests/client/board_layout_test.cpp`

- [ ] **Step 1:** Add `freeButtonsY` and `fenFieldY`, compact analysis rows, update pins/add new pins.
- [ ] **Step 2:** Run `ctest -R BoardLayout`.

### Task 3: AnalysisScreen free play wiring

**Files:**
- Modify: `client/src/screens/analysis_screen.h`, `client/src/screens/analysis_screen.cpp`, `client/src/ui/strings.cpp`

- [ ] **Step 1:** Strings for Undo/Reset/Game line/FEN placeholder/Load/Paste/statuses/scratch label.
- [ ] **Step 2:** Replace `exploreBoard_` with `boardedit::Line`; wire board input, promotion picker, drag; Undo/Reset/Game line; FEN Load/Paste.
- [ ] **Step 3:** Scratch annotations keyed by root FEN+SAN chain; explorer tracks shown board; eval overlays hide while scratch active.
- [ ] **Step 4:** Layout/draw/update/input for new widgets + picker; clear scratch on loadGame/nav/Esc.

### Task 4: Verification + docs

- [ ] Full build + `ctest`, token audit, update `TODO.md`/`AGENTS.md`, commit, merge `master`, push.
