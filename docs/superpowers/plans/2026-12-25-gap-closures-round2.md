# Gap closures round 2: spectator variant label, all-themes puzzle dashboard, bot-session queue

Gaps from `TODO.md` → Implementation gap audit (remaining skipped list):

1. **20.4 Spectator HUD variant label** — a watched non-standard game did not show its variant.
2. **21.2 All-themes puzzle accuracy dashboard** — only the active theme's percentage was shown.
3. **8.3 Bot-session queueing** — the four-bot cap existed, but no queue retry and no `--max-bots` CLI flag.

Workflow: one branch + commit per task, merge `--no-ff` into `master`, a final docs branch to update `TODO.md`, and push `master`.

## Task 1 — Spectator HUD variant label (branch `phase-20.4-spectator-variant`)

**Files:**
- `client/src/screens/hud.h`
- `client/src/screens/hud.cpp`
- `client/src/screens/game_screen.cpp`

**Change:**
- Add `Hud::setVariantLabel(std::string)` and a `variantLabel_` label beside the "Moves" header.
- In `GameScreen::applySpectateState`, stamp `tr(variantDisplayName(variant_))` for non-standard variants (empty for standard), so TV "Next game" swaps or clears it.
- The label draws only when it fits before a right-aligned opening name.

**Test:** Existing `Strings` source-key/catalog tests pass (`variantDisplayName` labels already translated); the HUD draw path is headless-untested (no `RenderWindow` in tests).

**Verify:** `ctest --test-dir build -R "Strings" --output-on-failure`.

## Task 2 — All-themes puzzle dashboard (branch `phase-21.2-all-themes-dashboard`)

**Files:**
- `client/src/puzzle_tactics.h`
- `client/src/screens/board_layout.h`
- `client/src/screens/board_layout.cpp`
- `client/src/screens/puzzle_screen.cpp`
- `tests/client/puzzle_tactics_test.cpp`
- `tests/client/board_layout_test.cpp`

**Change:**
- Add pure `tactics::ThemeProgress` + `tactics::themeProgress(themes, getInt)` reading `puzzle.theme.<tag>.solved` / `.attempts`.
- Add composer rows `puzzleBreakdownY` / `puzzleBreakdownStep` under the rating line.
- Draw the per-theme list in `PuzzleScreen::draw`, stopping at the action column; themes with no attempts show "no attempts yet".

**Test:**
- `PuzzleTactics.ThemeProgressReadsPerThemeConfigKeys` (key mapping, percentage rounding, missing attempts).
- `PuzzleTactics.ThemeProgressHandlesEmptySet`.
- Pinned composer rows in `BoardLayout.PuzzleStackBottomAnchorsTheActionColumn`.

**Verify:** `ctest --test-dir build -R "PuzzleTactics|PuzzleThemes|BoardLayout|Strings" --output-on-failure`.

## Task 3 — Bot-session queueing (branch `phase-8.3-bot-queue`)

**Files:**
- `server/src/server.cpp`
- `server/src/main.cpp`
- `tests/e2e/bot_queue_test.cpp`
- `tests/CMakeLists.txt`

**Change:**
- Remove the join-only `botSpawnQueue`; a solo waiter at the cap simply stays in `Matchmaker`'s waiting queue.
- Add a per-pass bot fill before the selector wait: while `botCount < config.maxBots`, spawn a bot (persona round-robin preserved) for the oldest waiting non-bot with standard/Chess960 terms, pair it and start the engine session. A bot-slot free occurs when the boot sweeper reaps a finished bot after retention, so the queue drains without a new socket event.
- Add `--max-bots <N>` to the server CLI/usage (minimum 1, default 4).

**Test:** `BotQueueE2eTest.WaiterGetsBotWhenSessionSlotFrees` — with `maxBots = 1` the first solo human pairs with a bot, the second waits, and gets a fresh bot after the first resigns and the bot client is reaped.

**Verify:** build `chess-server`, run the focused e2e/unit tests, and `--max-bots 0` exits with an error.

## Task 4 — TODO + merge/push (branch `docs/todo-gap-closures-round2`)

**Files:** `TODO.md`

- Record the 2026-12-25 gap-closure pass and move 20.4, the all-themes 21.2 dashboard, and 8.3 queueing out of the skipped/partial lists (21.2 server-side puzzle rating storage stays listed).
- Keep all remaining skipped/deferred items in the consolidated list (12.4, 20.3, 21.2 server-side ratings, 21.3, 21.4, 22.2, 12.1, 5.3, 13.2, 15.x, 23.x verification/i18n limits, screen-level daily tests).

**Verify:** full `ctest --test-dir build`; merge each branch with `--no-ff`; push `master`.
