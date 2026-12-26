# Gap closures round 6: drag-to-drop pockets

Remaining item from `TODO.md` -> Implementation gap audit skipped/deferred list
that is feasible in this workspace:

1. **20.3 Drag-to-drop pockets** — Crazyhouse drops shipped click-to-drop only;
   pressing a pocket piece and dragging it onto the board now drops it directly.
   The click-select path stays intact for accessibility/click play, and pocket
   premoves remain unsupported.

Reviewed and deliberately left deferred (recorded in `TODO.md`):

- **21.2 Server-side puzzle rating storage** — needs an authenticated puzzle
  entry point plus schema/protocol work; puzzle play stays offline/client-local.
- **22.2 Weekend/holiday pauses** — no pause policy/configuration is defined;
  the phase task explicitly scopes daily deadlines to plain wall-clock days.
- **23.1 / 23.2 Windows/macOS runtime verification** — no local Windows or macOS
  runner/toolchain available (CI is the proof; first Actions run pending).
- **23.4 Spanish layout verification** — headless suite cannot render/measure
  every screen's localized layout.
- **22.4 Screen-level daily tests** — the suite has no screen harness (`App`
  owns a `RenderWindow`); pure helpers stay covered.
- **21.3 File-drop PGN import** — SFML 3.1 has no `FileDropped` event.
- **13.2 Docker image build** — no docker daemon available locally.
- **5.3 `OPPONENT_JOINED` / `OPPONENT_LEFT`** — legacy serializable messages are
  superseded by `WelcomeMsg`/`GameOverMsg`; protocol v2 tags stay append-only.
- **15.x input-parity tests** — App navigation and `GameScreen` drag/promo glue
  need a screen harness, not available headlessly.

Workflow: branch + commit per task, merge `--no-ff` into `master`, final docs
branch updates `TODO.md`, and push `master`.

## Task 1 — Drag-to-drop pockets (branch `phase-20.3-pocket-drag`)

**Files:**
- `client/src/board_interaction.h`, `client/src/board_interaction.cpp`
- `client/src/screens/game_screen.h`, `client/src/screens/game_screen.cpp`
- `tests/client/board_interaction_test.cpp`

**Change:**
- Add pure `findDropMove(board, type, file, rank)` matching a legal drop move
  for the selected pocket piece at the target square.
- In `GameScreen`, pressing an own pocket slot now also arms `DragTracker` via
  a dedicated `dragPocket_` state; moving past the threshold changes selection
  to the dragged piece and draws it at the cursor through `drawDraggedPiece`.
  Releasing on a board square sends the drop via `trySendMove` (with
  `findDropMove`); releasing off-board cancels. Click-without-drag keeps the
  old toggle-select behavior. Reset `dragPocket_` on every rebuild/clear path.
- Keep pocket premoves unsupported.

**Test:** `FindDropMove.ResolvesLegalDropAndRefusesBadSquares` covers legal
drop resolution, pawn-rank refusal, occupied-square refusal, and empty-pocket
refusal; existing `DragTracker` and Crazyhouse test suites stay green.

**Verify:** `cmake --build build --target chess-tests chessclient`;
focused tests `FindDropMove|DragTracker|Pocket|Crazyhouse`; full serial
`ctest --test-dir build`.
