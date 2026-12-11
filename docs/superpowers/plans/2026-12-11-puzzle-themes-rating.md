# Puzzle themes + tactics rating Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Theme-tag the bundled puzzles, add a persistent local tactics rating, and wire a theme filter + dashboard into the puzzle screens.

**Architecture:** Authored `[Theme "..."]` PGN headers feed a `Puzzle::themes` vector; pure header-only Elo math turns one rated attempt per puzzle load into a rating; `PuzzleScreen` persists rating/tallies in `Config` and the Rush pool reuses the same filtered indices.

**Tech Stack:** C++17, SFML 3 client, GoogleTest/CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-puzzle-themes-rating-design.md`

## Global Constraints

- ASCII-only user-facing string literals (Inter tofu rule).
- Config writes are saved immediately (`setInt` + `save()`).
- No new `.cpp` for pure math; header-only like `premove.h`/`daily.h`.
- Theme tags: two per puzzle, lowercase camelCase, difficulty tag must equal `mateIn()`.
- Existing 23 puzzle move lines are untouched.

## Review Focus

- Empty/missing puzzle set: filter/rating paths must no-op, never index `-1`.
- Unknown persisted theme (hand-edited config or removed tag): degrade to All.
- Daily mode: date-seeded puzzle ignores the theme filter, and a replay of an already-solved day must not rate.
- Repeated wrong moves on one puzzle load: rate once, not per attempt.
- Rush skips/fails: advance and rate once; run-over input lock stays intact.

---

### Task 1: Puzzle themes in data + asset

**Files:**
- Modify: `client/src/puzzles.h`, `client/src/puzzles.cpp`
- Modify: `assets/puzzles.pgn`
- Test: `tests/client/puzzle_test.cpp`

**Interfaces:**
- Produces: `Puzzle::themes` (`std::vector<std::string>`), `puzzleThemes(const std::vector<Puzzle>&) -> std::vector<std::string>`, `puzzleIndicesForTheme(const std::vector<Puzzle>&, const std::string&) -> std::vector<int>`.

- [ ] **Step 1: Write failing tests** for multi-header parse/dedupe, sorted unique theme list, filter with empty theme = all, and the real asset (23 puzzles, every puzzle has `mateIn1|mateIn2` matching `mateIn()`, all tags from the allowlist).
- [ ] **Step 2: Run to fail** (`ctest -R Puzzle`).
- [ ] **Step 3: Implement** header parsing + helpers; add two `[Theme "..."]` headers to every game in `assets/puzzles.pgn` (difficulty + motif from the event name).
- [ ] **Step 4: Run to pass.**
- [ ] **Step 5: Commit** `puzzles: theme headers + filtered index helpers`.

### Task 2: Tactics rating math

**Files:**
- Create: `client/src/puzzle_tactics.h`
- Create: `tests/client/puzzle_tactics_test.cpp`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `tactics::puzzleDifficulty(int)`, `tactics::expectedScore(int,int)`, `tactics::ratingAfter(int,int,bool,int)`.

- [ ] **Step 1: Write failing tests**: difficulty 1400/1900, expectation 0.5 at equal, win raises/loss lowers, clamped at 100/3000, symmetric expectation.
- [ ] **Step 2: Run to fail.**
- [ ] **Step 3: Implement** the header-only math (round + clamp).
- [ ] **Step 4: Run to pass.**
- [ ] **Step 5: Commit** `puzzles: Elo-style tactics rating math`.

### Task 3: Screen wiring (filter, rating, dashboard, Rush)

**Files:**
- Modify: `client/src/screens/board_layout.h`, `client/src/screens/board_layout.cpp`
- Modify: `tests/client/board_layout_test.cpp`
- Modify: `client/src/screens/puzzle_screen.h`, `client/src/screens/puzzle_screen.cpp`
- Modify: `client/src/screens/rush_screen.cpp`

**Interfaces:**
- Consumes: `Puzzle::themes`, `puzzleThemes`, `puzzleIndicesForTheme`, `tactics::*`.
- Produces: `layout::BoardLayout::puzzleThemeY`.

- [ ] **Step 1: Pin the composer row** in `board_layout_test` (`puzzleThemeY == puzzleDailyY + 20`).
- [ ] **Step 2: Implement** composer row, theme cycler button, filtered Next, rating/tally persistence (first terminal event only), dashboard lines, Rush filtered shuffle + skip rating.
- [ ] **Step 3: Build + run the full suite** (`cmake --build build && ctest --test-dir build`), then a quick offscreen sanity draw if practical.
- [ ] **Step 4: Commit** `puzzles: theme filter, tactics rating, dashboard`.

### Task 4: Docs + release pass

**Files:**
- Modify: `TODO.md`, `AGENTS.md`

- [ ] **Step 1:** Tick 21.2, add the AGENTS contract bullet (local-only rating, PGN theme headers, one rated attempt per load).
- [ ] **Step 2:** Full suite green; commit `docs: close 21.2`.

## Self-Review

- Spec coverage: themes (T1), filter (T3), rating math (T2), persistence + dashboard (T3), tests (T1/T2/T3), docs (T4). No server slice — approved non-goal.
- Types consistent: `Puzzle::themes` and both helpers used identically in T1/T3; `puzzleThemeY` in T3 only.
- Proportion: 4 tasks, no full implementation transcripts.
