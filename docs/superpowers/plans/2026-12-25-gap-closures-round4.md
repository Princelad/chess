# Gap closures round 4: ConnectScreen daily entry, report reasons, profile reports

Gaps from `TODO.md` → Implementation gap audit (remaining skipped list):

1. **22.4 Standalone ConnectScreen daily entry** — daily games are reachable
   from the play hub, but the standalone ConnectScreen has no Daily button.
2. **23.5 Report reason selection** — the game-over "Report player" button
   always sends the fixed reason "Suspected fair play"; there is no reason
   entry UI.
3. **23.5 Reports from elsewhere** — only the game-over screen sends
   reports; a profile opened from the lobby, chat, leaderboard or game over
   has no report action.

Workflow: one branch + commit per task, merge `--no-ff` into `master`, a final
docs branch to update `TODO.md`, and push `master`.

## Task 1 — Standalone ConnectScreen daily entry (branch `phase-22.4-connect-daily`)

**Files:**
- `client/src/screens/connect_screen.h`
- `client/src/screens/connect_screen.cpp`

**Change:**
- Add `dailyBtn_` (`tr("Daily games")`, amber browse style) wired to
  `startBrowse(BrowseTarget::Daily)`, placed in the unused left column under
  the title (`50, 140`, 200x40).
- Hide it when the screen is embedded as the play hub's drawer
  (`embedAsDrawer()` sets `embedded_ = true`; the hub already has its Daily
  card and the drawer must not paint over the hub's left zone).

**Test:** no headless screen render (App owns a RenderWindow); the browse
target wiring already exists and `BrowseTarget::Daily` is covered by the
existing daily e2e flow. Verify build + `strings_test` catalog scan.

**Verify:** focused client tests (`Strings`, `Daily`) and build.

## Task 2 — Report reason selection on GameOverScreen (branch `phase-23.5-report-reasons`)

**Files:**
- `client/src/report_reasons.h` (new)
- `client/src/screens/game_over_screen.h`
- `client/src/screens/game_over_screen.cpp`
- `client/src/ui/strings.cpp`
- `tests/client/report_reasons_test.cpp` (new)
- `tests/CMakeLists.txt`

**Change:**
- Pure header `client/src/report_reasons.h` (`chess::client::report`): fixed
  ASCII reason list `Suspected fair play` / `Stalling` / `Abusive chat` /
  `Other`, `reasonAt(index)` (wraps), `nextReason(index)`.
- Game-over screen adds a compact `Reason: X` cycle button (`buttonCycle`,
  textSize 14) on the bottom row beside "Report player" and "Menu"; cycling
  updates its label and the report sends the selected reason. Both report
  controls disable after a successful send; focus order and event routing
  include the cycle button.
- Catalog entries for the four reasons and `"Reason: {0}"` (Spanish
  translations added).

**Test:** `tests/client/report_reasons_test.cpp` — default reason is
"Suspected fair play", all reasons unique/non-empty/within
`MaxReportReasonLength`, cycling wraps and `reasonAt` normalizes out-of-range
indices.

**Verify:** `ctest --test-dir build -R "ReportReasons|Strings" --output-on-failure`.

## Task 3 — Report player from ProfileScreen (branch `phase-23.5-report-profile`)

**Files:**
- `client/src/screens/profile_screen.h`
- `client/src/screens/profile_screen.cpp`

**Change:**
- Add `Report player` (danger-muted) and a compact reason cycler on the
  profile's bottom button row (left of Invite | OK), reusing
  `report_reasons.h`.
- Report is enabled only for a loaded profile over a live link, not for the
  viewer's own name/account. Sending uses `ReportPlayerMsg{playerName_, reason}`;
  success shows "Report sent" and disables the button, a failed send shows
  "Connection lost - report not sent" (audit 11.13), and a server `ErrorMsg`
  resets the sent state so the user can retry.

**Test:** pure reason cycling is covered by task 2; screen wiring is
headless-untested like the rest of ProfileScreen (App owns a RenderWindow).
Verify build + existing `Moderation` e2e (server accepts reports in any state)
+ `Strings` catalog scan.

**Verify:** `ctest --test-dir build -R "Moderation|Strings" --output-on-failure`.

## Task 4 — TODO + merge/push (branch `docs/todo-gap-closures-round4`)

**Files:** `TODO.md`, `docs/superpowers/plans/2026-12-25-gap-closures-round4.md`

- Record the 2026-12-25 round-4 pass; drop the standalone ConnectScreen daily
  entry from the 22.4 partial note; update 23.5's partial note (reason
  selection + profile reports now ship; no manual game selector, proxy
  heuristic and report-driven wizard remain listed).
- Keep all remaining skipped/deferred items in the consolidated list.

**Verify:** full serial `ctest --test-dir build`; merge each branch with
`--no-ff`; push `master`.
