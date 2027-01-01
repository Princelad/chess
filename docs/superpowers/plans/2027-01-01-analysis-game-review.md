# Whole-game Review in Analysis Implementation Plan

**Goal:** Run/stream `EvalHarness` over the game loaded in `AnalysisScreen`, show per-move evals/class markers, and jump to mistakes.

**Architecture:** Pure header `game_review.h` classifies the valid prefix of a harness report (streaming) and computes mistake jumps. `AnalysisScreen` adds a `Review` button plus `Prev mistake`/`Next mistake` buttons, polls the harness in `update()`, seeds evals/class layer from report snapshots, and shows progress/status in the hint line.

**Tech Stack:** C++17, SFML 3.1, GoogleTest.

**Spec:** `docs/superpowers/specs/2027-01-01-analysis-game-review-design.md`

## Global Constraints

- Only complete move pairs are classified while a review is running; final move uses the full-report rule.
- `EvalHarness`: `stop()` before `start()`; engine spawn only on explicit Review press or via cached harness engine.
- All user-facing text ASCII and in `ui::strings`; render via `ui::ScaledText`/widgets; paint from `theme.h` tokens.
- No composer row changes; buttons reuse title/info rows.
- Headless tests only; no version bump.

## Review Focus

- Cached report already Done when Analysis opens: markers/evals appear without spawning; Review press is a quiet no-op/completion.
- Partial report while running: only fully scored move pairs get class markers; mistakes appear incrementally.
- Switching games / importing PGN during review: old job stopped, state reset, stale snapshots never stamp the new game.
- Engine missing/failing: clear hint status; Review can be pressed again to retry (resume cached nodes).
- Jump buttons with zero mistakes stay disabled; navigation clears any scratch explorer line and wraps.

---

### Task 1: Pure review module

**Files:**
- Create: `client/src/game_review.h`
- Create: `tests/client/game_review_test.cpp`, register in `tests/CMakeLists.txt`

- [x] **Step 1: Write failing test** covering streaming prefix, full report parity with `classLayerFor` (including Book flags and mistakes), malformed/empty refusal, and jump wrapping/targets.
- [x] **Step 2: Run test to verify it fails** (`client/src/game_review.h` missing).
- [x] **Step 3: Implement `game_review.h`** (`build`, `jumpMistake`).
- [x] **Step 4: Run focused test** `ctest --test-dir build -R GameReview --output-on-failure`.
- [x] **Step 5: Commit** `feat(client): add whole-game review helper`.

### Task 2: AnalysisScreen wiring

**Files:**
- Modify: `client/src/screens/analysis_screen.h`, `client/src/screens/analysis_screen.cpp`, `client/src/ui/strings.cpp`

- [x] **Step 1: Strings** add `Review`, `Prev mistake`, `Next mistake`, `No chess engine found - review unavailable`, `No moves to review`, `Review complete`, `Review failed - press Review to retry` (en/es).
- [x] **Step 2: State + buttons** add `reviewBtn_`, `prevMistakeBtn_`, `nextMistakeBtn_`, `mistakes_`, `reviewState_`/`reviewDone_`/`reviewTotal_`/last applied counters; layout right-aligned on title/info rows; handle events; draw.
- [x] **Step 3: Harness polling** replace `refreshClassLayer()` with `pollReview()`; start/stop harness on Review/loadGame/dtor; seed evals and class layer incrementally via `review::build`; show progress/status in hint line.
- [x] **Step 4: Verify** build + full `ctest` + token audit; update `TODO.md`/`AGENTS.md`; commit `feat(client): run whole-game review in analysis`.

## Final verification

- Full suite green, zero warnings (GCC), token audit clean.
- Merge into `master` and push.
