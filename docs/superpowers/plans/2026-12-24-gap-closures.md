# Gap closures: challenge variants, daily deadline tick, daily badge refresh

Gaps from `TODO.md` → Implementation gap audit:

1. **18.1 Challenge variant coverage** — `ChallengeScreen` only cycles Standard/Chess960 while the server accepts every variant tag.
2. **22.4 Daily list live deadline ticking** — `DailyScreen` samples `nowSeconds()` only when rebuilding row buttons; deadline labels should tick while the screen is open.
3. **22.4 Daily badge refresh after an in-screen move** — `ProfileMsg.dailyYourMove` refreshes only at login/resume/rated finish, not after daily actions.

Workflow: one branch + commit per task, merge `--no-ff` into `master`, and a final docs branch to update `TODO.md`; push `master`.

## Task 1 — Challenge variant coverage (branch `phase-18.1-challenge-variants`)

**Files:**
- `client/src/screens/challenge_screen.cpp`
- `tests/e2e/challenge_test.cpp`

**Change:**
- Replace the `const char*` variant preset array with `std::array<chess::Variant, 6>` (Standard, Chess960, KingOfTheHill, ThreeCheck, Antichess, Crazyhouse), matching `ConnectScreen`/`DailyScreen`.
- Constructor matches the incoming tag against `variantTag` of each preset and normalizes `variant_` to the matched canonical tag (unknown/empty → Standard).
- `cycleVariant` stores `variantTag(VariantPresets[variantIndex_])`.
- `updateLabels` renders `tr(variantDisplayName(...))` (no raw `chess960` tag in the button).

**Test:**
- Add an e2e test in `tests/e2e/challenge_test.cpp` creating a Crazyhouse challenge, accepting it, and asserting both `WelcomeMsg.variant` values equal `"crazyhouse"`.

**Verify:** `cmake --build build --target chess-tests` and `ctest --test-dir build -R "ChallengeE2eTest|Strings" --output-on-failure`.

## Task 2 — Daily list live deadline tick (branch `phase-22.4-daily-deadline-tick`)

**Files:**
- `client/src/screens/daily_screen.h`
- `client/src/screens/daily_screen.cpp`

**Change:**
- Add `std::int64_t lastTickSec_ = 0;` to `DailyScreen`.
- Record `lastTickSec_ = now` in `rebuildRows()`.
- Add a private `refreshRowLabels(std::int64_t now)` that relabels existing `rowButtons_` from `rows_[topRow_ + i]` with `safeTruncate(dailygames::rowLabel(row, now), 70)`.
- Call it from `update()` once per wall-clock second when `phase_ == Phase::List` and rows are visible, without rebuilding buttons.

**Test:** Existing `daily_games_test.cpp` covers `rowLabel`/`deadlineIn` formatting; the screen timer is headless-untested (no `RenderWindow` in tests).

**Verify:** build + `ctest --test-dir build -R "DailyGames" --output-on-failure`.

## Task 3 — Daily badge refresh after daily actions (branch `phase-22.4-daily-badge-refresh`)

**Files:**
- `server/src/server.cpp`
- `tests/e2e/daily_test.cpp`

**Change:**
- Add helper `refreshDailyProfiles(clients, players, daily, row)` beside `notifyDailyBoth`: for each present `whiteId`/`blackId`, find the online account connection and send a fresh `ProfileMsg` via `sendProfileTo` (so `dailyYourMove` is recomputed).
- Call it after every successful daily state change: join, move, resign, draw offer, draw answer, timeout responses (`sendDailyTimeout`, which gains a `PlayerStore*` parameter), and the deadline sweep loop.
- Send order stays: `DailyStateMsg` → `DailyNoticeMsg` → `ProfileMsg`.

**Test:**
- Add e2e test in `tests/e2e/daily_test.cpp`: Alice creates, Bob joins; assert fresh `ProfileMsg` badges for both (Alice 1, Bob 0). Alice plays `e4`; assert Alice 0 and Bob 1 from the pushed `ProfileMsg`s.

**Verify:** build + `ctest --test-dir build -R "DailyE2eTest" --output-on-failure`.

## Task 4 — TODO + merge/push (branch `docs/todo-gap-closures`)

**Files:** `TODO.md`

- Move the three closed items out of "Still open"/"Skipped / deferred" and "Marked done, but only partially shipped" into a short "Closed by gap-closure pass (2026-12-24)" note; keep remaining skips (`21.4`, weekend pauses, `8.3`, `12.4`, `20.4`, `21.2`, `21.3`, `13.2`, `12.1`, `5.3`, `15.x`, screen-level daily tests/standalone ConnectScreen entry) listed.
- Run full `ctest --test-dir build`, merge each branch with `--no-ff`, push `master`.
