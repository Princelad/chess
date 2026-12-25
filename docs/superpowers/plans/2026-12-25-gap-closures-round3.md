# Gap closures round 3: FRC self-castle, moderation game context, timed bans

Gaps from `TODO.md` → Implementation gap audit (remaining skipped list):

1. **12.1 FRC click-self castle** — a king already on its castling destination
   (g/c-file in Chess960) cannot castle by being clicked itself.
2. **23.5 Report game context** — reports always store `game_id = 0` even when
   sent from the just-finished game's screen.
3. **23.5 Timed bans** — the admin CLI only writes permanent bans even though
   `ModerationStore` supports `until`.

Workflow: one branch + commit per task, merge `--no-ff` into `master`, a final
docs branch to update `TODO.md`, and push `master`.

## Task 1 — FRC click-self castle (branch `phase-12.1-frc-self-castle`)

**Files:**
- `client/src/board_interaction.h`
- `client/src/premove.h`
- `client/src/screens/game_screen.cpp`
- `client/src/screens/local_game_screen.cpp`
- `client/src/screens/puzzle_screen.cpp`
- `client/src/screens/daily_screen.cpp`
- `tests/client/board_interaction_test.cpp`
- `tests/client/premove_test.cpp`

**Change:**
- Add pure `selfCastleMove(board, from)` in `board_interaction.h`: return the
  legal castle move with `from == to == from`, else nullopt.
- In the same-square click/keyboard commit branches of GameScreen,
  LocalGameScreen, PuzzleScreen and DailyGameScreen, commit the self-castle
  when `selfCastleMove` finds it instead of deselecting.
- Allow `Premove` with `from == to` and `resolvePremove` to match it; GameScreen
  queues a self-castle premove on the same-square click while it is not our turn
  by checking `selfCastleMove` on a copy of the board with our side to move.

**Test:**
- `BoardInteraction.SelfCastleMoveFindsKingOnGFile` (FEN
  `8/8/8/8/8/8/8/6KR w K - 0 1`) and a standard-start king yields nullopt.
- `PremoveTest.SelfCastlePremoveResolvesFromEqualSquare`; existing
  `SameSquareDiesImmediately` stays green.

**Verify:** `ctest --test-dir build -R "BoardInteraction|Premove" --output-on-failure`.

## Task 2 — Reports link to the finished game (branch `phase-23.5-report-game`)

**Files:**
- `server/src/match.h`
- `server/src/server.cpp`
- `tests/e2e/moderation_test.cpp`

**Change:**
- Store `archiveGameId_` on `Match` (`setArchiveGameId` / `archiveGameId`),
  change `GameOverCallback` to take `Match&`, and have `onGameOver` stamp the
  inserted archive row id.
- `ReportPlayerMsg` records `client.match ? client.match->archiveGameId() : 0`
  instead of a hardcoded zero.

**Test:** `ModerationE2eTest.ReportLinksFinishedGameToArchive` — play one move,
resign, report the opponent from the game-over state, then assert the stored
report's `gameId` matches the archived game row (non-zero).

**Verify:** `ctest --test-dir build -R "Moderation" --output-on-failure`.

## Task 3 — Timed ban CLI (branch `phase-23.5-timed-ban`)

**Files:**
- `server/src/main.cpp`

**Change:**
- Add `--ban-days <N>` (1..3650) alongside `--ban <name>`; without it the ban
  stays permanent (`until = 0`), with it `until = nowSeconds() + N * 86400`.
- Reject `--ban-days` without `--ban` and update the usage text.

**Test:** existing `ModerationStore.TimedBanExpires` already pins the store
semantics; CLI parse is a thin flag. Verify by running `--ban-days 0` exits
with an error and `--ban Alice --ban-days 7` marks the row with a bounded
`until`.

**Verify:** build `chess-server`, run the focused moderation DB/e2e tests.

## Task 4 — TODO + merge/push (branch `docs/todo-gap-closures-round3`)

**Files:** `TODO.md`, `docs/superpowers/plans/2026-12-25-gap-closures-round3.md`

- Record the 2026-12-25 round-3 pass; move 12.1 self-castle out of the skipped
  and partial lists; update 23.5's partial note (reports from game over now
  carry the archived game id; `--ban-days` supplies timed bans; fixed report
  reason, no manual game selector, proxy heuristic and report-driven wizard
  remain listed).
- Keep all remaining skipped/deferred items in the consolidated list.

**Verify:** full `ctest --test-dir build`; merge each branch with `--no-ff`;
push `master`.
